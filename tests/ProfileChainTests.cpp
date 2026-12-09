#include "TestFramework.h"

#include "chain/ProfileChain.h"

#include <algorithm>
#include <memory>
#include <vector>

using namespace sinefold;

namespace
{

class TestChain final : public OutputChain
{
public:
    explicit TestChain (float gain = 1.0f, int latency = 0, bool active = true)
        : gain_ (gain), latency_ (latency), active_ (active)
    {
    }

    void prepare (double sampleRate, int maxBlockSize) override
    {
        preparedRate = sampleRate;
        preparedBlock = maxBlockSize;
        prepared = true;
    }

    void process (float* left, float* right, int numSamples) noexcept override
    {
        ++calls;

        for (int i = 0; i < numSamples; ++i)
        {
            left[i] *= gain_;
            right[i] *= gain_;
        }
    }

    int latencySamples() const noexcept override { return latency_; }
    bool isActive() const noexcept override { return active_; }

    double preparedRate = 0.0;
    int preparedBlock = 0;
    int calls = 0;
    bool prepared = false;

private:
    float gain_;
    int latency_;
    bool active_;
};

std::vector<float> renderImpulse (ProfileChain& chain, int blocks, int blockSize)
{
    std::vector<float> output (static_cast<std::size_t> (blocks * blockSize), 0.0f);

    for (int block = 0; block < blocks; ++block)
    {
        std::vector<float> left (static_cast<std::size_t> (blockSize), 0.0f);
        std::vector<float> right (static_cast<std::size_t> (blockSize), 0.0f);

        if (block == 0)
            left[0] = 1.0f;

        chain.process (left.data(), right.data(), blockSize);
        std::copy (left.begin(), left.end(),
                   output.begin() + static_cast<std::ptrdiff_t> (block * blockSize));
    }

    return output;
}

std::vector<float> renderConstant (ProfileChain& chain, int blocks, int blockSize, float value)
{
    std::vector<float> output;
    output.reserve (static_cast<std::size_t> (blocks * blockSize));

    for (int block = 0; block < blocks; ++block)
    {
        std::vector<float> left (static_cast<std::size_t> (blockSize), value);
        std::vector<float> right (static_cast<std::size_t> (blockSize), value);
        chain.process (left.data(), right.data(), blockSize);
        output.insert (output.end(), left.begin(), left.end());
    }

    return output;
}

} // namespace

TEST_CASE (profile_chain_pins_latency_to_maximum)
{
    auto monitors = std::make_unique<TestChain> (1.0f, 100, true);
    auto headphones = std::make_unique<TestChain> (1.0f, 300, true);
    ProfileChain chain (std::move (monitors), std::move (headphones));

    chain.prepare (48000.0, 64);
    CHECK_EQ (chain.latencySamples(), 300);
    CHECK (chain.isActive());

    const auto output = renderImpulse (chain, 5, 64);
    CHECK_NEAR (output[0], 0.0f, 1e-6);
    CHECK_NEAR (output[199], 0.0f, 1e-6);
    CHECK_NEAR (output[200], 1.0f, 1e-6);
    CHECK_NEAR (output[201], 0.0f, 1e-6);
}

TEST_CASE (profile_chain_crossfades_between_profiles)
{
    auto monitors = std::make_unique<TestChain> (1.0f, 0, true);
    auto headphones = std::make_unique<TestChain> (0.5f, 0, true);
    auto* monitorsPtr = monitors.get();
    auto* headphonesPtr = headphones.get();
    ProfileChain chain (std::move (monitors), std::move (headphones));

    chain.prepare (48000.0, 64);
    chain.setFadeMs (10);

    const auto before = renderConstant (chain, 1, 64, 1.0f);
    CHECK_NEAR (before[0], 1.0f, 1e-6);
    CHECK_EQ (monitorsPtr->calls, 1);

    chain.setActiveProfile (Profile::Headphones);
    const auto during = renderConstant (chain, 10, 64, 1.0f);

    CHECK (headphonesPtr->calls > 0);
    CHECK (during[0] <= 1.0f + 1e-6f);
    CHECK (during[0] >= 0.5f - 1e-6f);
    CHECK (during[during.size() - 1] <= 0.5f + 1e-4f);

    const auto after = renderConstant (chain, 1, 64, 1.0f);
    CHECK_NEAR (after[0], 0.5f, 1e-4);
}

TEST_CASE (profile_chain_without_slots_is_inactive_and_bit_exact)
{
    auto monitors = std::make_unique<TestChain> (1.0f, 0, false);
    auto headphones = std::make_unique<TestChain> (1.0f, 0, false);
    ProfileChain chain (std::move (monitors), std::move (headphones));

    chain.prepare (48000.0, 64);
    CHECK (! chain.isActive());
    CHECK_EQ (chain.latencySamples(), 0);
}

TEST_CASE (profile_chain_keeps_timing_when_chains_fail_open)
{
    auto monitors = std::make_unique<TestChain> (1.0f, 300, false);
    auto headphones = std::make_unique<TestChain> (1.0f, 300, false);
    ProfileChain chain (std::move (monitors), std::move (headphones));

    chain.prepare (48000.0, 64);
    CHECK (chain.isActive());
    CHECK_EQ (chain.latencySamples(), 300);

    const auto output = renderImpulse (chain, 6, 64);
    CHECK_NEAR (output[299], 0.0f, 1e-6);
    CHECK_NEAR (output[300], 1.0f, 1e-6);
}

TEST_CASE (profile_chain_prepares_both_profiles)
{
    auto monitors = std::make_unique<TestChain> (1.0f, 10, true);
    auto headphones = std::make_unique<TestChain> (1.0f, 20, true);
    auto* monitorsPtr = monitors.get();
    auto* headphonesPtr = headphones.get();
    ProfileChain chain (std::move (monitors), std::move (headphones));

    chain.prepare (96000.0, 128);
    CHECK (monitorsPtr->prepared);
    CHECK (headphonesPtr->prepared);
    CHECK_NEAR (monitorsPtr->preparedRate, 96000.0, 1e-9);
    CHECK_EQ (headphonesPtr->preparedBlock, 128);
}

TEST_CASE (profile_chain_bypass_passes_dry_with_pinned_delay)
{
    auto monitors = std::make_unique<TestChain> (2.0f, 8, true);
    auto* monitorsPtr = monitors.get();
    auto headphones = std::make_unique<TestChain> (0.5f, 0, true);
    ProfileChain chain (std::move (monitors), std::move (headphones));

    chain.prepare (48000.0, 16);
    CHECK_EQ (chain.latencySamples(), 8);

    chain.setBypassed (true);
    CHECK (chain.isBypassed());

    const auto dry = renderImpulse (chain, 3, 16);
    CHECK_EQ (monitorsPtr->calls, 0);

    for (int i = 0; i < 8; ++i)
        CHECK_NEAR (dry[static_cast<std::size_t> (i)], 0.0f, 1e-6);

    CHECK_NEAR (dry[8], 1.0f, 1e-6);
    CHECK_NEAR (dry[9], 0.0f, 1e-6);

    chain.setBypassed (false);
    CHECK (! chain.isBypassed());

    const auto wet = renderImpulse (chain, 3, 16);
    CHECK (monitorsPtr->calls > 0);
    CHECK_NEAR (wet[0], 2.0f, 1e-6);
}
