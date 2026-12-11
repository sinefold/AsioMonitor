#pragma once

#include "dsp/Convolution.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>

namespace sinefold
{

// The native convolution card shown below the EQ card: response graph, the
// loaded impulse-response file, the peak readout, a Normalise button and a
// Clear button. Edits are published immediately; the convolution is zero
// latency and runs after the EQ.
class ConvolutionPanel final : public juce::Component
{
public:
    ConvolutionPanel();
    ~ConvolutionPanel() override;

    // Loads settings into the panel without firing onSettingsChanged. The file
    // is read on the message thread when the path or sample rate changes.
    void setSettings (const ConvolutionSettings& settings, double sampleRate);
    const ConvolutionSettings& settings() const noexcept { return settings_; }

    void setSampleRate (double sampleRate);

    // Loads an impulse response and replaces the current one. Does not fire
    // onSettingsChanged; the owner calls it after the file chooser succeeds.
    bool loadFile (const juce::File& file, std::string& error);

    // Called after every user edit (Normalise or Clear). Load uses onBrowse.
    std::function<void()> onSettingsChanged;
    std::function<void()> onBrowse;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Graph;

    bool refreshAnalysis();
    void updateDisplay();
    void normalise();
    void clear();
    void notifyChanged();

    ConvolutionSettings settings_;
    std::unique_ptr<ImpulseResponseFile> source_;
    juce::AudioBuffer<float> responseIr_;
    ConvolutionResponse response_;
    std::string loadedPath_;
    std::string analysisError_;
    double sampleRate_ = 48000.0;
    double analysisSampleRate_ = 0.0;
    bool peakOver_ = false;

    std::unique_ptr<Graph> graph_;
    std::unique_ptr<juce::Label> peakLabel_;
    std::unique_ptr<juce::Label> fileLabel_;
    std::unique_ptr<juce::Label> hintLabel_;
    std::unique_ptr<juce::TextButton> loadButton_;
    std::unique_ptr<juce::TextButton> clearButton_;
    std::unique_ptr<juce::TextButton> normaliseButton_;
};

} // namespace sinefold
