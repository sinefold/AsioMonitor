#pragma once

#include "chain/OutputChain.h"

#include <atomic>
#include <memory>
#include <vector>

namespace sinefold
{

enum class Profile
{
    Monitors,
    Headphones
};

// Owns the two profile chains. It crossfades between them on the audio thread
// and delays the lower-latency profile so the total latency is pinned to the
// maximum of the two. Both profiles are prepared up front.
class ProfileChain final : public OutputChain
{
public:
    ProfileChain (std::unique_ptr<OutputChain> monitors,
                  std::unique_ptr<OutputChain> headphones);
    ~ProfileChain() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latencySamples() const noexcept override;
    bool isActive() const noexcept override;
    std::string lastError() const override;

    void setActiveProfile (Profile profile) noexcept;
    void setFadeMs (int fadeMs) noexcept;
    void setBypassed (bool bypassed) noexcept;
    bool isBypassed() const noexcept;

    Profile activeProfile() const noexcept;
    OutputChain* getChain (int index) const noexcept;

private:
    void runProfile (int index, float* left, float* right, int numSamples) noexcept;
    void applyDelay (int index, float* left, float* right, int numSamples) noexcept;
    void applyBypassDelay (float* left, float* right, int numSamples) noexcept;

    std::unique_ptr<OutputChain> chains_[2];
    std::vector<float> scratchLeft_[2];
    std::vector<float> scratchRight_[2];
    std::vector<float> delayLeft_[2];
    std::vector<float> delayRight_[2];
    std::vector<float> bypassLeft_;
    std::vector<float> bypassRight_;

    int profileLatency_[2] { 0, 0 };
    int delaySamples_[2] { 0, 0 };
    int delaySize_[2] { 0, 0 };
    int delayWrite_[2] { 0, 0 };
    int bypassSize_ = 0;
    int bypassWrite_ = 0;
    int pinnedLatency_ = 0;
    int maxBlockSize_ = 0;
    double sampleRate_ = 48000.0;
    bool active_ = false;
    bool profileActive_[2] { false, false };

    std::atomic<int> requestedProfile_ { 0 };
    std::atomic<int> fadeMs_ { 20 };
    std::atomic<bool> bypassed_ { false };
    int currentProfile_ = 0;
    bool fading_ = false;
    int fadePosition_ = 0;
    int fadeSamples_ = 0;
};

} // namespace sinefold
