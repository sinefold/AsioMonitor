#include "chain/ProfileChain.h"

#include <algorithm>
#include <cstring>

namespace sinefold
{

ProfileChain::ProfileChain (std::unique_ptr<OutputChain> monitors,
                            std::unique_ptr<OutputChain> headphones)
{
    chains_[0] = std::move (monitors);
    chains_[1] = std::move (headphones);
}

ProfileChain::~ProfileChain() = default;

void ProfileChain::prepare (double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlockSize_ = std::max (1, maxBlockSize);

    for (int profile = 0; profile < 2; ++profile)
    {
        auto& chain = chains_[profile];

        if (chain != nullptr)
            chain->prepare (sampleRate_, maxBlockSize_);

        profileActive_[profile] = chain != nullptr && chain->isActive();
        profileLatency_[profile] = chain != nullptr ? std::max (0, chain->latencySamples()) : 0;
    }

    pinnedLatency_ = std::max (profileLatency_[0], profileLatency_[1]);
    active_ = profileActive_[0] || profileActive_[1] || pinnedLatency_ > 0;

    bypassSize_ = pinnedLatency_ > 0 ? pinnedLatency_ + maxBlockSize_ : 0;
    bypassWrite_ = 0;
    bypassLeft_.assign (static_cast<std::size_t> (bypassSize_), 0.0f);
    bypassRight_.assign (static_cast<std::size_t> (bypassSize_), 0.0f);

    for (int profile = 0; profile < 2; ++profile)
    {
        // An active chain already delays its own output by its reported
        // latency, so only the difference to the pinned value is added. A
        // failed-open profile outputs dry at zero latency and needs the whole
        // pinned delay.
        const auto effectiveLatency = profileActive_[profile] ? profileLatency_[profile] : 0;
        delaySamples_[profile] = std::max (0, pinnedLatency_ - effectiveLatency);
        delaySize_[profile] = delaySamples_[profile] > 0 ? delaySamples_[profile] + maxBlockSize_ : 0;
        delayWrite_[profile] = 0;
        delayLeft_[profile].assign (static_cast<std::size_t> (delaySize_[profile]), 0.0f);
        delayRight_[profile].assign (static_cast<std::size_t> (delaySize_[profile]), 0.0f);
        scratchLeft_[profile].assign (static_cast<std::size_t> (maxBlockSize_), 0.0f);
        scratchRight_[profile].assign (static_cast<std::size_t> (maxBlockSize_), 0.0f);
    }

    currentProfile_ = requestedProfile_.load (std::memory_order_acquire);
    fading_ = false;
    fadePosition_ = 0;
    fadeSamples_ = std::max (1, static_cast<int> (sampleRate_ * std::max (0, fadeMs_.load()) / 1000.0));
}

void ProfileChain::process (float* left, float* right, int numSamples) noexcept
{
    if (! active_ || left == nullptr || right == nullptr || numSamples <= 0)
        return;

    if (numSamples > maxBlockSize_)
        numSamples = maxBlockSize_;

    if (bypassed_.load (std::memory_order_acquire))
    {
        applyBypassDelay (left, right, numSamples);
        return;
    }

    const auto requested = requestedProfile_.load (std::memory_order_acquire);

    if (! fading_ && requested != currentProfile_)
    {
        fading_ = true;
        fadePosition_ = 0;
        fadeSamples_ = std::max (1, static_cast<int> (sampleRate_ * std::max (0, fadeMs_.load()) / 1000.0));
    }

    if (! fading_)
    {
        runProfile (currentProfile_, left, right, numSamples);
        return;
    }

    std::memcpy (scratchLeft_[currentProfile_].data(), left, sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memcpy (scratchRight_[currentProfile_].data(), right, sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memcpy (scratchLeft_[requested].data(), left, sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memcpy (scratchRight_[requested].data(), right, sizeof (float) * static_cast<std::size_t> (numSamples));

    runProfile (currentProfile_, scratchLeft_[currentProfile_].data(),
                scratchRight_[currentProfile_].data(), numSamples);
    runProfile (requested, scratchLeft_[requested].data(),
                scratchRight_[requested].data(), numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const float t = std::min (1.0f, static_cast<float> (fadePosition_) / static_cast<float> (fadeSamples_));
        left[i] = scratchLeft_[currentProfile_][static_cast<std::size_t> (i)] * (1.0f - t)
                + scratchLeft_[requested][static_cast<std::size_t> (i)] * t;
        right[i] = scratchRight_[currentProfile_][static_cast<std::size_t> (i)] * (1.0f - t)
                 + scratchRight_[requested][static_cast<std::size_t> (i)] * t;
        ++fadePosition_;
    }

    if (fadePosition_ >= fadeSamples_)
    {
        currentProfile_ = requested;
        fading_ = false;
        fadePosition_ = 0;
    }
}

int ProfileChain::latencySamples() const noexcept
{
    return pinnedLatency_;
}

bool ProfileChain::isActive() const noexcept
{
    return active_;
}

std::string ProfileChain::lastError() const
{
    std::string result;

    for (const auto& chain : chains_)
    {
        if (chain == nullptr)
            continue;

        const auto error = chain->lastError();

        if (error.empty())
            continue;

        if (! result.empty())
            result += "; ";

        result += error;
    }

    return result;
}

void ProfileChain::setActiveProfile (Profile profile) noexcept
{
    requestedProfile_.store (profile == Profile::Headphones ? 1 : 0, std::memory_order_release);
}

void ProfileChain::setFadeMs (int fadeMs) noexcept
{
    fadeMs_.store (std::max (0, fadeMs), std::memory_order_release);
}

void ProfileChain::setBypassed (bool bypassed) noexcept
{
    bypassed_.store (bypassed, std::memory_order_release);
}

bool ProfileChain::isBypassed() const noexcept
{
    return bypassed_.load (std::memory_order_acquire);
}

void ProfileChain::applyBypassDelay (float* left, float* right, int numSamples) noexcept
{
    if (pinnedLatency_ <= 0 || bypassSize_ <= 0 || left == nullptr || right == nullptr)
        return;

    auto write = bypassWrite_;
    const auto size = bypassSize_;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto read = (write + size - pinnedLatency_) % size;
        const auto oldLeft = bypassLeft_[static_cast<std::size_t> (read)];
        const auto oldRight = bypassRight_[static_cast<std::size_t> (read)];
        bypassLeft_[static_cast<std::size_t> (write)] = left[i];
        bypassRight_[static_cast<std::size_t> (write)] = right[i];
        left[i] = oldLeft;
        right[i] = oldRight;
        write = (write + 1) % size;
    }

    bypassWrite_ = write;
}

Profile ProfileChain::activeProfile() const noexcept
{
    return requestedProfile_.load (std::memory_order_acquire) == 1
               ? Profile::Headphones
               : Profile::Monitors;
}

OutputChain* ProfileChain::getChain (int index) const noexcept
{
    if (index < 0 || index > 1)
        return nullptr;

    return chains_[index].get();
}

void ProfileChain::runProfile (int index, float* left, float* right, int numSamples) noexcept
{
    if (chains_[index] != nullptr && profileActive_[index])
        chains_[index]->process (left, right, numSamples);

    applyDelay (index, left, right, numSamples);
}

void ProfileChain::applyDelay (int index, float* left, float* right, int numSamples) noexcept
{
    const auto delay = delaySamples_[index];

    if (delay <= 0 || delaySize_[index] <= 0)
        return;

    auto& bufferLeft = delayLeft_[index];
    auto& bufferRight = delayRight_[index];
    auto write = delayWrite_[index];
    const auto size = delaySize_[index];

    for (int i = 0; i < numSamples; ++i)
    {
        const auto read = (write + size - delay) % size;
        const auto oldLeft = bufferLeft[static_cast<std::size_t> (read)];
        const auto oldRight = bufferRight[static_cast<std::size_t> (read)];
        bufferLeft[static_cast<std::size_t> (write)] = left[i];
        bufferRight[static_cast<std::size_t> (write)] = right[i];
        left[i] = oldLeft;
        right[i] = oldRight;
        write = (write + 1) % size;
    }

    delayWrite_[index] = write;
}

} // namespace sinefold
