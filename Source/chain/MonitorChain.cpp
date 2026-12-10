#include "chain/MonitorChain.h"

#include <utility>

namespace sinefold
{

MonitorChain::MonitorChain (std::vector<PluginSlotSettings> slots, EqSettings eq)
    : vst_ (std::move (slots))
    , eq_ (std::move (eq))
{
}

MonitorChain::~MonitorChain() = default;

void MonitorChain::prepare (double sampleRate, int maxBlockSize)
{
    vst_.prepare (sampleRate, maxBlockSize);
    eq_.prepare (sampleRate, maxBlockSize);
}

void MonitorChain::process (float* left, float* right, int numSamples) noexcept
{
    // The native EQ is deliberately last: the VST slots run first, then the
    // correction is applied to their output.
    vst_.process (left, right, numSamples);
    eq_.process (left, right, numSamples);
}

int MonitorChain::latencySamples() const noexcept
{
    // The biquad EQ adds no latency.
    return vst_.latencySamples();
}

bool MonitorChain::isActive() const noexcept
{
    return vst_.isActive() || eq_.isActive();
}

std::string MonitorChain::lastError() const
{
    return vst_.lastError();
}

} // namespace sinefold
