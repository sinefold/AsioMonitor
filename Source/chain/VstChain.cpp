#include "chain/VstChain.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>

namespace sinefold
{

VstChain::VstChain (std::vector<PluginSlotSettings> slots)
{
    slots_.reserve (slots.size());

    for (auto& slot : slots)
        slots_.push_back ({ std::move (slot), nullptr, false, {} });
}

VstChain::~VstChain() = default;

void VstChain::prepare (double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlockSize_ = std::max (1, maxBlockSize);

    if (! loaded_)
    {
        loadPlugins (sampleRate_, maxBlockSize_);
        loaded_ = true;
    }

    for (auto& slot : slots_)
    {
        if (slot.plugin != nullptr)
            slot.plugin->prepareToPlay (sampleRate_, maxBlockSize_);
    }

    refreshState();
}

void VstChain::process (float* left, float* right, int numSamples) noexcept
{
    if (! active_.load (std::memory_order_acquire) || left == nullptr || right == nullptr)
        return;

    float* channels[2] = { left, right };
    juce::AudioBuffer<float> buffer (channels, 2, numSamples);
    juce::MidiBuffer midi;

    try
    {
        for (auto& slot : slots_)
        {
            if (slot.plugin != nullptr && ! slot.settings.bypassed)
                slot.plugin->processBlock (buffer, midi);
        }
    }
    catch (...)
    {
        active_.store (false, std::memory_order_release);
    }
}

int VstChain::latencySamples() const noexcept
{
    return latencySamples_.load (std::memory_order_acquire);
}

bool VstChain::isActive() const noexcept
{
    return active_.load (std::memory_order_acquire);
}

juce::AudioPluginInstance* VstChain::getPlugin (int index) const noexcept
{
    if (index < 0 || index >= static_cast<int> (slots_.size()))
        return nullptr;

    return slots_[static_cast<std::size_t> (index)].plugin.get();
}

void VstChain::loadPlugins (double sampleRate, int maxBlockSize)
{
    if (slots_.empty())
        return;

    formats_ = std::make_unique<juce::AudioPluginFormatManager>();

    // The full formats, not the headless ones: instances need hasEditor() for
    // the control panel's "Open editor".
    juce::addDefaultFormatsToManager (*formats_);

    for (auto& slot : slots_)
    {
        if (slot.settings.path.empty())
        {
            slot.failed = true;
            slot.error = "empty plugin path";
            continue;
        }

        juce::OwnedArray<juce::PluginDescription> descriptions;
        const auto path = juce::String (slot.settings.path);

        for (int i = 0; i < formats_->getNumFormats(); ++i)
        {
            auto* format = formats_->getFormat (i);

            if (format == nullptr || ! format->fileMightContainThisPluginType (path))
                continue;

            format->findAllTypesForFile (descriptions, path);

            if (! descriptions.isEmpty())
                break;
        }

        if (descriptions.isEmpty())
        {
            slot.failed = true;
            slot.error = "no plugin found at " + slot.settings.path;
            continue;
        }

        juce::String error;
        slot.plugin = formats_->createPluginInstance (*descriptions[0], sampleRate, maxBlockSize, error);

        if (slot.plugin == nullptr)
        {
            slot.failed = true;
            slot.error = error.toStdString();
            continue;
        }

        if (! slot.settings.stateBase64.empty())
        {
            juce::MemoryBlock state;
            state.fromBase64Encoding (juce::String (slot.settings.stateBase64));
            slot.plugin->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        }

        slot.plugin->prepareToPlay (sampleRate, maxBlockSize);
    }
}

void VstChain::refreshState() noexcept
{
    int latency = 0;
    bool active = false;
    lastError_.clear();

    for (const auto& slot : slots_)
    {
        if (slot.failed)
        {
            if (! lastError_.empty())
                lastError_ += "; ";

            lastError_ += slot.error;
            continue;
        }

        if (slot.plugin != nullptr && ! slot.settings.bypassed)
        {
            active = true;
            latency += std::max (0, slot.plugin->getLatencySamples());
        }
    }

    latencySamples_.store (latency, std::memory_order_release);
    active_.store (active, std::memory_order_release);
}

} // namespace sinefold
