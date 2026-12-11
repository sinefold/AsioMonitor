#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace juce::dsp { class Convolution; }

namespace sinefold
{

constexpr double kConvolutionMinGainDb = -60.0;
constexpr double kConvolutionMaxGainDb = 60.0;
constexpr double kConvolutionDisplayMinHz = 20.0;
constexpr double kConvolutionDisplayMaxHz = 20000.0;
constexpr int kConvolutionResponsePoints = 512;
constexpr int kConvolutionMaxSamples = 1 << 22;

// The per-chain convolution stage that runs after the native EQ. An empty path
// means the stage is inactive and skipped, so an otherwise empty chain stays
// bit-exact. gainDb is the normalisation/trim applied to the impulse response;
// it is stored separately so the same file can be normalised without copying
// the samples back into the settings.
struct ConvolutionSettings
{
    std::string path;
    double gainDb = 0.0;

    // Session-only counter that changes when the same file is loaded again
    // (for example after regenerating it). Not written to settings files.
    std::uint64_t revision = 0;

    bool isActive() const noexcept { return ! path.empty(); }
};

// An impulse response as read from disk, at the file's own sample rate.
struct ImpulseResponseFile
{
    juce::AudioBuffer<float> samples;
    double sampleRate = 48000.0;
    int channelCount = 0;
    juce::String name;

    bool isStereo() const noexcept { return channelCount >= 2; }
};

// A log-spaced magnitude response of an impulse response, without the gain
// stored in ConvolutionSettings. `db` spans kConvolutionDisplayMinHz to
// kConvolutionDisplayMaxHz in kConvolutionResponsePoints steps.
struct ConvolutionResponse
{
    std::vector<float> db;
    double peakDb = 0.0;
    int sampleCount = 0;
    int channelCount = 0;
    bool valid = false;
};

// Reads a WAV/AIFF/FLAC impulse response. Only the first two channels are
// kept. Fails with a useful error when the file is missing, unsupported, empty
// or longer than kConvolutionMaxSamples.
bool loadImpulseResponseFile (const juce::File& file, ImpulseResponseFile& result,
                              std::string& error);

// Resamples `source` to targetSampleRate and applies gainDb. The result has one
// or two channels. Used by both the audio processor and the panel so the graph
// and the audible response come from the same samples.
bool prepareImpulseResponse (const ImpulseResponseFile& source, double targetSampleRate,
                             double gainDb, juce::AudioBuffer<float>& result,
                             std::string& error);

// Magnitude response of raw impulse-response samples at sampleRate. Stereo
// files use the louder of the two channels at each frequency.
ConvolutionResponse analyseImpulseResponse (const juce::AudioBuffer<float>& samples,
                                            double sampleRate);

// Convenience for the panel: the gain that puts the response peak at 0 dB,
// floored to 0.1 dB and clamped to the supported range.
double convolutionNormaliseGainDb (const ConvolutionResponse& response) noexcept;

// Stereo in-place convolution. prepare() and setSettings() are message-thread
// only; process() is audio-thread only. Impulse-response changes are handed to
// the audio thread through preallocated slots, so process() never allocates,
// locks or reads a file. The convolution is zero latency by construction.
class ConvolutionProcessor final
{
public:
    ConvolutionProcessor();
    explicit ConvolutionProcessor (const ConvolutionSettings& settings);
    ~ConvolutionProcessor();

    void prepare (double sampleRate, int maxBlockSize);
    void setSettings (const ConvolutionSettings& settings);

    void process (float* left, float* right, int numSamples) noexcept;

    bool isActive() const noexcept;
    int latencySamples() const noexcept { return 0; }
    double sampleRate() const noexcept;
    const ConvolutionSettings& settings() const noexcept { return settings_; }
    const std::string& lastError() const noexcept { return error_; }
    int impulseResponseSize() const noexcept;

private:
    enum class SlotState : int
    {
        free = 0,
        writing = 1,
        ready = 2,
        consuming = 3
    };

    struct PendingIr
    {
        juce::AudioBuffer<float> buffer;
        std::atomic<int> state { static_cast<int> (SlotState::free) };
    };

    bool loadSourceIfNeeded();
    bool enqueueCurrentIr();
    void installPendingIr() noexcept;

    static constexpr int numPendingSlots = 4;

    std::unique_ptr<juce::dsp::Convolution> convolution_;
    std::unique_ptr<ImpulseResponseFile> source_;
    std::array<PendingIr, numPendingSlots> pending_ {};

    ConvolutionSettings settings_;
    std::string loadedPath_;
    std::uint64_t loadedRevision_ = 0;
    std::string error_;

    std::atomic<double> sampleRate_ { 48000.0 };
    std::atomic<bool> active_ { false };
    std::atomic<int> impulseResponseSize_ { 0 };
    bool prepared_ = false;
};

} // namespace sinefold
