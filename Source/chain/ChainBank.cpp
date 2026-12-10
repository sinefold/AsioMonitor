#include "chain/ChainBank.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace sinefold
{

ChainBank::ChainBank (std::vector<std::unique_ptr<OutputChain>> chains)
{
    entries_.reserve (chains.size());

    for (auto& chain : chains)
    {
        Entry entry;
        entry.chain = std::move (chain);
        entries_.push_back (std::move (entry));
    }
}

ChainBank::~ChainBank() = default;

void ChainBank::prepare (double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlockSize_ = std::max (1, maxBlockSize);
    pinnedLatency_ = 0;

    for (auto& entry : entries_)
    {
        if (entry.chain != nullptr)
            entry.chain->prepare (sampleRate_, maxBlockSize_);

        entry.active = entry.chain != nullptr && entry.chain->isActive();
        entry.latency = entry.chain != nullptr ? std::max (0, entry.chain->latencySamples()) : 0;
        pinnedLatency_ = std::max (pinnedLatency_, entry.latency);
    }

    bypassSize_ = pinnedLatency_ > 0 ? pinnedLatency_ + maxBlockSize_ : 0;
    bypassWrite_ = 0;
    bypassLeft_.assign (static_cast<std::size_t> (bypassSize_), 0.0f);
    bypassRight_.assign (static_cast<std::size_t> (bypassSize_), 0.0f);

    for (auto& entry : entries_)
    {
        // An active chain already delays its own output by its reported
        // latency, so only the difference to the pinned value is added. A
        // failed-open chain outputs dry at zero latency and needs the whole
        // pinned delay.
        const auto effectiveLatency = entry.active ? entry.latency : 0;
        entry.delaySamples = std::max (0, pinnedLatency_ - effectiveLatency);
        entry.delaySize = entry.delaySamples > 0 ? entry.delaySamples + maxBlockSize_ : 0;
        entry.delayWrite = 0;
        entry.delayLeft.assign (static_cast<std::size_t> (entry.delaySize), 0.0f);
        entry.delayRight.assign (static_cast<std::size_t> (entry.delaySize), 0.0f);
        entry.scratchLeft.assign (static_cast<std::size_t> (maxBlockSize_), 0.0f);
        entry.scratchRight.assign (static_cast<std::size_t> (maxBlockSize_), 0.0f);
    }

    currentChain_ = clampedIndex (requestedChain_.load (std::memory_order_acquire));
    fading_ = false;
    fadePosition_ = 0;
    fadeSamples_ = std::max (1, static_cast<int> (sampleRate_ * std::max (0, fadeMs_.load()) / 1000.0));
}

void ChainBank::process (float* left, float* right, int numSamples) noexcept
{
    if (! isActive() || left == nullptr || right == nullptr || numSamples <= 0)
        return;

    if (numSamples > maxBlockSize_)
        numSamples = maxBlockSize_;

    if (bypassed_.load (std::memory_order_acquire))
    {
        applyBypassDelay (left, right, numSamples);
        return;
    }

    const auto requested = clampedIndex (requestedChain_.load (std::memory_order_acquire));

    if (requested < 0)
        return;

    if (! fading_ && requested != currentChain_)
    {
        fading_ = true;
        fadePosition_ = 0;
        fadeSamples_ = std::max (1, static_cast<int> (sampleRate_ * std::max (0, fadeMs_.load()) / 1000.0));
    }
    else if (fading_ && requested == currentChain_)
    {
        // The user switched back before the fade finished; keep the current
        // chain instead of crossfading it with itself.
        fading_ = false;
        fadePosition_ = 0;
    }

    if (! fading_ || currentChain_ < 0)
    {
        if (currentChain_ < 0)
            currentChain_ = requested;

        runChain (requested, left, right, numSamples);
        return;
    }

    auto& current = entries_[static_cast<std::size_t> (currentChain_)];
    auto& target = entries_[static_cast<std::size_t> (requested)];

    std::memcpy (current.scratchLeft.data(), left,
                 sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memcpy (current.scratchRight.data(), right,
                 sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memcpy (target.scratchLeft.data(), left,
                 sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memcpy (target.scratchRight.data(), right,
                 sizeof (float) * static_cast<std::size_t> (numSamples));

    runChain (currentChain_, current.scratchLeft.data(), current.scratchRight.data(), numSamples);
    runChain (requested, target.scratchLeft.data(), target.scratchRight.data(), numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto index = static_cast<std::size_t> (i);
        const float t = std::min (1.0f, static_cast<float> (fadePosition_)
                                          / static_cast<float> (fadeSamples_));
        left[i] = current.scratchLeft[index] * (1.0f - t) + target.scratchLeft[index] * t;
        right[i] = current.scratchRight[index] * (1.0f - t) + target.scratchRight[index] * t;
        ++fadePosition_;
    }

    if (fadePosition_ >= fadeSamples_)
    {
        currentChain_ = requested;
        fading_ = false;
        fadePosition_ = 0;
    }
}

int ChainBank::latencySamples() const noexcept
{
    return pinnedLatency_;
}

bool ChainBank::isActive() const noexcept
{
    // Queried per callback (and by the driver before calling process), so a
    // native EQ that becomes active after prepare is picked up immediately.
    if (pinnedLatency_ > 0)
        return true;

    for (const auto& entry : entries_)
    {
        if (entry.chain != nullptr && entry.chain->isActive())
            return true;
    }

    return false;
}

std::string ChainBank::lastError() const
{
    std::string result;

    for (const auto& entry : entries_)
    {
        if (entry.chain == nullptr)
            continue;

        const auto error = entry.chain->lastError();

        if (error.empty())
            continue;

        if (! result.empty())
            result += "; ";

        result += error;
    }

    return result;
}

void ChainBank::setActiveChain (int index) noexcept
{
    requestedChain_.store (std::max (0, index), std::memory_order_release);
}

void ChainBank::setFadeMs (int fadeMs) noexcept
{
    fadeMs_.store (std::max (0, fadeMs), std::memory_order_release);
}

void ChainBank::setBypassed (bool bypassed) noexcept
{
    bypassed_.store (bypassed, std::memory_order_release);
}

bool ChainBank::isBypassed() const noexcept
{
    return bypassed_.load (std::memory_order_acquire);
}

int ChainBank::activeChain() const noexcept
{
    return std::max (0, clampedIndex (requestedChain_.load (std::memory_order_acquire)));
}

int ChainBank::numChains() const noexcept
{
    return static_cast<int> (entries_.size());
}

OutputChain* ChainBank::getChain (int index) const noexcept
{
    if (index < 0 || index >= static_cast<int> (entries_.size()))
        return nullptr;

    return entries_[static_cast<std::size_t> (index)].chain.get();
}

int ChainBank::clampedIndex (int index) const noexcept
{
    if (entries_.empty())
        return -1;

    return std::clamp (index, 0, static_cast<int> (entries_.size()) - 1);
}

void ChainBank::applyBypassDelay (float* left, float* right, int numSamples) noexcept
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

void ChainBank::runChain (int index, float* left, float* right, int numSamples) noexcept
{
    if (index < 0 || index >= static_cast<int> (entries_.size()))
        return;

    auto& entry = entries_[static_cast<std::size_t> (index)];

    if (entry.chain != nullptr && entry.chain->isActive())
        entry.chain->process (left, right, numSamples);

    applyDelay (index, left, right, numSamples);
}

void ChainBank::applyDelay (int index, float* left, float* right, int numSamples) noexcept
{
    auto& entry = entries_[static_cast<std::size_t> (index)];
    const auto delay = entry.delaySamples;

    if (delay <= 0 || entry.delaySize <= 0)
        return;

    auto& bufferLeft = entry.delayLeft;
    auto& bufferRight = entry.delayRight;
    auto write = entry.delayWrite;
    const auto size = entry.delaySize;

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

    entry.delayWrite = write;
}

} // namespace sinefold
