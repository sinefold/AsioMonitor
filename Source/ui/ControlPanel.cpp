#include <juce_audio_processors/juce_audio_processors.h>

#include "ui/ControlPanel.h"

#include "asio/ShimDriver.h"
#include "chain/VstChain.h"
#include "platform/DebugLog.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace sinefold
{
namespace
{

class EditorWindow final : public juce::DocumentWindow
{
public:
    EditorWindow (const juce::String& name, juce::AudioProcessorEditor* editor)
        : juce::DocumentWindow (name, juce::Colours::darkgrey, juce::DocumentWindow::allButtons)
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
    }
};

} // namespace

class ControlPanel::Content final : public juce::Component,
                                    private juce::Timer,
                                    private juce::ListBoxModel
{
public:
    explicit Content (ShimDriver& driver)
        : driver_ (driver)
        , slots_ ("chain", this)
    {
        setSize (680, 560);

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

        chainTitle_.setText ("Active profile chain", juce::dontSendNotification);
        addAndMakeVisible (chainTitle_);

        slots_.setRowHeight (24);
        addAndMakeVisible (slots_);

        addVst_.setButtonText ("Add VST3...");
        addVst_.onClick = [this] { addPlugin(); };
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

        error_.setColour (juce::Label::textColourId, juce::Colours::salmon);
        error_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (error_);

        startTimer (500);
        refreshStatus();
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
        chainTitle_.setBounds (area.removeFromTop (24));
        slots_.setBounds (area.removeFromTop (220));

        auto buttonRow = area.removeFromTop (30);
        addVst_.setBounds (buttonRow.removeFromLeft (110));
        buttonRow.removeFromLeft (8);
        removeVst_.setBounds (buttonRow.removeFromLeft (90));
        buttonRow.removeFromLeft (8);
        openEditor_.setBounds (buttonRow.removeFromLeft (110));
        buttonRow.removeFromLeft (8);
        saveState_.setBounds (buttonRow.removeFromLeft (130));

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

    int currentProfileIndex() const
    {
        return driver_.settings().activeProfile == "headphones" ? 1 : 0;
    }

    void refreshStatus()
    {
        const auto status = driver_.status();

        juce::String text;
        text << (status.initialized ? "Initialised" : "Not initialised")
             << "  |  real driver: " << (status.realDriverOpen ? status.realDriverName : "not connected")
             << "\nchannels: " << status.inputChannels << " in / " << status.outputChannels << " out"
             << "  |  buffer: " << status.bufferSize
             << "  |  rate: " << static_cast<int> (status.sampleRate) << " Hz"
             << "\nlatency: " << status.inputLatency << " in / " << status.outputLatency << " out samples"
             << "  |  chain: " << (status.chainActive ? "active" : "dry");

        status_.setText (text, juce::dontSendNotification);
        error_.setText (status.error, juce::dontSendNotification);

        const auto profile = driver_.settings().activeProfile;
        monitors_.setToggleState (profile != "headphones", juce::dontSendNotification);
        headphones_.setToggleState (profile == "headphones", juce::dontSendNotification);

        if (! fade_.isMouseButtonDown())
            fade_.setValue (driver_.settings().fadeMs, juce::dontSendNotification);

        if (! trim_.isMouseButtonDown())
            trim_.setValue (driver_.settings().outputTrimDb, juce::dontSendNotification);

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

    void addPlugin()
    {
        fileChooser_ = std::make_unique<juce::FileChooser> ("Add VST3",
                                                            juce::File(),
                                                            "*.vst3");
        fileChooser_->launchAsync (juce::FileBrowserComponent::openMode
                                       | juce::FileBrowserComponent::canSelectFiles,
                                   [this] (const juce::FileChooser& chooser)
                                   {
                                       const auto file = chooser.getResult();

                                       if (! file.exists())
                                           return;

                                       auto& profile = currentProfile();
                                       profile.slots.push_back ({ file.getFullPathName().toStdString(),
                                                                  "", false, 1.0f });

                                       std::string error;

                                       if (! driver_.saveSettings (error))
                                       {
                                           juce::AlertWindow::showMessageBoxAsync (
                                               juce::MessageBoxIconType::WarningIcon,
                                               "SineFold Monitor",
                                               juce::String (error));
                                           return;
                                       }

                                       refreshStatus();
                                       juce::AlertWindow::showMessageBoxAsync (
                                           juce::MessageBoxIconType::InfoIcon,
                                           "SineFold Monitor",
                                           "Added. Reconnect the device or restart the host to load the chain.");
                                   });
    }

    void removePlugin()
    {
        const auto row = slots_.getSelectedRow();
        auto& profile = currentProfile();

        if (row < 0 || row >= static_cast<int> (profile.slots.size()))
            return;

        profile.slots.erase (profile.slots.begin() + row);
        std::string error;

        if (! driver_.saveSettings (error))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "SineFold Monitor",
                                                    juce::String (error));
            return;
        }

        refreshStatus();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "SineFold Monitor",
                                                "Removed. Reconnect the device or restart the host to apply.");
    }

    void savePluginStates()
    {
        auto saveProfile = [this] (int index, ProfileSettings& profile)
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

        saveProfile (0, driver_.settings().monitors);
        saveProfile (1, driver_.settings().headphones);

        std::string error;

        if (! driver_.saveSettings (error))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "SineFold Monitor",
                                                    juce::String (error));
            return;
        }

        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "SineFold Monitor",
                                                "Chain state saved.");
    }

    void openEditor()
    {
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

        if (auto* editor = plugin->createEditorIfNeeded())
        {
            auto window = std::make_unique<EditorWindow> (plugin->getName(), editor);
            window->setVisible (true);
            editorWindows_.push_back (std::move (window));
        }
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
        juce::String text (slot.path);
        text << (slot.bypassed ? "  [bypassed]" : "");

        graphics.setColour (juce::Colours::lightgrey);
        graphics.drawText (text, 4, 0, width - 8, height, juce::Justification::centredLeft);
    }

    void timerCallback() override
    {
        refreshStatus();
    }

    ShimDriver& driver_;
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
    juce::Label chainTitle_;
    juce::ListBox slots_;
    juce::TextButton addVst_;
    juce::TextButton removeVst_;
    juce::TextButton openEditor_;
    juce::TextButton saveState_;
    juce::Label error_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    std::vector<std::unique_ptr<EditorWindow>> editorWindows_;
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
    centreWithSize (680, 560);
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
