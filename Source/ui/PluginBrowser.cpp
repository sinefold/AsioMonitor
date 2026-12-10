#include "ui/PluginBrowser.h"

#include "config/Settings.h"
#include "platform/DebugLog.h"

#include <algorithm>
#include <utility>

namespace sinefold
{
namespace
{

juce::File catalogFile()
{
    return Settings::defaultFile().getParentDirectory().getChildFile ("known-plugins.xml");
}

juce::File deadMansPedalFile()
{
    return Settings::defaultFile().getParentDirectory().getChildFile ("dead-mans-pedal.txt");
}

bool matchesFilter (const juce::PluginDescription& description, const juce::String& filter)
{
    if (filter.isEmpty())
        return true;

    return description.name.containsIgnoreCase (filter)
           || description.manufacturerName.containsIgnoreCase (filter)
           || description.fileOrIdentifier.containsIgnoreCase (filter);
}

juce::String displayName (const juce::PluginDescription& description)
{
    return description.name.isNotEmpty() ? description.name : description.descriptiveName;
}

// Plugin bundles can report the inner binary as their file, so a file that
// contains a known plugin type may not match it by path. Returns every file
// that still needs loading: unknown ones, changed ones, and (after a manual
// rescan) everything.
juce::StringArray collectScanFiles (const juce::KnownPluginList& knownPlugins,
                                    juce::AudioPluginFormat& format,
                                    bool rescanAll)
{
    auto files = format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false);

    if (rescanAll)
        return files;

    const auto types = knownPlugins.getTypes();
    const auto& blacklisted = knownPlugins.getBlacklistedFiles();
    juce::StringArray result;

    for (const auto& file : files)
    {
        if (blacklisted.contains (file))
            continue;

        const juce::File candidate (file);
        bool known = false;
        bool needsRescan = false;

        for (const auto& type : types)
        {
            const juce::File knownFile (type.fileOrIdentifier);

            if (knownFile != candidate && ! knownFile.isAChildOf (candidate))
                continue;

            known = true;

            if (format.pluginNeedsRescanning (type))
                needsRescan = true;
        }

        if (! known || needsRescan)
            result.add (file);
    }

    return result;
}

} // namespace

class PluginBrowser::Content final : public juce::Component,
                                     private juce::ListBoxModel,
                                     private juce::Timer
{
public:
    explicit Content (PluginChosen onPluginChosen)
        : onPluginChosen_ (std::move (onPluginChosen))
        , list_ ("installed plugins", this)
        , progressBar_ (progress_)
    {
        setSize (640, 470);

        juce::addHeadlessDefaultFormatsToManager (formats_);
        loadCache();

        title_.setText ("Installed VST3 plugins", juce::dontSendNotification);
        title_.setFont (juce::Font (18.0f, juce::Font::bold));
        addAndMakeVisible (title_);

        filter_.setTextToShowWhenEmpty ("Search by name, maker or path", juce::Colours::grey);
        filter_.onTextChange = [this] { rebuildFiltered(); };
        addAndMakeVisible (filter_);

        list_.setRowHeight (30);
        addAndMakeVisible (list_);

        addButton_.setButtonText ("Add to chain");
        addButton_.setTooltip ("Append the selected plugin to the active profile's chain.");
        addButton_.onClick = [this] { chooseSelected(); };
        addAndMakeVisible (addButton_);

        rescanButton_.setButtonText ("Rescan");
        rescanButton_.setTooltip ("Clear the skip list and reload every plugin from disk.");
        rescanButton_.onClick = [this] { startScan (true); };
        addAndMakeVisible (rescanButton_);

        closeButton_.setButtonText ("Close");
        closeButton_.onClick = [this] { hideWindow(); };
        addAndMakeVisible (closeButton_);

        status_.setColour (juce::Label::textColourId, juce::Colours::grey);
        status_.setFont (juce::Font (12.0f));
        status_.setJustificationType (juce::Justification::centredLeft);
        status_.setText ("Listing cached plugins...", juce::dontSendNotification);
        addAndMakeVisible (status_);

        progressBar_.setPercentageDisplay (false);
        progressBar_.setVisible (false);
        addAndMakeVisible (progressBar_);

        rebuildFiltered();
        startScan (false);

        debugLog ("PluginBrowser::Content constructed");
    }

    ~Content() override
    {
        stopTimer();
        scanner_.reset();
        debugLog ("PluginBrowser::Content destructed");
    }

    void paint (juce::Graphics& graphics) override
    {
        graphics.fillAll (juce::Colour (0xff202024));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);

        title_.setBounds (area.removeFromTop (26));
        area.removeFromTop (6);
        filter_.setBounds (area.removeFromTop (28));
        area.removeFromTop (8);

        auto buttons = area.removeFromBottom (30);
        addButton_.setBounds (buttons.removeFromLeft (120));
        buttons.removeFromLeft (8);
        rescanButton_.setBounds (buttons.removeFromLeft (90));
        closeButton_.setBounds (buttons.removeFromRight (90));

        area.removeFromBottom (6);
        auto statusRow = area.removeFromBottom (22);
        statusRow.removeFromRight (8);
        progressBar_.setBounds (statusRow.removeFromRight (150));
        status_.setBounds (statusRow);

        list_.setBounds (area);
    }

    void visibilityChanged() override
    {
        if (isShowing())
            filter_.grabKeyboardFocus();
    }

private:
    juce::AudioPluginFormat* scanFormat() const
    {
        for (int i = 0; i < formats_.getNumFormats(); ++i)
        {
            if (auto* format = formats_.getFormat (i); format != nullptr && format->canScanForPlugins())
                return format;
        }

        return nullptr;
    }

    void loadCache()
    {
        const auto file = catalogFile();

        if (! file.existsAsFile())
            return;

        if (auto xml = juce::XmlDocument::parse (file))
            knownPlugins_.recreateFromXml (*xml);
    }

    void saveCache()
    {
        const auto file = catalogFile();

        if (! file.getParentDirectory().createDirectory().wasOk())
            return;

        if (auto xml = knownPlugins_.createXml())
            xml->writeTo (file);
    }

    void startScan (bool rescanAll)
    {
        auto* format = scanFormat();

        if (format == nullptr)
        {
            status_.setText ("No scannable plugin format is available.", juce::dontSendNotification);
            return;
        }

        rescanAll_ = rescanAll;
        progress_ = 0.0;
        scannedName_ = {};

        status_.setText (rescanAll ? "Rescanning installed VST3 plugins..."
                                   : "Looking for installed VST3 plugins...",
                         juce::dontSendNotification);

        if (rescanAll)
            knownPlugins_.clearBlacklistedFiles();

        rescanButton_.setEnabled (false);
        progressBar_.setVisible (true);

        // Build the scanner with an empty search path and supply the file list
        // ourselves, so unchanged bundles are not reloaded just because their
        // identifier is the inner binary.
        scanner_ = std::make_unique<juce::PluginDirectoryScanner> (knownPlugins_,
                                                                   *format,
                                                                   juce::FileSearchPath(),
                                                                   true,
                                                                   deadMansPedalFile(),
                                                                   false);
        scanner_->setFilesOrIdentifiersToScan (collectScanFiles (knownPlugins_, *format, rescanAll));
        startTimer (10);
        debugLog ("PluginBrowser::startScan rescanAll=%d", rescanAll ? 1 : 0);
    }

    void finishScan()
    {
        stopTimer();

        // Files that yielded no plugin types are remembered so later openings do
        // not pay for them again. A manual rescan clears the list.
        const auto failed = scanner_ != nullptr ? scanner_->getFailedFiles() : juce::StringArray();
        scanner_.reset();

        for (const auto& file : failed)
            knownPlugins_.addToBlacklist (file);

        progress_ = 1.0;
        progressBar_.setVisible (false);

        auto* format = scanFormat();

        if (format != nullptr)
        {
            for (const auto& type : knownPlugins_.getTypes())
            {
                if (! format->doesPluginStillExist (type))
                    knownPlugins_.removeType (type);
            }
        }

        saveCache();
        rebuildFiltered();
        rescanButton_.setEnabled (true);
        debugLog ("PluginBrowser::finishScan %d plugins", knownPlugins_.getNumTypes());
    }

    void timerCallback() override
    {
        if (scanner_ == nullptr)
        {
            stopTimer();
            return;
        }

        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 40.0;

        while (juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            if (! scanner_->scanNextFile (! rescanAll_, scannedName_))
            {
                finishScan();
                return;
            }
        }

        progress_ = scanner_->getProgress();
        rebuildFiltered();
    }

    void rebuildFiltered()
    {
        const auto filter = filter_.getText().trim();

        filtered_.clearQuick();

        for (const auto& type : knownPlugins_.getTypes())
        {
            if (matchesFilter (type, filter))
                filtered_.add (type);
        }

        std::sort (filtered_.begin(), filtered_.end(),
                   [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
                   {
                       return displayName (a).compareIgnoreCase (displayName (b)) < 0;
                   });

        list_.updateContent();

        if (filtered_.isEmpty())
            list_.deselectAllRows();

        addButton_.setEnabled (list_.getSelectedRow() >= 0);
        updateStatus();
    }

    void updateStatus()
    {
        juce::String text;

        if (scanner_ != nullptr)
        {
            text << "Scanning ";
            text << (scannedName_.isNotEmpty() ? scannedName_ : juce::String ("..."));
            text << "  " << juce::roundToInt (progress_ * 100.0) << "%";
        }
        else if (knownPlugins_.getNumTypes() == 0)
        {
            text << "No VST3 plugins found in the standard install locations.";
        }
        else if (filtered_.size() != knownPlugins_.getNumTypes())
        {
            text << filtered_.size() << " of " << knownPlugins_.getNumTypes() << " plugins";
        }
        else
        {
            text << knownPlugins_.getNumTypes() << (knownPlugins_.getNumTypes() == 1 ? " plugin" : " plugins");
        }

        status_.setText (text, juce::dontSendNotification);
    }

    void hideWindow()
    {
        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
            window->setVisible (false);
    }

    void chooseSelected()
    {
        const auto row = list_.getSelectedRow();

        if (! juce::isPositiveAndBelow (row, filtered_.size()) || onPluginChosen_ == nullptr)
            return;

        onPluginChosen_ (filtered_.getReference (row));
    }

    int getNumRows() override
    {
        return filtered_.size();
    }

    void paintListBoxItem (int row, juce::Graphics& graphics, int width, int height,
                           bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, filtered_.size()))
            return;

        const auto& plugin = filtered_.getReference (row);

        if (selected)
            graphics.fillAll (juce::Colours::steelblue.withAlpha (0.4f));

        juce::String detail;
        detail << plugin.manufacturerName << (plugin.manufacturerName.isEmpty() ? "" : "  |  ")
               << plugin.pluginFormatName;

        graphics.setColour (juce::Colours::lightgrey);
        graphics.setFont (juce::Font (14.0f));
        graphics.drawText (displayName (plugin), 6, 0, width - 210, height,
                           juce::Justification::centredLeft, true);

        graphics.setColour (juce::Colours::grey);
        graphics.setFont (juce::Font (12.0f));
        graphics.drawText (detail, width - 300, 0, 294, height,
                           juce::Justification::centredRight, true);
    }

    void selectedRowsChanged (int) override
    {
        addButton_.setEnabled (list_.getSelectedRow() >= 0);
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override
    {
        chooseSelected();
    }

    void returnKeyPressed (int) override
    {
        chooseSelected();
    }

    PluginChosen onPluginChosen_;
    juce::AudioPluginFormatManager formats_;
    juce::KnownPluginList knownPlugins_;
    juce::Array<juce::PluginDescription> filtered_;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner_;
    double progress_ = 0.0;
    juce::String scannedName_;
    bool rescanAll_ = false;
    juce::Label title_;
    juce::TextEditor filter_;
    juce::ListBox list_;
    juce::TextButton addButton_;
    juce::TextButton rescanButton_;
    juce::TextButton closeButton_;
    juce::Label status_;
    juce::ProgressBar progressBar_;
};

PluginBrowser::PluginBrowser (PluginChosen onPluginChosen)
    : juce::DocumentWindow ("Select VST3 plugin", juce::Colours::darkgrey,
                            juce::DocumentWindow::closeButton)
{
    debugLog ("PluginBrowser::PluginBrowser enter");
    setUsingNativeTitleBar (true);
    content_ = std::make_unique<Content> (std::move (onPluginChosen));
    setContentOwned (content_.release(), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
    debugLog ("PluginBrowser::PluginBrowser exit");
}

PluginBrowser::~PluginBrowser()
{
    debugLog ("PluginBrowser::~PluginBrowser");
}

void PluginBrowser::closeButtonPressed()
{
    setVisible (false);
}

} // namespace sinefold
