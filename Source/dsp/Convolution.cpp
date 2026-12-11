#include "dsp/Convolution.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace sinefold
{
namespace
{

constexpr float silentDb = -120.0f;

int nextPowerOfTwo (int value) noexcept
{
    int result = 1;

    while (result < value && result < kConvolutionMaxSamples)
        result <<= 1;

    return result;
}

float magnitudeToDb (float magnitude) noexcept
{
    return 20.0f * std::log10 (std::max (magnitude, 1.0e-9f));
}

} // namespace

bool loadImpulseResponseFile (const juce::File& file, ImpulseResponseFile& result,
                              std::string& error)
{
    if (! file.existsAsFile())
    {
        error = "impulse response not found: " + file.getFullPathName().toStdString();
        return false;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
    {
        error = "unsupported or unreadable impulse response: "
                + file.getFullPathName().toStdString();
        return false;
    }

    if (reader->lengthInSamples <= 0)
    {
        error = "the impulse response file is empty";
        return false;
    }

    if (reader->lengthInSamples > kConvolutionMaxSamples)
    {
        error = "the impulse response is longer than "
                + std::to_string (kConvolutionMaxSamples) + " samples";
        return false;
    }

    const auto channelCount = juce::jlimit (1, 2, static_cast<int> (reader->numChannels));
    const auto sampleCount = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> samples (channelCount, sampleCount);

    if (! reader->read (&samples, 0, sampleCount, 0, true, true))
    {
        error = "could not read the impulse response: "
                + file.getFullPathName().toStdString();
        return false;
    }

    result.samples = std::move (samples);
    result.sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 48000.0;
    result.channelCount = channelCount;
    result.name = file.getFileNameWithoutExtension();

    error.clear();
    return true;
}

bool prepareImpulseResponse (const ImpulseResponseFile& source, double targetSampleRate,
                             double gainDb, juce::AudioBuffer<float>& result,
                             std::string& error)
{
    const auto sourceChannels = juce::jlimit (1, 2, source.channelCount);
    const auto sourceSamples = source.samples.getNumSamples();

    if (sourceSamples <= 0 || sourceChannels <= 0)
    {
        error = "the impulse response is empty";
        return false;
    }

    const auto sourceRate = source.sampleRate > 0.0 ? source.sampleRate : 48000.0;
    const auto targetRate = targetSampleRate > 0.0 ? targetSampleRate : 48000.0;
    const auto channels = juce::jmin (sourceChannels, source.samples.getNumChannels());
    const auto resampling = std::abs (sourceRate - targetRate) > 0.5;
    const auto targetSamples = resampling
                                   ? juce::jmax (1, juce::roundToInt (
                                                       static_cast<double> (sourceSamples)
                                                       * targetRate / sourceRate))
                                   : sourceSamples;

    result.setSize (channels, targetSamples);
    result.clear();

    if (resampling)
    {
        const auto speedRatio = sourceRate / targetRate;

        for (int channel = 0; channel < channels; ++channel)
        {
            // The windowed-sinc interpolator has a known group delay. Generate
            // the delayed stream and drop the delay so a resampled impulse
            // response still starts at sample zero.
            juce::WindowedSincInterpolator interpolator;
            interpolator.reset();

            const auto latency = juce::jmax (
                0, juce::roundToInt (juce::WindowedSincInterpolator::getBaseLatency()
                                     / speedRatio));
            const auto generated = targetSamples + latency;
            std::vector<float> stream (static_cast<std::size_t> (generated), 0.0f);

            interpolator.process (speedRatio,
                                  source.samples.getReadPointer (channel),
                                  stream.data(),
                                  generated,
                                  sourceSamples,
                                  0);

            std::copy (stream.begin() + latency, stream.begin() + latency + targetSamples,
                       result.getWritePointer (channel));
        }
    }
    else
    {
        for (int channel = 0; channel < channels; ++channel)
            result.copyFrom (channel, 0, source.samples, channel, 0, sourceSamples);
    }

    const auto gain = std::pow (10.0, std::clamp (gainDb, kConvolutionMinGainDb,
                                                  kConvolutionMaxGainDb)
                                        / 20.0);
    result.applyGain (static_cast<float> (gain));

    error.clear();
    return true;
}

ConvolutionResponse analyseImpulseResponse (const juce::AudioBuffer<float>& samples,
                                            double sampleRate)
{
    ConvolutionResponse result;

    if (samples.getNumSamples() <= 0 || samples.getNumChannels() <= 0 || sampleRate <= 0.0)
        return result;

    const auto numSamples = std::min (samples.getNumSamples(), kConvolutionMaxSamples);
    const auto fftSize = nextPowerOfTwo (std::max (numSamples, 4096));
    int order = 0;

    while ((1 << order) < fftSize)
        ++order;

    juce::dsp::FFT fft (order);
    std::vector<float> buffer (static_cast<std::size_t> (fftSize) * 2, 0.0f);
    std::vector<float> magnitudes (static_cast<std::size_t> (fftSize / 2 + 1), 0.0f);
    const auto channels = juce::jmin (2, samples.getNumChannels());

    for (int channel = 0; channel < channels; ++channel)
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        std::copy (samples.getReadPointer (channel),
                   samples.getReadPointer (channel) + numSamples,
                   buffer.begin());

        fft.performRealOnlyForwardTransform (buffer.data(), true);

        for (int bin = 0; bin <= fftSize / 2; ++bin)
        {
            const auto real = buffer[static_cast<std::size_t> (bin * 2)];
            const auto imaginary = buffer[static_cast<std::size_t> (bin * 2 + 1)];
            const auto magnitude = std::sqrt (real * real + imaginary * imaginary);
            magnitudes[static_cast<std::size_t> (bin)] =
                std::max (magnitudes[static_cast<std::size_t> (bin)], magnitude);
        }
    }

    const auto maxFrequency = std::min (kConvolutionDisplayMaxHz, sampleRate * 0.49);
    const auto minBin = std::max (1, static_cast<int> (
                                         std::ceil (kConvolutionDisplayMinHz * fftSize
                                                    / sampleRate)));
    const auto maxBin = std::min (fftSize / 2, static_cast<int> (
                                                    std::floor (maxFrequency * fftSize
                                                                / sampleRate)));

    float peakMagnitude = 0.0f;

    for (int bin = minBin; bin <= maxBin; ++bin)
        peakMagnitude = std::max (peakMagnitude, magnitudes[static_cast<std::size_t> (bin)]);

    result.sampleCount = numSamples;
    result.channelCount = channels;
    result.valid = true;
    result.peakDb = peakMagnitude > 0.0f ? magnitudeToDb (peakMagnitude) : silentDb;
    result.db.resize (kConvolutionResponsePoints);

    for (int i = 0; i < kConvolutionResponsePoints; ++i)
    {
        const auto t = static_cast<double> (i)
                       / static_cast<double> (kConvolutionResponsePoints - 1);
        const auto frequency = kConvolutionDisplayMinHz
                               * std::pow (maxFrequency / kConvolutionDisplayMinHz, t);
        const auto binPosition = frequency * fftSize / sampleRate;
        const auto lower = std::clamp (static_cast<int> (std::floor (binPosition)),
                                       0, fftSize / 2);
        const auto upper = std::min (lower + 1, fftSize / 2);
        const auto fraction = static_cast<float> (binPosition - lower);
        const auto magnitude = magnitudes[static_cast<std::size_t> (lower)] * (1.0f - fraction)
                               + magnitudes[static_cast<std::size_t> (upper)] * fraction;
        result.db[static_cast<std::size_t> (i)] = magnitudeToDb (magnitude);
    }

    return result;
}

double convolutionNormaliseGainDb (const ConvolutionResponse& response) noexcept
{
    if (! response.valid)
        return 0.0;

    // Floor to 0.1 dB so rounding can never leave the peak above 0 dB.
    const auto target = std::floor (-response.peakDb * 10.0) / 10.0;
    return std::clamp (target, kConvolutionMinGainDb, kConvolutionMaxGainDb);
}

ConvolutionProcessor::ConvolutionProcessor() = default;

ConvolutionProcessor::ConvolutionProcessor (const ConvolutionSettings& settings)
    : ConvolutionProcessor()
{
    setSettings (settings);
}

ConvolutionProcessor::~ConvolutionProcessor() = default;

void ConvolutionProcessor::prepare (double sampleRate, int maxBlockSize)
{
    if (! (sampleRate > 0.0))
        sampleRate = 48000.0;

    maxBlockSize = std::max (1, maxBlockSize);
    sampleRate_.store (sampleRate, std::memory_order_relaxed);

    // Retry a response that failed to load earlier; a reconnect is a natural
    // point to pick up a file that has since appeared.
    if (! settings_.path.empty())
        loadSourceIfNeeded();

    for (auto& slot : pending_)
    {
        slot.state.store (static_cast<int> (SlotState::free), std::memory_order_release);
        slot.buffer.setSize (0, 0);
    }

    // A new engine gets the new process spec. prepare() is only called while
    // the host has no buffers open, so no audio thread is touching the old one.
    convolution_ = std::make_unique<juce::dsp::Convolution>();
    const juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (maxBlockSize), 2 };
    convolution_->prepare (spec);

    if (source_ != nullptr)
    {
        juce::AudioBuffer<float> buffer;
        std::string buildError;

        if (prepareImpulseResponse (*source_, sampleRate, settings_.gainDb, buffer, buildError))
        {
            const auto stereo = buffer.getNumChannels() >= 2
                                    ? juce::dsp::Convolution::Stereo::yes
                                    : juce::dsp::Convolution::Stereo::no;
            convolution_->loadImpulseResponse (
                std::move (buffer), sampleRate, stereo,
                juce::dsp::Convolution::Trim::yes,
                juce::dsp::Convolution::Normalise::no);

            // Let prepare() install the queued engine before streaming starts.
            convolution_->prepare (spec);

            error_.clear();
            active_.store (true, std::memory_order_release);
            impulseResponseSize_.store (source_->samples.getNumSamples(),
                                        std::memory_order_relaxed);
        }
        else
        {
            error_ = std::move (buildError);
            active_.store (false, std::memory_order_release);
            impulseResponseSize_.store (0, std::memory_order_relaxed);
        }
    }
    else
    {
        active_.store (false, std::memory_order_release);
        impulseResponseSize_.store (0, std::memory_order_relaxed);
    }

    prepared_ = true;
}

void ConvolutionProcessor::setSettings (const ConvolutionSettings& settings)
{
    settings_ = settings;
    settings_.gainDb = std::clamp (settings_.gainDb, kConvolutionMinGainDb,
                                   kConvolutionMaxGainDb);

    if (settings_.path.empty())
    {
        source_.reset();
        loadedPath_.clear();
        error_.clear();
        active_.store (false, std::memory_order_release);
        impulseResponseSize_.store (0, std::memory_order_relaxed);
        return;
    }

    if (! loadSourceIfNeeded())
    {
        active_.store (false, std::memory_order_release);
        impulseResponseSize_.store (0, std::memory_order_relaxed);
        return;
    }

    active_.store (true, std::memory_order_release);
    impulseResponseSize_.store (source_->samples.getNumSamples(), std::memory_order_relaxed);

    if (prepared_ && ! enqueueCurrentIr())
    {
        error_ = "the impulse response could not be queued for processing";
        active_.store (false, std::memory_order_release);
    }
}

void ConvolutionProcessor::process (float* left, float* right, int numSamples) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0 || convolution_ == nullptr)
        return;

    installPendingIr();

    if (! active_.load (std::memory_order_acquire))
        return;

    const juce::ScopedNoDenormals noDenormals;

    float* channels[2] { left, right };
    juce::dsp::AudioBlock<float> block (channels, 2, static_cast<std::size_t> (numSamples));
    juce::dsp::ProcessContextReplacing<float> context (block);
    convolution_->process (context);
}

bool ConvolutionProcessor::isActive() const noexcept
{
    return active_.load (std::memory_order_acquire);
}

double ConvolutionProcessor::sampleRate() const noexcept
{
    return sampleRate_.load (std::memory_order_relaxed);
}

int ConvolutionProcessor::impulseResponseSize() const noexcept
{
    return impulseResponseSize_.load (std::memory_order_relaxed);
}

bool ConvolutionProcessor::loadSourceIfNeeded()
{
    if (settings_.path.empty())
    {
        source_.reset();
        loadedPath_.clear();
        loadedRevision_ = settings_.revision;
        return false;
    }

    if (source_ != nullptr && loadedPath_ == settings_.path
        && loadedRevision_ == settings_.revision)
        return true;

    auto loaded = std::make_unique<ImpulseResponseFile>();
    std::string loadError;

    if (! loadImpulseResponseFile (juce::File (juce::String (settings_.path)), *loaded,
                                   loadError))
    {
        source_.reset();
        loadedPath_ = settings_.path;
        loadedRevision_ = settings_.revision;
        error_ = std::move (loadError);
        return false;
    }

    source_ = std::move (loaded);
    loadedPath_ = settings_.path;
    loadedRevision_ = settings_.revision;
    error_.clear();
    return true;
}

bool ConvolutionProcessor::enqueueCurrentIr()
{
    if (source_ == nullptr)
        return false;

    juce::AudioBuffer<float> buffer;
    std::string buildError;

    if (! prepareImpulseResponse (*source_, sampleRate_.load (std::memory_order_relaxed),
                                  settings_.gainDb, buffer, buildError))
    {
        error_ = std::move (buildError);
        return false;
    }

    for (auto& slot : pending_)
    {
        int expected = static_cast<int> (SlotState::free);

        if (slot.state.compare_exchange_strong (expected,
                                                static_cast<int> (SlotState::writing),
                                                std::memory_order_acq_rel))
        {
            slot.buffer = std::move (buffer);
            slot.state.store (static_cast<int> (SlotState::ready),
                              std::memory_order_release);
            return true;
        }
    }

    return false;
}

void ConvolutionProcessor::installPendingIr() noexcept
{
    for (auto& slot : pending_)
    {
        int expected = static_cast<int> (SlotState::ready);

        if (! slot.state.compare_exchange_strong (expected,
                                                  static_cast<int> (SlotState::consuming),
                                                  std::memory_order_acq_rel))
            continue;

        const auto stereo = slot.buffer.getNumChannels() >= 2
                                ? juce::dsp::Convolution::Stereo::yes
                                : juce::dsp::Convolution::Stereo::no;
        convolution_->loadImpulseResponse (
            std::move (slot.buffer), sampleRate_.load (std::memory_order_relaxed), stereo,
            juce::dsp::Convolution::Trim::yes,
            juce::dsp::Convolution::Normalise::no);

        slot.state.store (static_cast<int> (SlotState::free), std::memory_order_release);
        return;
    }
}

} // namespace sinefold
