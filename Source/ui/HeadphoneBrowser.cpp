#include "ui/HeadphoneBrowser.h"

#include "platform/DebugLog.h"
#include "ui/SineFoldLookAndFeel.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace sinefold
{
namespace
{

bool matchesFilter (const EmbeddedProfile& profile, const juce::String& filter)
{
    if (filter.isEmpty())
        return true;

    return juce::String (profile.title).containsIgnoreCase (filter)
           || juce::String (profile.name).containsIgnoreCase (filter);
}

juce::String detailFor (const EmbeddedProfile& profile)
{
    auto bands = 0;

    for (const auto& band : profile.eq.bands)
    {
        if (std::abs (band.gainDb) >= 1.0e-4)
            ++bands;
    }

    juce::String detail;
    detail << bands << (bands == 1 ? " band  |  " : " bands  |  ")
           << juce::String (profile.eq.preampDb, 1) << " dB";
    return detail;
}

} // namespace

class HeadphoneBrowser::Content final : public juce::Component,
                                        private juce::ListBoxModel
{
public:
    explicit Content (ProfileChosen onProfileChosen)
        : onProfileChosen_ (std::move (onProfileChosen))
        , list_ ("headphone presets", this)
    {
        setSize (720, 560);

        title_.setText ("Headphone presets", juce::dontSendNotification);
        title_.setFont (uiFont (20.0f, juce::Font::bold));
        title_.setColour (juce::Label::textColourId, palette::text);
        addAndMakeVisible (title_);

        subtitle_.setText ("Oratory1990 EQ profiles, built in", juce::dontSendNotification);
        subtitle_.setFont (uiFont (11.5f));
        subtitle_.setColour (juce::Label::textColourId, palette::muted);
        addAndMakeVisible (subtitle_);

        filter_.setTextToShowWhenEmpty ("Search by make or model", palette::muted);
        filter_.setFont (uiFont (13.0f));
        filter_.setIndents (8, 7);
        filter_.setTooltip ("Filter the list by headphone make or model.");
        filter_.onTextChange = [this] { rebuildFiltered(); };
        addAndMakeVisible (filter_);

        list_.setRowHeight (38);
        list_.setColour (juce::ListBox::backgroundColourId, palette::background);
        list_.setColour (juce::ListBox::outlineColourId, palette::cardBorder);
        list_.setOutlineThickness (1);
        addAndMakeVisible (list_);

        emptyTitle_.setFont (uiFont (13.0f, juce::Font::bold));
        emptyTitle_.setColour (juce::Label::textColourId, palette::text);
        emptyTitle_.setJustificationType (juce::Justification::centred);
        emptyTitle_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (emptyTitle_);

        emptyHint_.setFont (uiFont (11.5f));
        emptyHint_.setColour (juce::Label::textColourId, palette::muted);
        emptyHint_.setJustificationType (juce::Justification::centred);
        emptyHint_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (emptyHint_);

        loadButton_.setButtonText ("Load");
        loadButton_.setTooltip ("Replace this chain's EQ with the selected profile.");
        loadButton_.getProperties().set ("sinefoldAccent", true);
        loadButton_.onClick = [this] { chooseSelected(); };
        addAndMakeVisible (loadButton_);

        closeButton_.setButtonText ("Close");
        closeButton_.onClick = [this] { hideWindow(); };
        addAndMakeVisible (closeButton_);

        status_.setColour (juce::Label::textColourId, palette::muted);
        status_.setFont (uiFont (11.5f));
        status_.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (status_);

        rebuildFiltered();

        debugLog ("HeadphoneBrowser::Content constructed");
    }

    void paint (juce::Graphics& graphics) override
    {
        graphics.fillAll (palette::background);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (18);

        auto header = area.removeFromTop (50);
        title_.setBounds (header.removeFromTop (26));
        subtitle_.setBounds (header);

        area.removeFromTop (10);
        filter_.setBounds (area.removeFromTop (34));
        area.removeFromTop (12);

        auto footer = area.removeFromBottom (34);
        loadButton_.setBounds (footer.removeFromRight (120));
        footer.removeFromRight (8);
        closeButton_.setBounds (footer.removeFromRight (84));
        footer.removeFromRight (14);
        status_.setBounds (footer);

        area.removeFromBottom (10);
        list_.setBounds (area);

        auto emptyArea = list_.getBounds().reduced (24);
        auto empty = emptyArea.withSizeKeepingCentre (
            juce::jmin (emptyArea.getWidth(), 480), 42);
        emptyTitle_.setBounds (empty.removeFromTop (22));
        emptyHint_.setBounds (empty);
    }

    void visibilityChanged() override
    {
        if (isShowing())
        {
            filter_.grabKeyboardFocus();
            filter_.selectAll();
        }
    }

private:
    void rebuildFiltered()
    {
        const auto filter = filter_.getText().trim();
        const auto& profiles = embeddedEqProfiles();

        filtered_.clear();

        for (const auto& profile : profiles)
        {
            if (matchesFilter (profile, filter))
                filtered_.push_back (&profile);
        }

        list_.updateContent();

        if (filtered_.empty())
            list_.deselectAllRows();
        else if (list_.getSelectedRow() < 0)
            list_.selectRow (0);

        loadButton_.setEnabled (! filtered_.empty());
        updateStatus();
        updateEmptyState();
    }

    void updateStatus()
    {
        const auto total = embeddedEqProfiles().size();

        juce::String text;

        if (total == 0)
            text << "No built-in profiles.";
        else if (filtered_.size() != total)
            text << filtered_.size() << " of " << (int) total << " presets";
        else
            text << (int) total << (total == 1 ? " preset" : " presets");

        status_.setText (text, juce::dontSendNotification);
    }

    void updateEmptyState()
    {
        const auto show = filtered_.empty();
        emptyTitle_.setVisible (show);
        emptyHint_.setVisible (show);

        if (! show)
            return;

        emptyTitle_.setText (embeddedEqProfiles().empty() ? "No built-in profiles"
                                                          : "No matching presets",
                             juce::dontSendNotification);
        emptyHint_.setText (embeddedEqProfiles().empty()
                                ? "The build did not embed any profiles."
                                : "Try a different make or model.",
                            juce::dontSendNotification);
    }

    void hideWindow()
    {
        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
            window->setVisible (false);
    }

    void chooseSelected()
    {
        const auto row = list_.getSelectedRow();

        if (! juce::isPositiveAndBelow (row, (int) filtered_.size()) || onProfileChosen_ == nullptr)
            return;

        onProfileChosen_ (*filtered_[static_cast<std::size_t> (row)]);
        hideWindow();
    }

    int getNumRows() override
    {
        return static_cast<int> (filtered_.size());
    }

    void paintListBoxItem (int row, juce::Graphics& graphics, int width, int height,
                           bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) filtered_.size()))
            return;

        const auto& profile = *filtered_[static_cast<std::size_t> (row)];
        auto bounds = juce::Rectangle<int> (0, 0, width, height);

        if (selected)
        {
            graphics.setColour (palette::accent.withAlpha (0.11f));
            graphics.fillRoundedRectangle (bounds.reduced (2, 1).toFloat(), 5.0f);

            graphics.setColour (palette::accent);
            graphics.fillRoundedRectangle (2.0f, (float) bounds.getY() + 7.0f, 3.0f,
                                           (float) bounds.getHeight() - 14.0f, 1.5f);
        }
        else
        {
            graphics.setColour (palette::cardBorder.withAlpha (0.6f));
            graphics.fillRect (10, height - 1, width - 20, 1);
        }

        auto detailArea = bounds.removeFromRight (juce::jmin (200, width / 2))
                                .withTrimmedRight (12);

        graphics.setColour (palette::text);
        graphics.setFont (uiFont (13.5f));
        graphics.drawText (juce::String (profile.title),
                           bounds.withTrimmedLeft (14).withTrimmedRight (12),
                           juce::Justification::centredLeft, true);

        graphics.setColour (palette::muted);
        graphics.setFont (uiFont (11.0f));
        graphics.drawText (detailFor (profile), detailArea,
                           juce::Justification::centredRight, true);
    }

    void selectedRowsChanged (int) override
    {
        loadButton_.setEnabled (list_.getSelectedRow() >= 0);
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override
    {
        chooseSelected();
    }

    void returnKeyPressed (int) override
    {
        chooseSelected();
    }

    ProfileChosen onProfileChosen_;
    std::vector<const EmbeddedProfile*> filtered_;
    juce::Label title_;
    juce::Label subtitle_;
    juce::TextEditor filter_;
    juce::ListBox list_;
    juce::Label emptyTitle_;
    juce::Label emptyHint_;
    juce::TextButton loadButton_;
    juce::TextButton closeButton_;
    juce::Label status_;
};

HeadphoneBrowser::HeadphoneBrowser (ProfileChosen onProfileChosen)
    : juce::DocumentWindow ("Headphone presets", palette::background,
                            juce::DocumentWindow::closeButton)
{
    debugLog ("HeadphoneBrowser::HeadphoneBrowser enter");
    setLookAndFeel (&sineFoldLookAndFeel());
    setUsingNativeTitleBar (true);
    content_ = std::make_unique<Content> (std::move (onProfileChosen));
    setContentOwned (content_.release(), true);
    setResizable (true, false);
    setResizeLimits (560, 420, 1100, 900);
    centreWithSize (720, 560);
    debugLog ("HeadphoneBrowser::HeadphoneBrowser exit");
}

HeadphoneBrowser::~HeadphoneBrowser()
{
    debugLog ("HeadphoneBrowser::~HeadphoneBrowser");
    setLookAndFeel (nullptr);
}

void HeadphoneBrowser::closeButtonPressed()
{
    setVisible (false);
}

} // namespace sinefold
