#pragma once

#include "config/EmbeddedProfiles.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace sinefold
{

// Searchable list of the EQ profiles compiled into the driver, so a chain can
// be set up for a headphone without hunting for a JSON file. The window stays
// open between choices and closes after one is loaded, like the plug-in
// browser.
class HeadphoneBrowser final : public juce::DocumentWindow
{
public:
    using ProfileChosen = std::function<void (const EmbeddedProfile&)>;

    explicit HeadphoneBrowser (ProfileChosen onProfileChosen);
    ~HeadphoneBrowser() override;

    void closeButtonPressed() override;

private:
    class Content;
    std::unique_ptr<Content> content_;
};

} // namespace sinefold
