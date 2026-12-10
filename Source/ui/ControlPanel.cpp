#include <juce_audio_processors/juce_audio_processors.h>

#include "ui/ControlPanel.h"

#include "asio/ShimDriver.h"
#include "chain/VstChain.h"
#include "config/ChainModel.h"
#include "platform/DebugLog.h"
#include "platform/HotKey.h"
#include "ui/PluginBrowser.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace sinefold
{
namespace
{

class EditorWindow final : public juce::DocumentWindow
{
public:
    EditorWindow (const juce::String& name, juce::AudioProcessorEditor* editor,
                  std::function<void()> onClosed)
        : juce::DocumentWindow (name, juce::Colours::darkgrey, juce::DocumentWindow::allButtons)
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
        setSize (680, 620);

        title_.setText ("SineFold Monitor", juce::dontSendNotification);
        title_.setFont (juce::Font (20.0f, juce::Font::bold));
        addAndMakeVisible (title_);

        status_.setJustificationType (juce::Justification::topLeft);
        status_.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        addAndMakeVisible (status_);

        juce::StringArray driverNames;

        for (const auto& name : driver_.availableDrivers())
            driverNames.add (name);

        device_.addItemList (driverNames, 1);
        device_.setText (driver_.settings().realDriverName, juce::dontSendNotification);
        addAndMakeVisible (device_);

        applyDevice_.setButtonText ("Use driver");
        applyDevice_.onClick = [this] { applyDevice(); };
        addAndMakeVisible (applyDevice_);

        realPanel_.setButtonText ("Real driver panel");
        realPanel_.onClick = [this] { openRealPanel(); };
        addAndMakeVisible (realPanel_);

        monitors_.setButtonText ("Monitors");
        monitors_.setRadioGroupId (1);
        monitors_.onClick = [this] { driver_.setActiveProfile (0); refreshStatus(); };
        addAndMakeVisible (monitors_);

        headphones_.setButtonText ("Headphones");
        headphones_.setRadioGroupId (1);
        headphones_.onClick = [this] { driver_.setActiveProfile (1); refreshStatus(); };
        addAndMakeVisible (headphones_);

        fade_.setRange (0.0, 100.0, 1.0);
        fade_.setValue (driver_.settings().fadeMs, juce::dontSendNotification);
        fade_.setTextValueSuffix (" ms");
        fade_.onValueChange = [this] { driver_.setFadeMs (static_cast<int> (fade_.getValue())); };
        addAndMakeVisible (fade_);

        fadeLabel_.setText ("Fade", juce::dontSendNotification);
        addAndMakeVisible (fadeLabel_);

        trim_.setRange (-24.0, 12.0, 0.1);
        trim_.setValue (driver_.settings().outputTrimDb, juce::dontSendNotification);
        trim_.setTextValueSuffix (" dB");
        trim_.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 20);
        trim_.setTooltip ("Output trim");
        trim_.onValueChange = [this] { driver_.setOutputTrimDb (trim_.getValue()); };
        addAndMakeVisible (trim_);

        trimLabel_.setText ("Trim", juce::dontSendNotification);
        addAndMakeVisible (trimLabel_);

        trayToggle_.setToggleState (driver_.settings().trayEnabled, juce::dontSendNotification);
        trayToggle_.onClick = [this] { updateTrayFromToggle(); };
        addAndMakeVisible (trayToggle_);

        hotkeyToggle_.setToggleState (driver_.settings().hotkeyEnabled, juce::dontSendNotification);
        hotkeyToggle_.onClick = [this] { updateHotKeyFromToggle(); };
        addAndMakeVisible (hotkeyToggle_);

        hotkeyButton_.setTooltip ("Click, then press the new global shortcut.");
        hotkeyButton_.onClick = [this] { startHotKeyCapture(); };
        addAndMakeVisible (hotkeyButton_);

        chainBypass_.onClick = [this] { driver_.setChainBypassed (chainBypass_.getToggleState()); refreshStatus(); };
        addAndMakeVisible (chainBypass_);

        chainTitle_.setText ("Active profile chain", juce::dontSendNotification);
        addAndMakeVisible (chainTitle_);

        slots_.setRowHeight (24);
        slots_.addMouseListener (this, true);
        addAndMakeVisible (slots_);

        chainHint_.setText ("Drag rows to reorder. Order and bypass apply after reconnecting the device.",
                            juce::dontSendNotification);
        chainHint_.setColour (juce::Label::textColourId, juce::Colours::grey);
        chainHint_.setFont (juce::Font (12.0f));
        addAndMakeVisible (chainHint_);

        addVst_.setButtonText ("Select VST3...");
        addVst_.onClick = [this] { showPluginBrowser(); };
        addAndMakeVisible (addVst_);

        removeVst_.setButtonText ("Remove");
        removeVst_.onClick = [this] { removePlugin(); };
        addAndMakeVisible (removeVst_);

        openEditor_.setButtonText ("Open editor");
        openEditor_.onClick = [this] { openEditor(); };
        addAndMakeVisible (openEditor_);

        saveState_.setButtonText ("Save chain state");
        saveState_.onClick = [this] { savePluginStates(); };
        addAndMakeVisible (saveState_);

        bypass_.setButtonText ("Bypass");
        bypass_.onClick = [this] { applyBypass(); };
        addAndMakeVisible (bypass_);

        error_.setColour (juce::Label::textColourId, juce::Colours::salmon);
        error_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (error_);

        startTimer (500);
        setWantsKeyboardFocus (true);
        refreshStatus();
        updateHotKeyButton();

        debugLog ("ControlPanel::Content constructed");
    }

    ~Content() override
    {
        debugLog ("ControlPanel::Content destructed");
    }

    void paint (juce::Graphics& graphics) override
    {
        graphics.fillAll (juce::Colour (0xff202024));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);

        title_.setBounds (area.removeFromTop (28));
        status_.setBounds (area.removeFromTop (72));

        auto deviceRow = area.removeFromTop (30);
        device_.setBounds (deviceRow.removeFromLeft (300));
        deviceRow.removeFromLeft (8);
        applyDevice_.setBounds (deviceRow.removeFromLeft (110));
        deviceRow.removeFromLeft (8);
        realPanel_.setBounds (deviceRow.removeFromLeft (150));

        area.removeFromTop (8);
        auto profileRow = area.removeFromTop (30);
        monitors_.setBounds (profileRow.removeFromLeft (110));
        profileRow.removeFromLeft (8);
        headphones_.setBounds (profileRow.removeFromLeft (110));

        area.removeFromTop (4);
        auto sliderRow = area.removeFromTop (30);
        fadeLabel_.setBounds (sliderRow.removeFromLeft (40));
        fade_.setBounds (sliderRow.removeFromLeft (140));
        sliderRow.removeFromLeft (18);
        trimLabel_.setBounds (sliderRow.removeFromLeft (40));
        trim_.setBounds (sliderRow.removeFromLeft (120));

        area.removeFromTop (8);
        auto utilityRow = area.removeFromTop (30);
        trayToggle_.setBounds (utilityRow.removeFromLeft (100));
        utilityRow.removeFromLeft (8);
        hotkeyToggle_.setBounds (utilityRow.removeFromLeft (135));
        utilityRow.removeFromLeft (8);
        hotkeyButton_.setBounds (utilityRow.removeFromLeft (180));
        utilityRow.removeFromLeft (8);
        chainBypass_.setBounds (utilityRow.removeFromLeft (120));

        area.removeFromTop (8);
        chainTitle_.setBounds (area.removeFromTop (24));
        slots_.setBounds (area.removeFromTop (200));
        chainHint_.setBounds (area.removeFromTop (20));

        auto buttonRow = area.removeFromTop (30);
        addVst_.setBounds (buttonRow.removeFromLeft (120));
        buttonRow.removeFromLeft (8);
        removeVst_.setBounds (buttonRow.removeFromLeft (90));
        buttonRow.removeFromLeft (8);
        openEditor_.setBounds (buttonRow.removeFromLeft (110));
        buttonRow.removeFromLeft (8);
        saveState_.setBounds (buttonRow.removeFromLeft (130));
        buttonRow.removeFromLeft (8);
        bypass_.setBounds (buttonRow.removeFromLeft (80));

        area.removeFromTop (8);
        error_.setBounds (area);
    }

private:
    ProfileSettings& currentProfile()
    {
        return driver_.settings().activeProfile == "headphones"
                   ? driver_.settings().headphones
                   : driver_.settings().monitors;
    }

    const ProfileSettings& currentProfile() const
    {
        return driver_.settings().activeProfile == "headphones"
                   ? driver_.settings().headphones
                   : driver_.settings().monitors;
    }

    int currentProfileIndex() const
    {
        return driver_.settings().activeProfile == "headphones" ? 1 : 0;
    }

    void reorderSlot (int from, int to)
    {
        auto& profile = currentProfile();

        // Capture the live state before the first move of a drag, while the
        // slot indices still line up; the reload after the drag then keeps the
        // current plugin state.
        if (! capturedForDrag_)
        {
            capturePluginStates();
            capturedForDrag_ = true;
        }

        if (! moveSlot (profile, from, to))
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
        auto& profile = currentProfile();

        if (! setSlotBypassed (profile, row, bypass_.getToggleState()))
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
        auto& profile = currentProfile();
        const auto valid = row >= 0 && row < static_cast<int> (profile.slots.size());

        bypass_.setEnabled (valid);
        bypass_.setToggleState (valid && profile.slots[static_cast<std::size_t> (row)].bypassed,
                                juce::dontSendNotification);
    }

    void updateTrayFromToggle()
    {
        driver_.setTrayEnabled (trayToggle_.getToggleState());
    }

    void updateHotKeyFromToggle()
    {
        if (! hotkeyToggle_.getToggleState())
        {
            driver_.disableHotKey();
            updateHotKeyButton();
            return;
        }

        const HotKeySpec spec { driver_.settings().hotkeyKeyCode,
                                driver_.settings().hotkeyModifiers };

        if (! spec.isUsable())
        {
            startHotKeyCapture();
            return;
        }

        applyHotKey (spec);
    }

    void applyHotKey (const HotKeySpec& spec)
    {
        std::string error;

        if (! driver_.setHotKey (spec, error))
        {
            capturingHotKey_ = false;
            hotkeyToggle_.setToggleState (false, juce::dontSendNotification);
            showError (error);
            updateHotKeyButton();
            return;
        }

        capturingHotKey_ = false;
        hotkeyToggle_.setToggleState (true, juce::dontSendNotification);
        updateHotKeyButton();
    }

    void updateHotKeyButton()
    {
        if (capturingHotKey_)
            return;

        const HotKeySpec spec { driver_.settings().hotkeyKeyCode,
                                driver_.settings().hotkeyModifiers };

        hotkeyButton_.setButtonText (spec.isUsable() ? juce::String (spec.description())
                                                     : juce::String ("Set shortcut..."));
    }

    void startHotKeyCapture()
    {
        capturingHotKey_ = true;
        hotkeyButton_.setButtonText ("Press shortcut...");
        grabKeyboardFocus();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (! capturingHotKey_)
            return false;

        if (key.getKeyCode() == juce::KeyPress::escapeKey)
        {
            capturingHotKey_ = false;
            hotkeyToggle_.setToggleState (driver_.settings().hotkeyEnabled,
                                          juce::dontSendNotification);
            updateHotKeyButton();
            return true;
        }

        const auto spec = HotKeySpec::fromKeyPress (key);

        if (! spec.isUsable())
        {
            hotkeyButton_.setButtonText ("Use Ctrl or Alt + key");
            return true;
        }

        applyHotKey (spec);
        return true;
    }

    void selectedRowsChanged (int) override
    {
        refreshBypassToggle();
    }

    void showError (const std::string& error)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "SineFold Monitor",
                                                juce::String (error));
    }

    void refreshStatus()
    {
        syncChainGeneration();

        const auto status = driver_.status();

        juce::String text;
        text << (status.initialized ? "Initialised" : "Not initialised")
             << "  |  real driver: " << (status.realDriverOpen ? status.realDriverName : "not connected")
             << "\nchannels: " << status.inputChannels << " in / " << status.outputChannels << " out"
             << "  |  buffer: " << status.bufferSize
             << "  |  rate: " << static_cast<int> (status.sampleRate) << " Hz"
             << "\nlatency: " << status.inputLatency << " in / " << status.outputLatency << " out samples"
             << "  |  chain: "
             << (status.chainBypassed ? "bypassed" : (status.chainActive ? "active" : "dry"));

        status_.setText (text, juce::dontSendNotification);
        error_.setText (status.error, juce::dontSendNotification);

        const auto profile = driver_.settings().activeProfile;
        monitors_.setToggleState (profile != "headphones", juce::dontSendNotification);
        headphones_.setToggleState (profile == "headphones", juce::dontSendNotification);

        if (! fade_.isMouseButtonDown())
            fade_.setValue (driver_.settings().fadeMs, juce::dontSendNotification);

        if (! trim_.isMouseButtonDown())
            trim_.setValue (driver_.settings().outputTrimDb, juce::dontSendNotification);

        trayToggle_.setToggleState (driver_.settings().trayEnabled, juce::dontSendNotification);
        hotkeyToggle_.setToggleState (driver_.settings().hotkeyEnabled, juce::dontSendNotification);
        chainBypass_.setToggleState (status.chainBypassed, juce::dontSendNotification);
        refreshBypassToggle();
        updateHotKeyButton();

        slots_.updateContent();
        slots_.repaint();
    }

    void applyDevice()
    {
        std::string error;

        if (! driver_.updateRealDriverName (device_.getText().toStdString(), error))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "SineFold Monitor",
                                                    juce::String (error));
            return;
        }

        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "SineFold Monitor",
                                                "Saved. Restart the host to connect the new real driver.");
    }

    void openRealPanel()
    {
        if (driver_.openRealDriverPanel() != ASE_OK)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                    "SineFold Monitor",
                                                    "The real driver is not connected.");
    }

    void showPluginBrowser()
    {
        if (pluginBrowser_ == nullptr)
            pluginBrowser_ = std::make_unique<PluginBrowser> (
                [this] (const juce::PluginDescription& description) { addPlugin (description); });

        pluginBrowser_->setVisible (true);
        pluginBrowser_->toFront (true);
    }

    void addPlugin (const juce::PluginDescription& description)
    {
        // Keep the current plugin state in the settings before the slot list
        // changes, so the reload can restore it.
        capturePluginStates();

        auto& profile = currentProfile();
        profile.slots.push_back ({ description.fileOrIdentifier.toStdString(), "", false, 1.0f });

        if (pluginBrowser_ != nullptr)
            pluginBrowser_->setVisible (false);

        commitChainEdit();
    }

    void removePlugin()
    {
        const auto row = slots_.getSelectedRow();
        auto& profile = currentProfile();

        if (row < 0 || row >= static_cast<int> (profile.slots.size()))
            return;

        capturePluginStates();
        profile.slots.erase (profile.slots.begin() + row);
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
            juce::AlertWindow::showMessageBoxAsync (
                juce::MessageBoxIconType::InfoIcon,
                "SineFold Monitor",
                "Saved. The host is streaming, so reconnect the device or restart the host to apply the change.");
        }

        refreshStatus();
    }

    void savePluginStates()
    {
        if (! capturePluginStates())
        {
            juce::AlertWindow::showMessageBoxAsync (
                juce::MessageBoxIconType::InfoIcon,
                "SineFold Monitor",
                "The chain has changes waiting for a reconnect, so the plugin state cannot be matched to the slots.");
            return;
        }

        if (! persistSettings())
            return;

        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "SineFold Monitor",
                                                "Chain state saved.");
    }

    // Copies the live plugin state into the settings model. Returns false
    // without touching anything when the live chain no longer matches the
    // settings slot list (an edit waiting for the next reconnect), because the
    // slot indices would not line up.
    bool capturePluginStates()
    {
        if (chainOutOfSync_)
            return false;

        auto capture = [this] (int index, ProfileSettings& profile)
        {
            auto* chain = driver_.getVstChain (index);

            if (chain == nullptr)
                return;

            const auto count = std::min (static_cast<int> (profile.slots.size()),
                                         chain->getNumSlots());

            for (int i = 0; i < count; ++i)
            {
                auto* plugin = chain->getPlugin (i);

                if (plugin == nullptr)
                    continue;

                juce::MemoryBlock state;
                plugin->getStateInformation (state);
                profile.slots[static_cast<std::size_t> (i)].stateBase64 =
                    state.toBase64Encoding().toStdString();
            }
        };

        capture (0, driver_.settings().monitors);
        capture (1, driver_.settings().headphones);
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
        auto* chain = driver_.getVstChain (currentProfileIndex());

        if (chain == nullptr || row < 0 || row >= chain->getNumSlots())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                    "SineFold Monitor",
                                                    "That slot is not loaded. Reconnect the device first.");
            return;
        }

        auto* plugin = chain->getPlugin (row);

        if (plugin == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                    "SineFold Monitor",
                                                    "That slot is not loaded.");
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
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "SineFold Monitor",
                                                "This plugin did not provide an editor window.");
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
        return static_cast<int> (currentProfile().slots.size());
    }

    void paintListBoxItem (int row, juce::Graphics& graphics, int width, int height,
                           bool selected) override
    {
        const auto& profile = currentProfile();

        if (row < 0 || row >= static_cast<int> (profile.slots.size()))
            return;

        if (selected)
            graphics.fillAll (juce::Colours::steelblue.withAlpha (0.4f));

        const auto& slot = profile.slots[static_cast<std::size_t> (row)];
        juce::String text;
        text << (row + 1) << ".  " << slotDisplayName (row);
        text << (slot.bypassed ? "  [bypassed]" : "");

        graphics.setColour (juce::Colours::lightgrey);
        graphics.drawText (text, 4, 0, width - 8, height, juce::Justification::centredLeft, true);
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
        const auto& profile = currentProfile();

        if (row < 0 || row >= static_cast<int> (profile.slots.size()))
            return {};

        const auto& slot = profile.slots[static_cast<std::size_t> (row)];

        if (! slot.name.empty())
            return juce::String (slot.name);

        if (auto* chain = driver_.getVstChain (currentProfileIndex()))
        {
            if (row < chain->getNumSlots())
            {
                if (auto* plugin = chain->getPlugin (row))
                    return plugin->getName();
            }
        }

        return juce::File (juce::String (slot.path)).getFileNameWithoutExtension();
    }

    void showSlotMenu (int row)
    {
        if (row < 0 || row >= static_cast<int> (currentProfile().slots.size()))
            return;

        slots_.selectRow (row);

        juce::PopupMenu menu;
        menu.addItem (1, "Open editor");
        menu.addItem (2, "Rename...");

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
        if (row < 0 || row >= static_cast<int> (currentProfile().slots.size()))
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

                                        auto& profile = currentProfile();

                                        if (row < 0 || row >= static_cast<int> (profile.slots.size()))
                                            return;

                                        profile.slots[static_cast<std::size_t> (row)].name =
                                            alert->getTextEditorContents ("name").trim().toStdString();

                                        persistSettings();
                                        refreshStatus();
                                    }),
                                true);

        // The modal window itself takes focus, so hand it to the text field.
        if (auto* text = alert->getTextEditor ("name"))
            text->grabKeyboardFocus();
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

    bool capturingHotKey_ = false;
    bool capturedForDrag_ = false;
    bool chainOutOfSync_ = false;
    int dragRow_ = -1;
    bool draggingRow_ = false;
    unsigned chainGeneration_ = 0;
    juce::Label title_;
    juce::Label status_;
    juce::ComboBox device_;
    juce::TextButton applyDevice_;
    juce::TextButton realPanel_;
    juce::ToggleButton monitors_ { "Monitors" };
    juce::ToggleButton headphones_ { "Headphones" };
    juce::Slider fade_;
    juce::Label fadeLabel_;
    juce::Slider trim_;
    juce::Label trimLabel_;
    juce::ToggleButton trayToggle_ { "Tray icon" };
    juce::ToggleButton hotkeyToggle_ { "Global hotkey" };
    juce::TextButton hotkeyButton_;
    juce::ToggleButton chainBypass_ { "Bypass chain" };
    juce::Label chainTitle_;
    juce::ListBox slots_;
    juce::Label chainHint_;
    juce::TextButton addVst_;
    juce::TextButton removeVst_;
    juce::TextButton openEditor_;
    juce::TextButton saveState_;
    juce::ToggleButton bypass_ { "Bypass" };
    juce::Label error_;
    std::unique_ptr<PluginBrowser> pluginBrowser_;
    std::vector<EditorEntry> editorWindows_;
};

ControlPanel::ControlPanel (ShimDriver& driver)
    : juce::DocumentWindow ("SineFold Monitor", juce::Colours::darkgrey,
                            juce::DocumentWindow::allButtons)
{
    debugLog ("ControlPanel::ControlPanel enter");
    setUsingNativeTitleBar (true);
    content_ = std::make_unique<Content> (driver);
    setContentOwned (content_.release(), true);
    setResizable (true, false);
    centreWithSize (680, 620);
    debugLog ("ControlPanel::ControlPanel exit");
}

ControlPanel::~ControlPanel()
{
    debugLog ("ControlPanel::~ControlPanel");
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
