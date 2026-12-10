#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

namespace sinefold
{

// Lists the VST3 plugins installed in the standard locations and hands the
// chosen one to the caller. The scan runs incrementally on the message thread
// so the window stays responsive, and its result is cached next to the
// settings file so later openings list plugins immediately.
class PluginBrowser final : public juce::DocumentWindow
{
public:
    using PluginChosen = std::function<void (const juce::PluginDescription&)>;

    explicit PluginBrowser (PluginChosen onPluginChosen);
    ~PluginBrowser() override;

    void closeButtonPressed() override;

private:
    class Content;
    std::unique_ptr<Content> content_;
};

} // namespace sinefold
