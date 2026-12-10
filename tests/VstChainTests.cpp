#include "TestFramework.h"

#include "chain/VstChain.h"

#include <juce_core/juce_core.h>

#include <cstdlib>
#include <vector>

using namespace sinefold;

TEST_CASE (vst_chain_with_no_slots_is_inactive)
{
    VstChain chain ({});
    chain.prepare (48000.0, 128);

    CHECK (! chain.isActive());
    CHECK_EQ (chain.latencySamples(), 0);
    CHECK_EQ (chain.getNumSlots(), 0);
}

TEST_CASE (vst_chain_loads_a_real_plugin_when_configured)
{
    const auto* path = std::getenv ("SINEFOLD_TEST_VST3");

    if (path == nullptr || *path == 0)
        return;

    std::vector<PluginSlotSettings> slots;
    slots.push_back ({ path, "", false, 1.0f });

    VstChain chain (slots);
    chain.prepare (48000.0, 128);

    CHECK (chain.isActive());
    CHECK_EQ (chain.getNumSlots(), 1);
    CHECK (chain.getPlugin (0) != nullptr);
    CHECK (chain.lastError().empty());

    std::vector<float> left (128, 0.0f);
    std::vector<float> right (128, 0.0f);
    chain.process (left.data(), right.data(), 128);
}

TEST_CASE (vst_chain_plugin_exposes_an_editor)
{
    const auto* path = std::getenv ("SINEFOLD_TEST_VST3");

    if (path == nullptr || *path == 0)
        return;

    std::vector<PluginSlotSettings> slots;
    slots.push_back ({ path, "", false, 1.0f });

    VstChain chain (slots);
    chain.prepare (48000.0, 128);

    auto* plugin = chain.getPlugin (0);
    CHECK (plugin != nullptr);

    if (plugin != nullptr)
        CHECK (plugin->hasEditor());
}

TEST_CASE (vst_chain_with_missing_plugin_fails_open)
{
    std::vector<PluginSlotSettings> slots;
    slots.push_back ({ "Z:/definitely-not-a-plugin.vst3", "", false, 1.0f });

    VstChain chain (slots);
    chain.prepare (48000.0, 128);

    CHECK (! chain.isActive());
    CHECK (! chain.lastError().empty());

    std::vector<float> left (8, 0.25f);
    std::vector<float> right (8, -0.25f);
    chain.process (left.data(), right.data(), 8);

    CHECK_NEAR (left[0], 0.25f, 1e-6);
    CHECK_NEAR (right[0], -0.25f, 1e-6);
}

TEST_CASE (vst_chain_with_corrupt_plugin_fails_open)
{
    const auto directory = juce::File::createTempFile ("").getSiblingFile ("SineFoldCorrupt.vst3");
    directory.deleteRecursively();
    CHECK (directory.createDirectory());
    CHECK (directory.getChildFile ("bad.txt").replaceWithText ("this is not a VST3 bundle"));

    std::vector<PluginSlotSettings> slots;
    slots.push_back ({ directory.getFullPathName().toStdString(), "", false, 1.0f });

    VstChain chain (slots);
    chain.prepare (48000.0, 128);

    CHECK (! chain.isActive());
    CHECK (! chain.lastError().empty());

    std::vector<float> left (8, 0.5f);
    std::vector<float> right (8, -0.5f);
    chain.process (left.data(), right.data(), 8);

    CHECK_NEAR (left[0], 0.5f, 1e-6);
    CHECK_NEAR (right[0], -0.5f, 1e-6);

    directory.deleteRecursively();
}
