#include "chain/MonitorChain.h"

#include <utility>

namespace sinefold
{

MonitorChain::MonitorChain (std::vector<PluginSlotSettings> slots, EqSettings eq,
                            ConvolutionSettings convolution)
    : vst_ (std::move (slots))
    , eq_ (std::move (eq))
    , convolution_ (std::move (convolution))
{
}

MonitorChain::~MonitorChain() = default;

void MonitorChain::prepare (double sampleRate, int maxBlockSize)
{
    vst_.prepare (sampleRate, maxBlockSize);
    eq_.prepare (sampleRate, maxBlockSize);
    convolution_.prepare (sampleRate, maxBlockSize);
}

void MonitorChain::process (float* left, float* right, int numSamples) noexcept
{
    // The VST slots run first, then the native correction, then convolution.
    vst_.process (left, right, numSamples);
    eq_.process (left, right, numSamples);
    convolution_.process (left, right, numSamples);
}

int MonitorChain::latencySamples() const noexcept
{
    // The biquad EQ and the convolution engine add no latency.
    return vst_.latencySamples();
}

bool MonitorChain::isActive() const noexcept
{
    return vst_.isActive() || eq_.isActive() || convolution_.isActive();
}

std::string MonitorChain::lastError() const
{
    auto error = vst_.lastError();
    const auto& convolutionError = convolution_.lastError();

    if (! convolutionError.empty())
    {
        if (! error.empty())
            error += "; ";

        error += convolutionError;
    }

    return error;
}

} // namespace sinefold
