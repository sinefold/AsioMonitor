#pragma once

#include "chain/OutputChain.h"
#include "config/Settings.h"

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace sinefold
{

// Hosts an ordered VST3 chain. Loading and preparing happen on the message
// thread; process() only touches already-prepared instances.
class VstChain final : public OutputChain
{
public:
    explicit VstChain (std::vector<PluginSlotSettings> slots);
    ~VstChain() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latencySamples() const noexcept override;
    bool isActive() const noexcept override;
    std::string lastError() const override { return lastError_; }

    const std::string& lastErrorRef() const noexcept { return lastError_; }
    int getNumSlots() const noexcept { return static_cast<int> (slots_.size()); }
    juce::AudioPluginInstance* getPlugin (int index) const noexcept;

private:
    struct Slot
    {
        PluginSlotSettings settings;
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::unique_ptr<juce::AudioBuffer<float>> scratch;
        int bufferChannels = 2;
        bool failed = false;
        std::string error;
    };

    void loadPlugins (double sampleRate, int maxBlockSize);
    void prepareSlotBuffers (Slot& slot, int maxBlockSize);
    void refreshState() noexcept;

    std::vector<Slot> slots_;
    std::unique_ptr<juce::AudioPluginFormatManager> formats_;
    std::string lastError_;
    std::atomic<int> latencySamples_ { 0 };
    std::atomic<bool> active_ { false };
    bool loaded_ = false;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
};

} // namespace sinefold
