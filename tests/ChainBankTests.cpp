#include "TestFramework.h"

#include "chain/ChainBank.h"

#include <algorithm>
#include <memory>
#include <utility>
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

    void setActive (bool active) noexcept { active_ = active; }

    double preparedRate = 0.0;
    int preparedBlock = 0;
    int calls = 0;
    bool prepared = false;

private:
    float gain_;
    int latency_;
    bool active_;
};

using ChainList = std::vector<std::unique_ptr<OutputChain>>;

std::vector<float> renderImpulse (ChainBank& chain, int blocks, int blockSize)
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

std::vector<float> renderConstant (ChainBank& chain, int blocks, int blockSize, float value)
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

TEST_CASE (chain_bank_pins_latency_to_maximum)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (1.0f, 100, true));
    chains.push_back (std::make_unique<TestChain> (1.0f, 300, true));
    chains.push_back (std::make_unique<TestChain> (1.0f, 200, true));
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 64);
    CHECK_EQ (bank.latencySamples(), 300);
    CHECK (bank.isActive());
    CHECK_EQ (bank.numChains(), 3);

    const auto output = renderImpulse (bank, 5, 64);
    CHECK_NEAR (output[0], 0.0f, 1e-6);
    CHECK_NEAR (output[199], 0.0f, 1e-6);
    CHECK_NEAR (output[200], 1.0f, 1e-6);
    CHECK_NEAR (output[201], 0.0f, 1e-6);
}

TEST_CASE (chain_bank_crossfades_between_named_chains)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (1.0f, 0, true));
    chains.push_back (std::make_unique<TestChain> (0.75f, 0, true));
    chains.push_back (std::make_unique<TestChain> (0.5f, 0, true));
    auto* first = dynamic_cast<TestChain*> (chains[0].get());
    auto* third = dynamic_cast<TestChain*> (chains[2].get());
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 64);
    bank.setFadeMs (10);

    const auto before = renderConstant (bank, 1, 64, 1.0f);
    CHECK_NEAR (before[0], 1.0f, 1e-6);
    CHECK_EQ (first->calls, 1);

    bank.setActiveChain (2);
    const auto during = renderConstant (bank, 10, 64, 1.0f);

    CHECK (third->calls > 0);
    CHECK (during[0] <= 1.0f + 1e-6f);
    CHECK (during[0] >= 0.5f - 1e-6f);
    CHECK (during[during.size() - 1] <= 0.5f + 1e-4f);

    const auto after = renderConstant (bank, 1, 64, 1.0f);
    CHECK_NEAR (after[0], 0.5f, 1e-4);
    CHECK_EQ (bank.activeChain(), 2);
}

TEST_CASE (chain_bank_clamps_the_requested_index)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (1.0f, 0, true));
    chains.push_back (std::make_unique<TestChain> (0.25f, 0, true));
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 64);
    bank.setFadeMs (0);
    bank.setActiveChain (99);

    const auto output = renderConstant (bank, 2, 64, 1.0f);
    CHECK_NEAR (output[output.size() - 1], 0.25f, 1e-4);
}

TEST_CASE (chain_bank_without_slots_is_inactive_and_bit_exact)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (1.0f, 0, false));
    chains.push_back (std::make_unique<TestChain> (1.0f, 0, false));
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 64);
    CHECK (! bank.isActive());
    CHECK_EQ (bank.latencySamples(), 0);
}

TEST_CASE (chain_bank_keeps_timing_when_chains_fail_open)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (1.0f, 300, false));
    chains.push_back (std::make_unique<TestChain> (1.0f, 300, false));
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 64);
    CHECK (bank.isActive());
    CHECK_EQ (bank.latencySamples(), 300);

    const auto output = renderImpulse (bank, 6, 64);
    CHECK_NEAR (output[299], 0.0f, 1e-6);
    CHECK_NEAR (output[300], 1.0f, 1e-6);
}

TEST_CASE (chain_bank_picks_up_a_chain_that_becomes_active)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (2.0f, 0, false));
    auto* only = dynamic_cast<TestChain*> (chains[0].get());
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 64);
    CHECK (! bank.isActive());

    const auto before = renderConstant (bank, 1, 64, 0.25f);
    CHECK_EQ (only->calls, 0);
    CHECK_NEAR (before[0], 0.25f, 1e-6);

    // The native EQ can turn a chain active after prepare; the bank must not
    // keep serving the cached "inactive" state.
    only->setActive (true);
    CHECK (bank.isActive());

    const auto after = renderConstant (bank, 1, 64, 0.25f);
    CHECK (only->calls > 0);
    CHECK_NEAR (after[0], 0.5f, 1e-6);
}

TEST_CASE (chain_bank_prepares_every_chain){
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (1.0f, 10, true));
    chains.push_back (std::make_unique<TestChain> (1.0f, 20, true));
    chains.push_back (std::make_unique<TestChain> (1.0f, 30, true));
    auto* first = dynamic_cast<TestChain*> (chains[0].get());
    auto* last = dynamic_cast<TestChain*> (chains[2].get());
    ChainBank bank (std::move (chains));

    bank.prepare (96000.0, 128);
    CHECK (first->prepared);
    CHECK (last->prepared);
    CHECK_NEAR (first->preparedRate, 96000.0, 1e-9);
    CHECK_EQ (last->preparedBlock, 128);
}

TEST_CASE (chain_bank_bypass_passes_dry_with_pinned_delay)
{
    ChainList chains;
    chains.push_back (std::make_unique<TestChain> (2.0f, 8, true));
    chains.push_back (std::make_unique<TestChain> (0.5f, 0, true));
    auto* first = dynamic_cast<TestChain*> (chains[0].get());
    ChainBank bank (std::move (chains));

    bank.prepare (48000.0, 16);
    CHECK_EQ (bank.latencySamples(), 8);

    bank.setBypassed (true);
    CHECK (bank.isBypassed());

    const auto dry = renderImpulse (bank, 3, 16);
    CHECK_EQ (first->calls, 0);

    for (int i = 0; i < 8; ++i)
        CHECK_NEAR (dry[static_cast<std::size_t> (i)], 0.0f, 1e-6);

    CHECK_NEAR (dry[8], 1.0f, 1e-6);
    CHECK_NEAR (dry[9], 0.0f, 1e-6);

    bank.setBypassed (false);
    CHECK (! bank.isBypassed());

    const auto wet = renderImpulse (bank, 3, 16);
    CHECK (first->calls > 0);
    CHECK_NEAR (wet[0], 2.0f, 1e-6);
}
