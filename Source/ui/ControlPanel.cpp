#include <juce_audio_processors/juce_audio_processors.h>

#include "ui/ControlPanel.h"

#include "asio/ShimDriver.h"
#include "chain/VstChain.h"
#include "config/ChainModel.h"
#include "platform/DebugLog.h"
#include "ui/ConvolutionPanel.h"
#include "ui/EqPanel.h"
#include "ui/HeadphoneBrowser.h"
#include "ui/PluginBrowser.h"
#include "ui/SineFoldLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace sinefold
{
namespace
{

// Where the reference EQ presets come from; shown as a link under the status
// strip so the attribution is visible without leaving the panel.
constexpr auto oratoryPresetsUrl
    = "https://www.reddit.com/r/oratory1990/wiki/index/list_of_presets/";

class EditorWindow final : public juce::DocumentWindow
{
public:
    EditorWindow (const juce::String& name, juce::AudioProcessorEditor* editor,
                  std::function<void()> onClosed)
        : juce::DocumentWindow (name, palette::background, juce::DocumentWindow::allButtons)
        , onClosed_ (std::move (onClosed))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (true, false);
        centreWithSize (getWidth(), getHeight());
    }

    void closeButtonPressed() override
    {
        debugLog ("EditorWindow::closeButtonPressed");
        setVisible (false);

        if (onClosed_ != nullptr)
            onClosed_();
    }

private:
    std::function<void()> onClosed_;
};

juce::File defaultTransferFolder()
{
    const auto documents = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    return documents.isDirectory() ? documents
                                   : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
}

void drawBrandMark (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto mark = area.withSizeKeepingCentre (44, 44).toFloat();

    g.setColour (palette::accent.withAlpha (0.10f));
    g.fillRoundedRectangle (mark, 12.0f);
    g.setColour (palette::accent.withAlpha (0.22f));
    g.drawRoundedRectangle (mark.reduced (0.5f), 12.0f, 1.0f);

    juce::Path wave;
    const auto left = mark.getX() + 9.0f;
    const auto right = mark.getRight() - 9.0f;
    const auto centreY = mark.getCentreY();
    constexpr int steps = 40;

    for (int i = 0; i <= steps; ++i)
    {
        const auto t = (float) i / (float) steps;
        const auto x = left + (right - left) * t;
        const auto y = centreY - 7.5f * std::sin (t * juce::MathConstants<float>::twoPi);

        if (i == 0)
            wave.startNewSubPath (x, y);
        else
            wave.lineTo (x, y);
    }

    g.setColour (palette::accent);
    g.strokePath (wave, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
}

// Live connection facts, drawn as one compact strip instead of a block of// label text. Errors replace the detail line so they never get lost.
class StatusBar final : public juce::Component
{
public:
    void setStatus (const DriverStatus& status, bool chainOutOfSync)
    {
        status_ = status;
        chainOutOfSync_ = chainOutOfSync;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto rounded = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (palette::card);
        g.fillRoundedRectangle (rounded, 10.0f);
        g.setColour (palette::cardBorder);
        g.drawRoundedRectangle (rounded, 10.0f, 1.0f);

        auto area = getLocalBounds().reduced (14, 6);
        auto topRow = area.removeFromTop (22);
        auto bottomRow = area;

        const auto connected = status_.initialized && status_.realDriverOpen;

        struct Chip
        {
            juce::String text;
            juce::Colour colour;
        };

        std::vector<Chip> chips;

        if (status_.inputChannels > 0 || status_.outputChannels > 0)
            chips.push_back ({ juce::String (status_.inputChannels) + " in / "
                                   + juce::String (status_.outputChannels) + " out",
                               palette::text });

        if (status_.sampleRate > 0.0)
        {
            auto rate = status_.sampleRate >= 1000.0
                            ? juce::String (status_.sampleRate / 1000.0, 1) + " kHz"
                            : juce::String (status_.sampleRate, 0) + " Hz";
            chips.push_back ({ std::move (rate), palette::text });
        }

        if (status_.bufferSize > 0)
            chips.push_back ({ juce::String (status_.bufferSize) + " samples", palette::text });

        if (status_.chainBypassed)
            chips.push_back ({ "Chain bypassed", palette::warning });
        else if (status_.chainActive)
            chips.push_back ({ "Chain active", palette::success });
        else
            chips.push_back ({ "Dry", palette::muted });

        if (chainOutOfSync_)
            chips.push_back ({ "Reconnect to apply", palette::warning });

        g.setFont (uiFont (10.5f, juce::Font::bold, 0.03f));

        std::vector<juce::Rectangle<int>> chipRects (chips.size());
        auto right = topRow.getRight();

        for (int i = static_cast<int> (chips.size()); --i >= 0;)
        {
            const auto width = juce::GlyphArrangement::getStringWidthInt (
                                   g.getCurrentFont(), chips[(std::size_t) i].text) + 16;
            chipRects[(std::size_t) i] = juce::Rectangle<int> (right - width, topRow.getY(),
                                                               width, topRow.getHeight())
                                             .withSizeKeepingCentre (width, 20);
            right -= width + 6;
        }

        for (std::size_t i = 0; i < chips.size(); ++i)
        {
            const auto rect = chipRects[i];

            if (rect.getX() < topRow.getX())
                continue;

            g.setColour (chips[i].colour.withAlpha (0.13f));
            g.fillRoundedRectangle (rect.toFloat(), 4.0f);
            g.setColour (chips[i].colour);
            g.drawText (chips[i].text, rect, juce::Justification::centred, false);
        }

        auto titleArea = topRow.withRight (right - 6);

        const auto dotColour = ! status_.error.empty() ? palette::danger
                             : connected ? palette::success
                             : status_.initialized ? palette::warning
                                                   : palette::muted;
        auto dotCell = titleArea.removeFromLeft (16).toFloat();
        auto dot = dotCell.withSizeKeepingCentre (14.0f, 14.0f);
        g.setColour (dotColour.withAlpha (0.18f));
        g.fillEllipse (dot);
        g.setColour (dotColour);
        g.fillEllipse (dot.reduced (4.0f));

        const auto headline = ! status_.error.empty() ? juce::String ("Error")
                            : connected ? juce::String ("Connected")
                            : status_.initialized ? juce::String ("No real driver")
                                                  : juce::String ("Not running");

        g.setFont (uiFont (13.0f, juce::Font::bold));
        g.setColour (! status_.error.empty() ? palette::danger : palette::text);
        const auto headlineWidth = juce::GlyphArrangement::getStringWidthInt (
            g.getCurrentFont(), headline);
        g.drawText (headline, titleArea.removeFromLeft (headlineWidth + 2),
                    juce::Justification::centredLeft, false);

        if (status_.realDriverOpen && ! status_.realDriverName.empty())
        {
            titleArea.removeFromLeft (8);
            g.setFont (uiFont (12.0f));
            g.setColour (palette::muted);
            g.drawFittedText (juce::String (status_.realDriverName), titleArea,
                              juce::Justification::centredLeft, 1);
        }

        if (! status_.error.empty())
        {
            g.setColour (palette::danger);
            g.setFont (uiFont (11.5f));
            g.drawFittedText (juce::String (status_.error), bottomRow,
                              juce::Justification::centredLeft, 2, 0.75f);
            return;
        }

        juce::String detail;

        if (status_.inputLatency > 0 || status_.outputLatency > 0)
            detail << "Latency " << status_.inputLatency << " in / "
                   << status_.outputLatency << " out samples";

        if (chainOutOfSync_)
        {
            if (detail.isNotEmpty())
                detail << "   |   ";

            detail << "Reconnect the device or restart the host to apply chain changes";
        }

        if (detail.isEmpty())
            detail << "Ready";

        g.setColour (palette::muted);
        g.setFont (uiFont (11.5f));
        g.drawFittedText (detail, bottomRow, juce::Justification::centredLeft, 1);
    }

private:
    DriverStatus status_;
    bool chainOutOfSync_ = false;
};

} // namespace

class ControlPanel::Content final : public juce::Component,
                                    private juce::Timer,
                                    private juce::ListBoxModel
{
public:
    Content (ShimDriver& driver)
        : driver_ (driver)
        , slots_ ("chain", this)
    {
        setSize (920, 1024);

        juce::StringArray driverNames;

        for (const auto& name : driver_.availableDrivers())
            driverNames.add (name);

        device_.addItemList (driverNames, 1);
        device_.setText (driver_.settings().realDriverName, juce::dontSendNotification);
        device_.setTooltip ("The real ASIO driver that feeds the monitor chain.");
        addAndMakeVisible (device_);

        applyDevice_.setButtonText ("Connect");
        applyDevice_.setTooltip ("Save the selected driver; it connects on the next host start.");
        applyDevice_.getProperties().set ("sinefoldAccent", true);
        applyDevice_.onClick = [this] { applyDevice(); };
        addAndMakeVisible (applyDevice_);

        realPanel_.setButtonText ("Driver panel");
        realPanel_.setTooltip ("Open the real ASIO driver's own control panel.");
        realPanel_.onClick = [this] { openRealPanel(); };
        addAndMakeVisible (realPanel_);

        chainSelector_.setTooltip ("Active monitoring chain.");
        chainSelector_.setTextWhenNothingSelected ("No chains");
        chainSelector_.onChange = [this] { chainSelectionChanged(); };
        addAndMakeVisible (chainSelector_);

        addChain_.setButtonText ("New chain");
        addChain_.setTooltip ("Create a new monitoring chain.");
        addChain_.onClick = [this] { addChain(); };
        addAndMakeVisible (addChain_);

        renameChain_.setButtonText ("Rename");
        renameChain_.setTooltip ("Rename the active chain.");
        renameChain_.onClick = [this] { renameActiveChain(); };
        addAndMakeVisible (renameChain_);

        removeChain_.setButtonText ("Remove");
        removeChain_.setTooltip ("Delete the active chain.");
        removeChain_.onClick = [this] { removeActiveChain(); };
        addAndMakeVisible (removeChain_);

        exportConfig_.setButtonText ("Export config");
        exportConfig_.setTooltip ("Save the complete configuration to a JSON file.");
        exportConfig_.onClick = [this] { exportConfiguration(); };
        addAndMakeVisible (exportConfig_);

        importConfig_.setButtonText ("Import config");
        importConfig_.setTooltip ("Load a complete configuration from a JSON file.");
        importConfig_.onClick = [this] { importConfiguration(); };
        addAndMakeVisible (importConfig_);

        exportChain_.setButtonText ("Export");
        exportChain_.setTooltip ("Save the active chain to a JSON file.");
        exportChain_.onClick = [this] { exportActiveChain(); };
        addAndMakeVisible (exportChain_);

        importChain_.setButtonText ("Import");
        importChain_.setTooltip ("Add a chain from a JSON file.");
        importChain_.onClick = [this] { importChain(); };
        addAndMakeVisible (importChain_);

        fade_.setRange (0.0, 100.0, 1.0);
        fade_.setValue (driver_.settings().fadeMs, juce::dontSendNotification);
        fade_.setTextValueSuffix (" ms");
        fade_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 22);
        fade_.setTooltip ("Crossfade time when switching chains.");
        fade_.onValueChange = [this] { driver_.setFadeMs (static_cast<int> (fade_.getValue())); };
        addAndMakeVisible (fade_);

        fadeLabel_.setText ("Fade", juce::dontSendNotification);
        fadeLabel_.setFont (uiFont (11.5f, juce::Font::bold));
        fadeLabel_.setColour (juce::Label::textColourId, palette::muted);
        addAndMakeVisible (fadeLabel_);

        trim_.setRange (-24.0, 12.0, 0.1);
        trim_.setValue (driver_.settings().outputTrimDb, juce::dontSendNotification);
        trim_.setTextValueSuffix (" dB");
        trim_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 22);
        trim_.setTooltip ("Output trim applied by the monitor chain.");
        trim_.onValueChange = [this] { driver_.setOutputTrimDb (trim_.getValue()); };
        addAndMakeVisible (trim_);

        trimLabel_.setText ("Trim", juce::dontSendNotification);
        trimLabel_.setFont (uiFont (11.5f, juce::Font::bold));
        trimLabel_.setColour (juce::Label::textColourId, palette::muted);
        addAndMakeVisible (trimLabel_);

        trayToggle_.setToggleState (driver_.settings().trayEnabled, juce::dontSendNotification);
        trayToggle_.setTooltip ("Show a chain switcher in the notification area.");
        trayToggle_.onClick = [this] { updateTrayFromToggle(); };
        addAndMakeVisible (trayToggle_);

        chainBypass_.setTooltip ("Pass the dry signal through the pinned latency.");
        chainBypass_.onClick = [this] { driver_.setChainBypassed (chainBypass_.getToggleState()); refreshStatus(); };
        addAndMakeVisible (chainBypass_);

        eqPanel_.onSettingsChanged = [this] { eqSettingsChanged(); };
        eqPanel_.onImportProfile = [this] { importEqProfile(); };
        eqPanel_.onExportProfile = [this] { exportEqProfile(); };
        eqPanel_.onChooseProfile = [this] { showHeadphoneBrowser(); };
        addAndMakeVisible (eqPanel_);

        convolutionPanel_.onSettingsChanged = [this] { convolutionSettingsChanged(); };
        convolutionPanel_.onBrowse = [this] { browseConvolutionFile(); };
        addAndMakeVisible (convolutionPanel_);

        slots_.setRowHeight (36);
        slots_.setColour (juce::ListBox::backgroundColourId, palette::background);
        slots_.setColour (juce::ListBox::outlineColourId, palette::cardBorder);
        slots_.setOutlineThickness (1);
        slots_.addMouseListener (this, true);
        addAndMakeVisible (slots_);

        emptyTitle_.setText ("No plug-ins in this chain", juce::dontSendNotification);
        emptyTitle_.setFont (uiFont (13.0f, juce::Font::bold));
        emptyTitle_.setColour (juce::Label::textColourId, palette::text);
        emptyTitle_.setJustificationType (juce::Justification::centred);
        emptyTitle_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (emptyTitle_);

        emptyHint_.setText ("Use Add plug-in to browse the installed VST3 effects.",
                            juce::dontSendNotification);
        emptyHint_.setFont (uiFont (11.5f));
        emptyHint_.setColour (juce::Label::textColourId, palette::muted);
        emptyHint_.setJustificationType (juce::Justification::centred);
        emptyHint_.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (emptyHint_);

        chainHint_.setText ("Drag rows to reorder  |  Order and bypass apply after the device reconnects.",
                            juce::dontSendNotification);
        chainHint_.setColour (juce::Label::textColourId, palette::muted);
        chainHint_.setFont (uiFont (11.0f));
        addAndMakeVisible (chainHint_);

        addVst_.setButtonText ("Add plug-in");
        addVst_.setTooltip ("Browse installed VST3 plug-ins and add one to the active chain.");
        addVst_.getProperties().set ("sinefoldAccent", true);
        addVst_.onClick = [this] { showPluginBrowser(); };
        addAndMakeVisible (addVst_);

        removeVst_.setButtonText ("Remove");
        removeVst_.setTooltip ("Remove the selected plug-in from the chain.");
        removeVst_.onClick = [this] { removePlugin(); };
        addAndMakeVisible (removeVst_);

        openEditor_.setButtonText ("Open editor");
        openEditor_.setTooltip ("Open the selected plug-in's editor.");
        openEditor_.onClick = [this] { openEditor(); };
        addAndMakeVisible (openEditor_);

        saveState_.setButtonText ("Save state");
        saveState_.setTooltip ("Store the live plug-in state in the settings.");
        saveState_.onClick = [this] { savePluginStates(); };
        addAndMakeVisible (saveState_);

        bypass_.setButtonText ("Bypass");
        bypass_.setTooltip ("Bypass the selected plug-in slot.");
        bypass_.onClick = [this] { applyBypass(); };
        addAndMakeVisible (bypass_);

        addAndMakeVisible (statusBar_);

        attribution_.setButtonText ("Thanks to Oratory1990 for Headphone Profiles");
        attribution_.setURL (juce::URL (oratoryPresetsUrl));
        attribution_.setTooltip ("Opens reddit.com/r/oratory1990/wiki/index/list_of_presets");
        attribution_.setColour (juce::HyperlinkButton::textColourId,
                                palette::muted.brighter (0.35f));
        {
            auto linkFont = uiFont (12.5f);
            linkFont.setUnderline (true);
            attribution_.setFont (linkFont, false, juce::Justification::centred);
        }
        addAndMakeVisible (attribution_);

        tooltipWindow_ = std::make_unique<juce::TooltipWindow> (this, 600);
        tooltipWindow_->setLookAndFeel (&sineFoldLookAndFeel());

        startTimer (500);
        refreshChainSelector();
        refreshEqPanel();
        refreshConvolutionPanel();
        refreshStatus();

        debugLog ("ControlPanel::Content constructed");
    }

    ~Content() override
    {
        debugLog ("ControlPanel::Content destructed");
    }

    void paint (juce::Graphics& graphics) override
    {
        graphics.fillAll (palette::background);

        auto header = headerArea_;
        drawBrandMark (graphics, header.removeFromLeft (44));
        header.removeFromLeft (12);

        auto textArea = header.reduced (0, 5);
        auto titleRow = textArea.removeFromTop (26);

        graphics.setFont (uiFont (21.0f, juce::Font::bold));
        graphics.setColour (palette::text);
        graphics.drawText ("SineFold Monitor", titleRow, juce::Justification::centredLeft, false);

        graphics.setFont (uiFont (11.5f));
        graphics.setColour (palette::muted);
        graphics.drawText ("Virtual ASIO monitor chain", textArea,
                           juce::Justification::centredLeft, false);

        drawSectionCard (graphics, deviceCard_, "DEVICE");
        drawSectionCard (graphics, monitoringCard_, "MONITORING");
        drawSectionCard (graphics, chainCard_, "CHAIN BANK");
        drawSectionCard (graphics, pluginCard_, "PLUG-INS");

        if (! pluginCard_.isEmpty())
        {
            auto titleArea = pluginCard_.reduced (14, 0).removeFromTop (26);
            titleArea = titleArea.removeFromRight (titleArea.getWidth() / 2);
            graphics.setFont (uiFont (10.5f, juce::Font::bold, 0.10f));
            graphics.setColour (palette::accent);
            graphics.drawText (juce::String (chainName (driver_.settings(), activeChainIndex())),
                               titleArea, juce::Justification::centredRight, true);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (18);

        headerArea_ = area.removeFromTop (52);

        auto headerButtons = headerArea_.withTrimmedLeft (headerArea_.getWidth() - 224);
        headerButtons = headerButtons.withSizeKeepingCentre (224, 28);
        exportConfig_.setBounds (headerButtons.removeFromLeft (110));
        headerButtons.removeFromLeft (8);
        importConfig_.setBounds (headerButtons.removeFromLeft (106));

        area.removeFromTop (10);

        auto attributionRow = area.removeFromBottom (20);
        area.removeFromBottom (6);
        attribution_.setBounds (attributionRow);
        attribution_.changeWidthToFitText();
        attribution_.setSize (attribution_.getWidth() + 10, attribution_.getHeight());
        attribution_.setCentrePosition (attributionRow.getCentreX(),
                                        attributionRow.getCentreY());

        statusCard_ = area.removeFromBottom (62);
        area.removeFromBottom (10);
        statusBar_.setBounds (statusCard_);

        auto topRow = area.removeFromTop (124);
        constexpr int columnGap = 12;
        const auto columnWidth = (topRow.getWidth() - columnGap) / 2;
        deviceCard_ = topRow.removeFromLeft (columnWidth);
        topRow.removeFromLeft (columnGap);
        monitoringCard_ = topRow;

        area.removeFromTop (12);
        chainCard_ = area.removeFromTop (96);
        area.removeFromTop (12);
        eqCard_ = area.removeFromTop (220);
        area.removeFromTop (12);
        convolutionCard_ = area.removeFromTop (150);
        area.removeFromTop (12);
        pluginCard_ = area;

        {
            auto inner = deviceCard_.reduced (14);
            inner.removeFromTop (26);
            device_.setBounds (inner.removeFromTop (32));
            inner.removeFromTop (6);

            auto buttonRow = inner.removeFromTop (30);
            applyDevice_.setBounds (buttonRow.removeFromLeft (110));
            buttonRow.removeFromLeft (8);
            realPanel_.setBounds (buttonRow.removeFromLeft (130));
        }

        {
            auto inner = monitoringCard_.reduced (14);
            inner.removeFromTop (26);

            auto toggles = inner.removeFromRight (126);
            inner.removeFromRight (12);
            chainBypass_.setBounds (toggles.removeFromTop (30));
            toggles.removeFromTop (8);
            trayToggle_.setBounds (toggles.removeFromTop (30));

            auto fadeRow = inner.removeFromTop (30);
            fadeLabel_.setBounds (fadeRow.removeFromLeft (34));
            fade_.setBounds (fadeRow);
            inner.removeFromTop (8);
            auto trimRow = inner.removeFromTop (30);
            trimLabel_.setBounds (trimRow.removeFromLeft (34));
            trim_.setBounds (trimRow);
        }

        {
            auto inner = chainCard_.reduced (14);
            auto titleRow = inner.removeFromTop (22);
            auto titleButtons = titleRow.removeFromRight (148);
            exportChain_.setBounds (titleButtons.removeFromLeft (70).withSizeKeepingCentre (70, 22));
            titleButtons.removeFromLeft (8);
            importChain_.setBounds (titleButtons.removeFromLeft (70).withSizeKeepingCentre (70, 22));
            inner.removeFromTop (6);

            auto row = inner.removeFromTop (32);
            constexpr int actionsWidth = 82 + 8 + 82 + 8 + 78;
            auto actions = row.removeFromRight (actionsWidth);
            row.removeFromRight (10);
            chainSelector_.setBounds (row);
            addChain_.setBounds (actions.removeFromLeft (82));
            actions.removeFromLeft (8);
            renameChain_.setBounds (actions.removeFromLeft (82));
            actions.removeFromLeft (8);
            removeChain_.setBounds (actions.removeFromLeft (78));
        }

        eqPanel_.setBounds (eqCard_);
        convolutionPanel_.setBounds (convolutionCard_);

        {
            auto inner = pluginCard_.reduced (14);
            inner.removeFromTop (24);

            auto toolbar = inner.removeFromTop (32);
            bypass_.setBounds (toolbar.removeFromRight (104));
            toolbar.removeFromRight (12);
            addVst_.setBounds (toolbar.removeFromLeft (112));
            toolbar.removeFromLeft (8);
            removeVst_.setBounds (toolbar.removeFromLeft (84));
            toolbar.removeFromLeft (8);
            openEditor_.setBounds (toolbar.removeFromLeft (100));
            toolbar.removeFromLeft (8);
            saveState_.setBounds (toolbar.removeFromLeft (96));

            inner.removeFromTop (8);
            chainHint_.setBounds (inner.removeFromTop (18));
            inner.removeFromTop (6);
            slots_.setBounds (inner);

            auto emptyArea = slots_.getBounds().reduced (24);
            auto empty = emptyArea.withSizeKeepingCentre (
                juce::jmin (emptyArea.getWidth(), 520), 42);
            emptyTitle_.setBounds (empty.removeFromTop (22));
            emptyHint_.setBounds (empty);
        }
    }

private:
    int chainCount() const
    {
        return static_cast<int> (driver_.settings().chains.size());
    }

    int activeChainIndex() const
    {
        if (chainCount() == 0)
            return 0;

        return std::clamp (driver_.settings().activeChain, 0, chainCount() - 1);
    }

    ChainSettings& currentChain()
    {
        return driver_.settings().chains[static_cast<std::size_t> (activeChainIndex())];
    }

    const ChainSettings& currentChain() const
    {
        return driver_.settings().chains[static_cast<std::size_t> (activeChainIndex())];
    }

    void chainSelectionChanged()
    {
        const auto index = chainSelector_.getSelectedItemIndex();

        if (index < 0 || index == activeChainIndex())
            return;

        driver_.setActiveChain (index);
        refreshStatus();
    }

    void refreshChainSelector()
    {
        const auto& settings = driver_.settings();

        chainSelector_.clear (juce::dontSendNotification);

        for (int i = 0; i < static_cast<int> (settings.chains.size()); ++i)
            chainSelector_.addItem (juce::String (chainName (settings, i)), i + 1);

        chainSelector_.setSelectedItemIndex (activeChainIndex(), juce::dontSendNotification);
        removeChain_.setEnabled (settings.chains.size() > 1);
    }

    // Loads the active chain's EQ into the card. The card does not edit
    // anything until the user touches a control, so this is safe to call from
    // the status timer.
    void refreshEqPanel (double sampleRate = 0.0)
    {
        if (chainCount() == 0)
            return;

        if (sampleRate <= 0.0)
        {
            const auto status = driver_.status();
            sampleRate = status.sampleRate > 0.0 ? status.sampleRate : 48000.0;
        }

        eqPanel_.setSettings (currentChain().eq, sampleRate);
        eqChain_ = activeChainIndex();
    }

    void eqSettingsChanged()
    {
        if (chainCount() == 0)
            return;

        auto& chain = currentChain();
        chain.eq = eqPanel_.settings();

        // The EQ is parameter-only and zero latency, so unlike the VST slots it
        // applies to the live chain immediately, even while the host streams.
        driver_.syncEqSettings (activeChainIndex());

        std::string error;

        if (! driver_.saveSettings (error))
            debugLog ("EQ settings save failed: %s", error.c_str());
    }

    // Loads the active chain's convolution settings into the card. The file is
    // read on the message thread only when the path or sample rate changes.
    void refreshConvolutionPanel (double sampleRate = 0.0)
    {
        if (chainCount() == 0)
            return;

        if (sampleRate <= 0.0)
        {
            const auto status = driver_.status();
            sampleRate = status.sampleRate > 0.0 ? status.sampleRate : 48000.0;
        }

        convolutionPanel_.setSettings (currentChain().convolution, sampleRate);
        convolutionChain_ = activeChainIndex();
    }

    void convolutionSettingsChanged()
    {
        if (chainCount() == 0)
            return;

        auto& chain = currentChain();
        chain.convolution = convolutionPanel_.settings();

        // Like the EQ, the convolution stage is zero latency and swaps its
        // impulse response at a block boundary, so it applies immediately.
        driver_.syncConvolutionSettings (activeChainIndex());

        std::string error;

        if (! driver_.saveSettings (error))
            debugLog ("Convolution settings save failed: %s", error.c_str());
    }

    void browseConvolutionFile()
    {
        showOpenChooser ("Load impulse response", defaultTransferFolder(),
                         [this] (const juce::File& file)
                         {
                             std::string error;

                             if (! convolutionPanel_.loadFile (file, error))
                             {
                                 showError ("Could not load the impulse response:\n" + error);
                                 return;
                             }

                             convolutionSettingsChanged();
                             showInfo ("Impulse response loaded:\n"
                                       + file.getFullPathName());
                         },
                         "*.wav;*.aif;*.aiff;*.flac");
    }

    void exportEqProfile()
    {
        if (chainCount() == 0)
            return;

        const auto eq = eqPanel_.settings();
        const auto name = chainName (driver_.settings(), activeChainIndex());
        const auto initial = defaultTransferFolder().getChildFile (
            juce::File::createLegalFileName (juce::String (name) + " EQ") + ".json");

        showSaveChooser ("Export EQ profile", initial,
                         [this, eq, name] (const juce::File& file)
                         {
                             std::string error;

                             if (! saveEqProfileToFile (eq, name, file, error))
                             {
                                 showError (error);
                                 return;
                             }

                             showInfo ("EQ profile exported to\n"
                                       + file.getFullPathName());
                         });
    }

    void importEqProfile()
    {
        showOpenChooser ("Import EQ profile", defaultTransferFolder(),
                         [this] (const juce::File& file)
                         {
                             EqSettings eq;
                             std::string name;
                             std::string error;

                             if (! loadEqProfileFromFile (file, eq, name, error))
                             {
                                 showError ("Could not import the EQ profile:\n" + error);
                                 return;
                             }

                             const auto status = driver_.status();
                             eqPanel_.setSettings (eq, status.sampleRate > 0.0
                                                           ? status.sampleRate
                                                           : 48000.0);
                             eqSettingsChanged();

                             auto message = juce::String ("EQ profile imported");
                             if (! name.empty())
                                 message += ": " + juce::String (name);

                             showInfo (message + ".");
                         });
    }

    void reorderSlot (int from, int to)
    {
        auto& chain = currentChain();

        // Capture the live state before the first move of a drag, while the
        // slot indices still line up; the reload after the drag then keeps the
        // current plugin state.
        if (! capturedForDrag_)
        {
            capturePluginStates();
            capturedForDrag_ = true;
        }

        if (! moveSlot (chain, from, to))
            return;

        std::string error;

        if (! driver_.saveSettings (error))
        {
            showError (error);
            return;
        }

        slots_.selectRow (to);
        refreshStatus();
    }

    void applyBypass()
    {
        const auto row = slots_.getSelectedRow();
        auto& chain = currentChain();

        if (! setSlotBypassed (chain, row, bypass_.getToggleState()))
            return;

        std::string error;

        if (! driver_.saveSettings (error))
        {
            showError (error);
            return;
        }

        refreshStatus();
    }

    void refreshBypassToggle()
    {
        const auto row = slots_.getSelectedRow();
        const auto& chain = currentChain();
        const auto valid = row >= 0 && row < static_cast<int> (chain.slots.size());

        bypass_.setEnabled (valid);
        bypass_.setToggleState (valid && chain.slots[static_cast<std::size_t> (row)].bypassed,
                                juce::dontSendNotification);
    }

    void updateTrayFromToggle()
    {
        driver_.setTrayEnabled (trayToggle_.getToggleState());
    }

    void selectedRowsChanged (int) override
    {
        refreshBypassToggle();
    }

    void showError (const std::string& error)
    {
        showWarning (juce::String (error));
    }

    void showInfo (const juce::String& message)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "SineFold Monitor", message, "OK", this);
    }

    void showWarning (const juce::String& message)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "SineFold Monitor", message, "OK", this);
    }

    void refreshStatus()
    {
        syncChainGeneration();

        const auto status = driver_.status();

        statusBar_.setStatus (status, chainOutOfSync_);

        if (chainSelector_.getNumItems() != chainCount())
            refreshChainSelector();
        else if (chainSelector_.getSelectedItemIndex() != activeChainIndex())
            chainSelector_.setSelectedItemIndex (activeChainIndex(), juce::dontSendNotification);

        removeChain_.setEnabled (chainCount() > 1);

        if (! fade_.isMouseButtonDown())
            fade_.setValue (driver_.settings().fadeMs, juce::dontSendNotification);

        if (! trim_.isMouseButtonDown())
            trim_.setValue (driver_.settings().outputTrimDb, juce::dontSendNotification);

        trayToggle_.setToggleState (driver_.settings().trayEnabled, juce::dontSendNotification);
        chainBypass_.setToggleState (status.chainBypassed, juce::dontSendNotification);
        refreshBypassToggle();

        if (activeChainIndex() != eqChain_)
            refreshEqPanel (status.sampleRate);
        else
            eqPanel_.setSampleRate (status.sampleRate);

        if (activeChainIndex() != convolutionChain_)
            refreshConvolutionPanel (status.sampleRate);
        else
            convolutionPanel_.setSampleRate (status.sampleRate);

        const auto noSlots = currentChain().slots.empty();
        emptyTitle_.setVisible (noSlots);
        emptyHint_.setVisible (noSlots);

        const auto activeName = juce::String (chainName (driver_.settings(), activeChainIndex()));

        if (activeName != paintedChainName_)
        {
            paintedChainName_ = activeName;
            repaint (pluginCard_.withHeight (26));
        }

        slots_.updateContent();
        slots_.repaint();
    }

    void applyDevice()
    {
        std::string error;

        if (! driver_.updateRealDriverName (device_.getText().toStdString(), error))
        {
            showWarning (juce::String (error));
            return;
        }

        showInfo ("Saved. Restart the host to connect the new real driver.");
    }

    void openRealPanel()
    {
        if (driver_.openRealDriverPanel() != ASE_OK)
            showInfo ("The real driver is not connected.");
    }

    void showPluginBrowser()
    {
        if (pluginBrowser_ == nullptr)
            pluginBrowser_ = std::make_unique<PluginBrowser> (
                [this] (const juce::PluginDescription& description) { addPlugin (description); });

        pluginBrowser_->setVisible (true);
        pluginBrowser_->toFront (true);
    }

    void showHeadphoneBrowser()
    {
        if (headphoneBrowser_ == nullptr)
            headphoneBrowser_ = std::make_unique<HeadphoneBrowser> (
                [this] (const EmbeddedProfile& profile) { loadEmbeddedProfile (profile); });

        headphoneBrowser_->setVisible (true);
        headphoneBrowser_->toFront (true);
    }

    // Replaces the active chain's EQ with a profile compiled into the driver.
    void loadEmbeddedProfile (const EmbeddedProfile& profile)
    {
        const auto status = driver_.status();

        eqPanel_.setSettings (profile.eq, status.sampleRate > 0.0 ? status.sampleRate
                                                                  : 48000.0);
        eqSettingsChanged();

        const auto label = profile.title.empty() ? juce::String (profile.name)
                                                 : juce::String (profile.title);
        showInfo ("EQ profile loaded: " + label + ".");
    }

    void addPlugin (const juce::PluginDescription& description)
    {
        // Keep the current plugin state in the settings before the slot list
        // changes, so the reload can restore it.
        capturePluginStates();

        auto& chain = currentChain();
        chain.slots.push_back ({ description.fileOrIdentifier.toStdString(), "", false, 1.0f });

        if (pluginBrowser_ != nullptr)
            pluginBrowser_->setVisible (false);

        commitChainEdit();
    }

    void removePlugin()
    {
        const auto row = slots_.getSelectedRow();
        auto& chain = currentChain();

        if (row < 0 || row >= static_cast<int> (chain.slots.size()))
            return;

        capturePluginStates();
        chain.slots.erase (chain.slots.begin() + row);
        commitChainEdit();
    }

    // Saves the chain edit and applies it to the live chain when the host has
    // no buffers open, so adding, removing or reordering does not always need
    // a reconnect. With a live stream the edit waits for the next reconnect.
    void commitChainEdit()
    {
        std::string error;

        if (! driver_.saveSettings (error))
        {
            showError (error);
            return;
        }

        applyChainToDriver();
    }

    void applyChainToDriver()
    {
        // A rebuild recreates the plugin instances, so release their windows
        // first. When the host holds buffers nothing is rebuilt.
        if (driver_.isChainIdle())
            closeEditorWindows();

        chainOutOfSync_ = ! driver_.reloadChainIfIdle();

        if (chainOutOfSync_)
        {
            showInfo ("Saved. The host is streaming, so reconnect the device or restart the host to apply the change.");
        }

        refreshStatus();
    }

    void savePluginStates()
    {
        if (! capturePluginStates())
        {
            showInfo ("The chain has changes waiting for a reconnect, so the plugin state cannot be matched to the slots.");
            return;
        }

        if (! persistSettings())
            return;

        showInfo ("Chain state saved.");
    }

    // Copies the live plugin state into the settings model. Returns false
    // without touching anything when the live chain no longer matches the
    // settings slot list (an edit waiting for the next reconnect), because the
    // slot indices would not line up.
    bool capturePluginStates()
    {
        if (chainOutOfSync_)
            return false;

        auto& chains = driver_.settings().chains;

        for (int index = 0; index < static_cast<int> (chains.size()); ++index)
        {
            auto* chain = driver_.getVstChain (index);

            if (chain == nullptr)
                continue;

            auto& settings = chains[static_cast<std::size_t> (index)];
            const auto count = std::min (static_cast<int> (settings.slots.size()),
                                         chain->getNumSlots());

            for (int i = 0; i < count; ++i)
            {
                auto* plugin = chain->getPlugin (i);

                if (plugin == nullptr)
                    continue;

                juce::MemoryBlock state;
                plugin->getStateInformation (state);
                settings.slots[static_cast<std::size_t> (i)].stateBase64 =
                    state.toBase64Encoding().toStdString();
            }
        }

        return true;
    }

    bool persistSettings()
    {
        std::string error;

        if (driver_.saveSettings (error))
            return true;

        showError (error);
        return false;
    }

    // Auto-save used when an editor closes; never posts an alert on success.
    void autoSaveChainState()
    {
        if (capturePluginStates())
            persistSettings();
    }

    void openEditor()
    {
        syncChainGeneration();

        const auto row = slots_.getSelectedRow();
        auto* chain = driver_.getVstChain (activeChainIndex());

        if (chain == nullptr || row < 0 || row >= chain->getNumSlots())
        {
            showInfo ("That slot is not loaded. Reconnect the device first.");
            return;
        }

        auto* plugin = chain->getPlugin (row);

        if (plugin == nullptr)
        {
            showInfo ("That slot is not loaded.");
            return;
        }

        // Closing an editor window only hides it, so the editor is still the
        // plugin's active one; show that window again instead of asking the
        // plugin for a second editor, which it would refuse.
        for (auto& entry : editorWindows_)
        {
            if (entry.plugin == plugin && entry.window != nullptr)
            {
                entry.window->setVisible (true);
                entry.window->toFront (true);
                return;
            }
        }

        if (auto* editor = plugin->createEditorAndMakeActive())
        {
            auto window = std::make_unique<EditorWindow> (plugin->getName(), editor,
                                                          [this] { autoSaveChainState(); });
            window->setVisible (true);
            editorWindows_.push_back ({ plugin, std::move (window) });
            return;
        }

        debugLog ("Open editor: no editor for '%s' hasEditor=%d",
                  plugin->getName().toRawUTF8(), plugin->hasEditor() ? 1 : 0);
        showInfo ("This plugin did not provide an editor window.");
    }

    // Rebuilding the chain destroys the plugin instances behind the editor
    // windows, so drop the windows whenever a rebuild is noticed.
    void syncChainGeneration()
    {
        const auto generation = driver_.chainGeneration();

        if (generation == chainGeneration_)
            return;

        chainGeneration_ = generation;
        chainOutOfSync_ = false;
        editorWindows_.clear();
    }

    void closeEditorWindows()
    {
        editorWindows_.clear();
    }

    int getNumRows() override
    {
        return static_cast<int> (currentChain().slots.size());
    }

    void paintListBoxItem (int row, juce::Graphics& graphics, int width, int height,
                           bool selected) override
    {
        const auto& chain = currentChain();

        if (row < 0 || row >= static_cast<int> (chain.slots.size()))
            return;

        const auto& slot = chain.slots[static_cast<std::size_t> (row)];
        const auto bounds = juce::Rectangle<int> (0, 0, width, height);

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

        auto badge = juce::Rectangle<float> (12.0f, ((float) height - 22.0f) * 0.5f, 22.0f, 22.0f);
        graphics.setColour (selected ? palette::accent.withAlpha (0.20f)
                                     : palette::control.withAlpha (0.9f));
        graphics.fillEllipse (badge);
        graphics.setColour (selected ? palette::accent : palette::muted);
        graphics.setFont (uiFont (10.5f, juce::Font::bold));
        graphics.drawText (juce::String (row + 1), badge.toNearestInt(),
                           juce::Justification::centred, false);

        auto textArea = bounds.withTrimmedLeft (44).withTrimmedRight (12);

        if (slot.bypassed)
        {
            auto chipArea = textArea.removeFromRight (72);
            textArea.removeFromRight (10);

            auto chip = chipArea.withSizeKeepingCentre (72, 18).toFloat();
            graphics.setColour (palette::warning.withAlpha (0.13f));
            graphics.fillRoundedRectangle (chip, 4.0f);
            graphics.setColour (palette::warning);
            graphics.setFont (uiFont (9.0f, juce::Font::bold, 0.10f));
            graphics.drawText ("BYPASSED", chip.toNearestInt(), juce::Justification::centred,
                               false);
        }

        graphics.setColour (selected ? palette::text : palette::text.withAlpha (0.9f));
        graphics.setFont (uiFont (13.0f));
        graphics.drawText (slotDisplayName (row), textArea,
                           juce::Justification::centredLeft, true);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        slots_.selectRow (row);
        openEditor();
    }

    // Row components handle their own mouse events, so reordering is driven by
    // a listener registered on the whole list instead of ListBox::mouseDrag.
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (! isChainListEvent (event))
            return;

        const auto row = rowForEvent (event);

        if (event.mods.isPopupMenu())
        {
            showSlotMenu (row);
            return;
        }

        dragRow_ = row;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! isChainListEvent (event) || dragRow_ < 0)
            return;

        if (! draggingRow_ && event.getDistanceFromDragStart() < 4)
            return;

        draggingRow_ = true;
        const auto target = rowForEvent (event);

        if (target >= 0 && target != dragRow_)
        {
            reorderSlot (dragRow_, target);
            dragRow_ = target;
        }
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (! isChainListEvent (event))
            return;

        const auto finishedDragging = draggingRow_;
        dragRow_ = -1;
        draggingRow_ = false;

        if (finishedDragging)
        {
            capturedForDrag_ = false;
            applyChainToDriver();
        }
    }

    bool isChainListEvent (const juce::MouseEvent& event) const
    {
        auto* source = event.eventComponent;

        if (source == nullptr || (source != &slots_ && ! slots_.isParentOf (source)))
            return false;

        // Ignore the list's scrollbars; only the visible rows take part in
        // drag reordering.
        auto* viewport = slots_.getViewport();
        const auto local = slots_.getLocalPoint (source, event.getPosition());

        return viewport == nullptr
               || (juce::isPositiveAndBelow (local.x, viewport->getMaximumVisibleWidth())
                   && juce::isPositiveAndBelow (local.y, viewport->getMaximumVisibleHeight()));
    }

    int rowForEvent (const juce::MouseEvent& event) const
    {
        if (event.eventComponent == nullptr)
            return -1;

        const auto local = slots_.getLocalPoint (event.eventComponent, event.getPosition());
        return slots_.getRowContainingPosition (local.x, local.y);
    }

    juce::String slotDisplayName (int row) const
    {
        const auto& chain = currentChain();

        if (row < 0 || row >= static_cast<int> (chain.slots.size()))
            return {};

        const auto& slot = chain.slots[static_cast<std::size_t> (row)];

        if (! slot.name.empty())
            return juce::String (slot.name);

        if (auto* live = driver_.getVstChain (activeChainIndex()))
        {
            if (row < live->getNumSlots())
            {
                if (auto* plugin = live->getPlugin (row))
                    return plugin->getName();
            }
        }

        return juce::File (juce::String (slot.path)).getFileNameWithoutExtension();
    }

    void showSlotMenu (int row)
    {
        if (row < 0 || row >= static_cast<int> (currentChain().slots.size()))
            return;

        slots_.selectRow (row);

        juce::PopupMenu menu;
        menu.addItem (1, "Open editor");
        menu.addItem (2, "Rename");

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&slots_),
                            [this, row] (int result)
                            {
                                if (result == 1)
                                {
                                    slots_.selectRow (row);
                                    openEditor();
                                }
                                else if (result == 2)
                                {
                                    renameSlot (row);
                                }
                            });
    }

    void renameSlot (int row)
    {
        if (row < 0 || row >= static_cast<int> (currentChain().slots.size()))
            return;

        auto* alert = new juce::AlertWindow (
            "Rename VST",
            "Name shown in the chain list. Leave it empty to use the plugin's name.",
            juce::MessageBoxIconType::NoIcon);

        alert->addTextEditor ("name", slotDisplayName (row), "Name");
        alert->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        alert->enterModalState (true, juce::ModalCallbackFunction::create (
                                    [this, row, alert] (int result)
                                    {
                                        if (result != 1)
                                            return;

                                        auto& chain = currentChain();

                                        if (row < 0 || row >= static_cast<int> (chain.slots.size()))
                                            return;

                                        chain.slots[static_cast<std::size_t> (row)].name =
                                            alert->getTextEditorContents ("name").trim().toStdString();

                                        persistSettings();
                                        refreshStatus();
                                    }),
                                true);

        // The modal window itself takes focus, so hand it to the text field.
        if (auto* text = alert->getTextEditor ("name"))
            text->grabKeyboardFocus();
    }

    void promptForChainName (const juce::String& title, const juce::String& message,
                             const juce::String& initial,
                             std::function<void (const juce::String&)> onAccepted)
    {
        auto* alert = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon);

        alert->addTextEditor ("name", initial, "Name");
        alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        alert->enterModalState (true, juce::ModalCallbackFunction::create (
                                    [alert, onAccepted] (int result)
                                    {
                                        if (result == 1 && onAccepted != nullptr)
                                            onAccepted (alert->getTextEditorContents ("name"));
                                    }),
                                true);

        if (auto* text = alert->getTextEditor ("name"))
            text->grabKeyboardFocus();
    }

    void addChain()
    {
        const auto initial = juce::String (uniqueChainName (driver_.settings(), "New chain"));

        promptForChainName ("New chain", "Name for the new monitoring chain.", initial,
                            [this] (const juce::String& name)
                            {
                                capturePluginStates();

                                const auto index = sinefold::addChain (driver_.settings(),
                                                                       name.toStdString());
                                driver_.setActiveChain (index);
                                refreshChainSelector();
                                commitChainEdit();
                            });
    }

    void renameActiveChain()
    {
        const auto index = activeChainIndex();
        const auto initial = juce::String (chainName (driver_.settings(), index));

        promptForChainName ("Rename chain",
                            "Name shown in the chain selector and the tray menu.", initial,
                            [this, index] (const juce::String& name)
                            {
                                sinefold::renameChain (driver_.settings(), index,
                                                       name.toStdString());
                                persistSettings();
                                driver_.refreshTray();
                                refreshChainSelector();
                                refreshStatus();
                            });
    }

    void removeActiveChain()
    {
        const auto index = activeChainIndex();
        auto& settings = driver_.settings();

        if (settings.chains.size() <= 1)
        {
            showInfo ("At least one chain is required.");
            return;
        }

        const auto name = juce::String (chainName (settings, index));

        juce::AlertWindow::showOkCancelBox (
            juce::MessageBoxIconType::QuestionIcon,
            "Remove chain",
            "Remove \"" + name + "\" and its plug-in slots?",
            "Remove", "Cancel", this,
            juce::ModalCallbackFunction::create (
                [this, index] (int result)
                {
                    if (result == 0)
                        return;

                    capturePluginStates();

                    if (! sinefold::removeChain (driver_.settings(), index))
                        return;

                    driver_.refreshTray();
                    refreshChainSelector();
                    commitChainEdit();
                }));
    }

    void showSaveChooser (const juce::String& title, const juce::File& initial,
                          std::function<void (const juce::File&)> onFile)
    {
        fileChooser_ = std::make_unique<juce::FileChooser> (title, initial, "*.json",
                                                            true, false, this);
        fileChooser_->launchAsync (juce::FileBrowserComponent::saveMode
                                       | juce::FileBrowserComponent::canSelectFiles
                                       | juce::FileBrowserComponent::warnAboutOverwriting,
                                   [onFile] (const juce::FileChooser& chooser)
                                   {
                                       const auto file = chooser.getResult();

                                       if (file.getFullPathName().isNotEmpty())
                                           onFile (file);
                                   });
    }

    void showOpenChooser (const juce::String& title, const juce::File& initial,
                          std::function<void (const juce::File&)> onFile,
                          const juce::String& wildcard = "*.json")
    {
        fileChooser_ = std::make_unique<juce::FileChooser> (title, initial, wildcard,
                                                            true, false, this);
        fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                       | juce::FileBrowserComponent::canSelectFiles,
                                   [onFile] (const juce::FileChooser& chooser)
                                   {
                                       const auto file = chooser.getResult();

                                       if (file.getFullPathName().isNotEmpty())
                                           onFile (file);
                                   });
    }

    void exportConfiguration()
    {
        if (! capturePluginStates())
        {
            showInfo ("The chain has changes waiting for a reconnect, so the plugin state cannot be matched to the slots.");
            return;
        }

        if (! persistSettings())
            return;

        showSaveChooser ("Export SineFold Monitor configuration",
                         defaultTransferFolder().getChildFile ("sinefold-monitor-config.json"),
                         [this] (const juce::File& file)
                         {
                             std::string error;

                             if (! driver_.settings().saveToFile (file, error))
                             {
                                 showError (error);
                                 return;
                             }

                             showInfo ("Configuration exported to\n" + file.getFullPathName());
                         });
    }

    void importConfiguration()
    {
        showOpenChooser ("Import SineFold Monitor configuration", defaultTransferFolder(),
                         [this] (const juce::File& file)
                         {
                             std::string error;
                             auto loaded = Settings::loadFromFile (file, error);

                             if (! error.empty())
                             {
                                 showError ("Could not import the configuration:\n" + error);
                                 return;
                             }

                             juce::AlertWindow::showOkCancelBox (
                                 juce::MessageBoxIconType::QuestionIcon,
                                 "Import configuration",
                                 "Replace the current configuration with \""
                                     + file.getFileName() + "\"?",
                                 "Import", "Cancel", this,
                                 juce::ModalCallbackFunction::create (
                                     [this, loaded] (int result)
                                     {
                                         if (result == 0)
                                             return;

                                         driver_.settings() = loaded;
                                         driver_.setTrayEnabled (driver_.settings().trayEnabled);
                                         device_.setText (driver_.settings().realDriverName,
                                                          juce::dontSendNotification);
                                         refreshChainSelector();
                                         refreshEqPanel();
                                         refreshConvolutionPanel();
                                         commitChainEdit();
                                     }));
                         });
    }

    void exportActiveChain()
    {
        if (! capturePluginStates())
        {
            showInfo ("The chain has changes waiting for a reconnect, so the plugin state cannot be matched to the slots.");
            return;
        }

        if (! persistSettings())
            return;

        const auto index = activeChainIndex();
        const auto name = juce::String (chainName (driver_.settings(), index));
        const auto fileName = juce::File::createLegalFileName (name) + ".json";

        showSaveChooser ("Export chain", defaultTransferFolder().getChildFile (fileName),
                         [this, index] (const juce::File& file)
                         {
                             const auto& chains = driver_.settings().chains;

                             if (index < 0 || index >= static_cast<int> (chains.size()))
                                 return;

                             std::string error;

                             if (! saveChainToFile (chains[static_cast<std::size_t> (index)],
                                                    file, error))
                             {
                                 showError (error);
                                 return;
                             }

                             showInfo ("Chain exported to\n" + file.getFullPathName());
                         });
    }

    void importChain()
    {
        showOpenChooser ("Import chain", defaultTransferFolder(),
                         [this] (const juce::File& file)
                         {
                             ChainSettings imported;
                             std::string error;

                             if (! loadChainFromFile (file, imported, error))
                             {
                                 showError ("Could not import the chain:\n" + error);
                                 return;
                             }

                             capturePluginStates();

                             auto& settings = driver_.settings();
                             const auto index = sinefold::addChain (settings, imported.name);
                             settings.chains[static_cast<std::size_t> (index)].slots =
                                 std::move (imported.slots);
                             settings.chains[static_cast<std::size_t> (index)].eq =
                                 std::move (imported.eq);
                             settings.chains[static_cast<std::size_t> (index)].convolution =
                                 std::move (imported.convolution);

                             driver_.setActiveChain (index);
                             refreshChainSelector();
                             refreshEqPanel();
                             refreshConvolutionPanel();
                             commitChainEdit();
                         });
    }

    void timerCallback() override
    {
        refreshStatus();
    }

    ShimDriver& driver_;
    struct EditorEntry
    {
        juce::AudioPluginInstance* plugin = nullptr;
        std::unique_ptr<EditorWindow> window;
    };

    bool capturedForDrag_ = false;
    bool chainOutOfSync_ = false;
    int dragRow_ = -1;
    bool draggingRow_ = false;
    unsigned chainGeneration_ = 0;
    juce::String paintedChainName_;
    juce::Rectangle<int> headerArea_;
    juce::Rectangle<int> deviceCard_;
    juce::Rectangle<int> monitoringCard_;
    juce::Rectangle<int> chainCard_;
    juce::Rectangle<int> eqCard_;
    juce::Rectangle<int> convolutionCard_;
    juce::Rectangle<int> pluginCard_;
    juce::Rectangle<int> statusCard_;
    juce::HyperlinkButton attribution_;
    juce::ComboBox device_;
    juce::TextButton applyDevice_;
    juce::TextButton realPanel_;
    juce::ComboBox chainSelector_;
    juce::TextButton addChain_;
    juce::TextButton renameChain_;
    juce::TextButton removeChain_;
    juce::TextButton exportConfig_;
    juce::TextButton importConfig_;
    juce::TextButton exportChain_;
    juce::TextButton importChain_;
    juce::Slider fade_;
    juce::Label fadeLabel_;
    juce::Slider trim_;
    juce::Label trimLabel_;
    juce::ToggleButton trayToggle_ { "Tray icon" };
    juce::ToggleButton chainBypass_ { "Bypass chain" };
    EqPanel eqPanel_;
    int eqChain_ = -1;
    ConvolutionPanel convolutionPanel_;
    int convolutionChain_ = -1;
    juce::ListBox slots_;
    juce::Label emptyTitle_;
    juce::Label emptyHint_;
    juce::Label chainHint_;
    juce::TextButton addVst_;
    juce::TextButton removeVst_;
    juce::TextButton openEditor_;
    juce::TextButton saveState_;
    juce::ToggleButton bypass_ { "Bypass" };
    StatusBar statusBar_;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    std::unique_ptr<PluginBrowser> pluginBrowser_;
    std::unique_ptr<HeadphoneBrowser> headphoneBrowser_;
    std::vector<EditorEntry> editorWindows_;
};

ControlPanel::ControlPanel (ShimDriver& driver)
    : juce::DocumentWindow ("SineFold Monitor", palette::background,
                            juce::DocumentWindow::allButtons)
{
    debugLog ("ControlPanel::ControlPanel enter");
    setLookAndFeel (&sineFoldLookAndFeel());
    setUsingNativeTitleBar (true);
    content_ = std::make_unique<Content> (driver);
    setContentOwned (content_.release(), true);
    setResizable (true, false);
    setResizeLimits (820, 984, 1400, 1400);
    centreWithSize (920, 1024);
    debugLog ("ControlPanel::ControlPanel exit");
}

ControlPanel::~ControlPanel()
{
    debugLog ("ControlPanel::~ControlPanel");
    setLookAndFeel (nullptr);
}

void ControlPanel::closeButtonPressed()
{
    debugLog ("ControlPanel::closeButtonPressed");
    setVisible (false);
}

void ControlPanel::show()
{
    debugLog ("ControlPanel::show enter");
    setVisible (true);
    toFront (true);
    debugLog ("ControlPanel::show exit visible=%d", isVisible() ? 1 : 0);
}

} // namespace sinefold
