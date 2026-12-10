#pragma once

#include "chain/OutputChain.h"

#include <atomic>
#include <memory>
#include <vector>

namespace sinefold
{

// Owns the user's named chains. It crossfades between the active and the
// requested chain on the audio thread and delays every chain so the reported
// latency stays pinned to the slowest one. All chains are prepared up front.
class ChainBank final : public OutputChain
{
public:
    explicit ChainBank (std::vector<std::unique_ptr<OutputChain>> chains);
    ~ChainBank() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latencySamples() const noexcept override;
    bool isActive() const noexcept override;
    std::string lastError() const override;

    // Audio-thread safe. The index is clamped to the chains that exist.
    void setActiveChain (int index) noexcept;
    void setFadeMs (int fadeMs) noexcept;
    void setBypassed (bool bypassed) noexcept;
    bool isBypassed() const noexcept;

    int activeChain() const noexcept;
    int numChains() const noexcept;
    OutputChain* getChain (int index) const noexcept;

private:
    struct Entry
    {
        std::unique_ptr<OutputChain> chain;
        std::vector<float> scratchLeft;
        std::vector<float> scratchRight;
        std::vector<float> delayLeft;
        std::vector<float> delayRight;
        int latency = 0;
        int delaySamples = 0;
        int delaySize = 0;
        int delayWrite = 0;
        bool active = false;
    };

    int clampedIndex (int index) const noexcept;
    void runChain (int index, float* left, float* right, int numSamples) noexcept;
    void applyDelay (int index, float* left, float* right, int numSamples) noexcept;
    void applyBypassDelay (float* left, float* right, int numSamples) noexcept;

    std::vector<Entry> entries_;

    std::vector<float> bypassLeft_;
    std::vector<float> bypassRight_;

    int bypassSize_ = 0;
    int bypassWrite_ = 0;
    int pinnedLatency_ = 0;
    int maxBlockSize_ = 0;
    double sampleRate_ = 48000.0;

    std::atomic<int> requestedChain_ { 0 };
    std::atomic<int> fadeMs_ { 20 };
    std::atomic<bool> bypassed_ { false };
    int currentChain_ = 0;
    bool fading_ = false;
    int fadePosition_ = 0;
    int fadeSamples_ = 0;
};

} // namespace sinefold
