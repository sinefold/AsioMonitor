#pragma once

#include "dsp/Eq.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace sinefold
{

// The native EQ card shown above the plug-in chain: response graph, preamp,
// Normalise button and the ten Oratory-style bands. Edits are published
// immediately; the EQ is zero latency and has no bypass.
class EqPanel final : public juce::Component
{
public:
    EqPanel();
    ~EqPanel() override;

    // Loads settings into the controls without firing onSettingsChanged.
    void setSettings (const EqSettings& settings, double sampleRate);
    const EqSettings& settings() const noexcept { return settings_; }

    void setSampleRate (double sampleRate);

    // Called after every user edit (band, type, preamp or Normalise).
    std::function<void()> onSettingsChanged;
    std::function<void()> onImportProfile;
    std::function<void()> onExportProfile;

    // Opens the built-in headphone list; the owner loads the chosen profile.
    std::function<void()> onChooseProfile;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Graph;
    class ValueField;

    void layoutBand (int band, juce::Rectangle<int> row, int typeWidth);
    void commitBand (int band);
    void commitPreamp();
    void normalise();
    void updateDisplay();
    void updatePeakReadout();
    void notifyChanged();

    EqSettings settings_;
    double sampleRate_ = 48000.0;
    bool updating_ = false;
    bool peakOver_ = false;
    int headerY_ = 0;

    std::unique_ptr<Graph> graph_;
    std::unique_ptr<juce::Label> peakLabel_;
    std::unique_ptr<juce::Label> preampLabel_;
    std::unique_ptr<juce::Label> preampUnit_;
    std::unique_ptr<juce::Label> hintLabel_;
    std::unique_ptr<juce::TextButton> normaliseButton_;
    std::unique_ptr<juce::TextButton> headphonesButton_;
    std::unique_ptr<juce::TextButton> importProfileButton_;
    std::unique_ptr<juce::TextButton> exportProfileButton_;
    std::unique_ptr<ValueField> preamp_;
    std::array<std::unique_ptr<juce::ComboBox>, kEqBandCount> type_;
    std::array<std::unique_ptr<ValueField>, kEqBandCount> frequency_;
    std::array<std::unique_ptr<ValueField>, kEqBandCount> gain_;
    std::array<std::unique_ptr<ValueField>, kEqBandCount> q_;
    std::array<juce::Rectangle<int>, kEqBandCount> bandAreas_;
    std::array<juce::Rectangle<int>, kEqBandCount> typeAreas_;
    std::array<juce::Rectangle<int>, kEqBandCount> frequencyAreas_;
    std::array<juce::Rectangle<int>, kEqBandCount> gainAreas_;
    std::array<juce::Rectangle<int>, kEqBandCount> qAreas_;
};

} // namespace sinefold
