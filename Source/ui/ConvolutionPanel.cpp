#include "ui/ConvolutionPanel.h"

#include "ui/SineFoldLookAndFeel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace sinefold
{
namespace
{

constexpr double displayMinDb = -30.0;
constexpr double displayMaxDb = 30.0;

juce::String formatDb (double value)
{
    if (std::abs (value) < 0.05)
        return "0.0 dB";

    return juce::String (value, 1) + " dB";
}

float frequencyToX (double frequency, juce::Rectangle<int> plot) noexcept
{
    const auto t = std::log (frequency / kConvolutionDisplayMinHz)
                   / std::log (kConvolutionDisplayMaxHz / kConvolutionDisplayMinHz);
    return static_cast<float> (plot.getX()) + static_cast<float> (t) * plot.getWidth();
}

float dbToY (double db, juce::Rectangle<int> plot) noexcept
{
    const auto t = (db - displayMinDb) / (displayMaxDb - displayMinDb);
    return static_cast<float> (plot.getBottom())
           - static_cast<float> (t) * static_cast<float> (plot.getHeight());
}

} // namespace

class ConvolutionPanel::Graph final : public juce::Component
{
public:
    Graph()
    {
        setInterceptsMouseClicks (false, false);
    }

    void update (const ConvolutionResponse& response, double gainDb)
    {
        response_ = response;
        gainDb_ = gainDb;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (palette::background);
        g.fillRoundedRectangle (bounds, 7.0f);
        g.setColour (palette::cardBorder);
        g.drawRoundedRectangle (bounds, 7.0f, 1.0f);

        auto plot = getLocalBounds().reduced (2);
        plot.removeFromLeft (32);
        plot.removeFromTop (6);
        plot.removeFromBottom (14);
        plot.removeFromRight (6);

        if (plot.getWidth() < 10 || plot.getHeight() < 10)
            return;

        const auto zeroY = dbToY (0.0, plot);

        const std::array<double, 7> dbLines { -30.0, -20.0, -10.0, 0.0,
                                              10.0, 20.0, 30.0 };
        g.setFont (uiFont (8.5f));

        for (const auto db : dbLines)
        {
            const auto y = dbToY (db, plot);
            g.setColour (db == 0.0 ? palette::cardBorder.brighter (0.30f)
                                   : palette::cardBorder.withAlpha (0.65f));
            g.drawHorizontalLine (juce::roundToInt (y), (float) plot.getX(),
                                  (float) plot.getRight());

            g.setColour (palette::muted.withAlpha (0.8f));
            const auto label = db > 0.0 ? "+" + juce::String ((int) db)
                                        : juce::String ((int) db);
            g.drawText (label,
                        juce::Rectangle<int> (1, juce::roundToInt (y) - 6, 29, 12),
                        juce::Justification::centredRight, false);
        }

        const std::array<double, 10> frequencyLines { 20.0, 50.0, 100.0, 200.0, 500.0,
                                                      1000.0, 2000.0, 5000.0, 10000.0,
                                                      20000.0 };

        for (const auto frequency : frequencyLines)
        {
            const auto x = frequencyToX (frequency, plot);
            g.setColour (palette::cardBorder.withAlpha (0.55f));
            g.drawVerticalLine (juce::roundToInt (x), (float) plot.getY(),
                                (float) plot.getBottom());
        }

        const std::array<std::pair<double, const char*>, 5> frequencyLabels {
            { { 20.0, "20" }, { 100.0, "100" }, { 1000.0, "1k" },
              { 10000.0, "10k" }, { 20000.0, "20k" } }
        };

        g.setColour (palette::muted.withAlpha (0.8f));
        g.setFont (uiFont (8.5f));

        for (const auto& [frequency, text] : frequencyLabels)
        {
            const auto x = frequencyToX (frequency, plot);
            auto labelArea = juce::Rectangle<int> (juce::roundToInt (x) - 16,
                                                   plot.getBottom() + 1, 32, 12);

            if (frequency >= kConvolutionDisplayMaxHz)
                labelArea.setRight (plot.getRight());

            g.drawText (text, labelArea, juce::Justification::centred, false);
        }

        if (! response_.valid || response_.db.empty())
        {
            g.setColour (palette::muted.withAlpha (0.85f));
            g.setFont (uiFont (11.0f));
            g.drawText ("No impulse response loaded", plot,
                        juce::Justification::centred, false);
            return;
        }

        std::vector<juce::Point<float>> points;
        points.reserve (response_.db.size());

        for (std::size_t i = 0; i < response_.db.size(); ++i)
        {
            const auto t = static_cast<double> (i)
                           / static_cast<double> (response_.db.size() - 1);
            const auto frequency = kConvolutionDisplayMinHz
                                   * std::pow (kConvolutionDisplayMaxHz
                                                   / kConvolutionDisplayMinHz,
                                               t);
            const auto db = std::clamp (static_cast<double> (
                                            response_.db[i]) + gainDb_,
                                        -42.0, 42.0);
            points.push_back ({ frequencyToX (frequency, plot), dbToY (db, plot) });
        }

        juce::Path curve;
        juce::Path under;
        under.startNewSubPath ((float) plot.getX(), (float) plot.getBottom());

        for (std::size_t i = 0; i < points.size(); ++i)
        {
            if (i == 0)
                curve.startNewSubPath (points[i]);
            else
                curve.lineTo (points[i]);

            under.lineTo (points[i]);
        }

        under.lineTo ((float) plot.getRight(), (float) plot.getBottom());
        under.closeSubPath();

        juce::Path over;
        bool overStarted = false;

        for (const auto& point : points)
        {
            if (point.y < zeroY)
            {
                if (! overStarted)
                {
                    over.startNewSubPath (point.x, zeroY);
                    overStarted = true;
                }

                over.lineTo (point);
            }
            else if (overStarted)
            {
                over.lineTo (point.x, zeroY);
                over.closeSubPath();
                overStarted = false;
            }
        }

        if (overStarted)
        {
            over.lineTo (points.back().x, zeroY);
            over.closeSubPath();
        }

        g.saveState();
        g.reduceClipRegion (plot);

        g.setColour (palette::accent.withAlpha (0.06f));
        g.fillPath (under);

        if (! over.isEmpty())
        {
            g.setColour (palette::danger.withAlpha (0.22f));
            g.fillPath (over);
        }

        g.setColour (palette::accent);
        g.strokePath (curve, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        g.reduceClipRegion (plot.withBottom (juce::roundToInt (zeroY)));
        g.setColour (palette::danger);
        g.strokePath (curve, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        g.restoreState();
    }

private:
    ConvolutionResponse response_;
    double gainDb_ = 0.0;
};

ConvolutionPanel::ConvolutionPanel()
{
    graph_ = std::make_unique<Graph>();
    addAndMakeVisible (*graph_);

    peakLabel_ = std::make_unique<juce::Label>();
    peakLabel_->setFont (uiFont (10.5f, juce::Font::bold));
    peakLabel_->setJustificationType (juce::Justification::centredRight);
    peakLabel_->setColour (juce::Label::textColourId, palette::muted);
    peakLabel_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*peakLabel_);

    fileLabel_ = std::make_unique<juce::Label>();
    fileLabel_->setFont (uiFont (12.0f, juce::Font::bold));
    fileLabel_->setColour (juce::Label::textColourId, palette::text);
    fileLabel_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*fileLabel_);

    hintLabel_ = std::make_unique<juce::Label>();
    hintLabel_->setFont (uiFont (10.5f));
    hintLabel_->setColour (juce::Label::textColourId, palette::muted.withAlpha (0.85f));
    hintLabel_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*hintLabel_);

    loadButton_ = std::make_unique<juce::TextButton> ("Load IR");
    loadButton_->setTooltip ("Load a WAV, AIFF or FLAC impulse response for this chain.");
    loadButton_->getProperties().set ("sinefoldAccent", true);
    loadButton_->onClick = [this] { if (onBrowse != nullptr) onBrowse(); };
    addAndMakeVisible (*loadButton_);

    clearButton_ = std::make_unique<juce::TextButton> ("Clear");
    clearButton_->setTooltip ("Remove the impulse response from this chain.");
    clearButton_->onClick = [this] { clear(); };
    addAndMakeVisible (*clearButton_);

    normaliseButton_ = std::make_unique<juce::TextButton> ("Normalise");
    normaliseButton_->setTooltip ("Scale the impulse response so its highest point is 0 dB.");
    normaliseButton_->getProperties().set ("sinefoldAccent", true);
    normaliseButton_->onClick = [this] { normalise(); };
    addAndMakeVisible (*normaliseButton_);

    setSettings (ConvolutionSettings {}, 48000.0);
}

ConvolutionPanel::~ConvolutionPanel() = default;

void ConvolutionPanel::setSettings (const ConvolutionSettings& settings,
                                    double sampleRate)
{
    settings_ = settings;
    settings_.gainDb = std::clamp (settings_.gainDb, kConvolutionMinGainDb,
                                   kConvolutionMaxGainDb);
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;

    refreshAnalysis();
    updateDisplay();
}

void ConvolutionPanel::setSampleRate (double sampleRate)
{
    if (sampleRate <= 0.0 || std::abs (sampleRate - sampleRate_) < 0.5)
        return;

    sampleRate_ = sampleRate;
    refreshAnalysis();
    updateDisplay();
}

bool ConvolutionPanel::loadFile (const juce::File& file, std::string& error)
{
    auto loaded = std::make_unique<ImpulseResponseFile>();

    if (! loadImpulseResponseFile (file, *loaded, error))
        return false;

    juce::AudioBuffer<float> analysedIr;

    if (! prepareImpulseResponse (*loaded, sampleRate_, 0.0, analysedIr, error))
        return false;

    auto response = analyseImpulseResponse (analysedIr, sampleRate_);

    if (! response.valid)
    {
        error = "the impulse response could not be analysed";
        return false;
    }

    source_ = std::move (loaded);
    loadedPath_ = file.getFullPathName().toStdString();
    responseIr_ = std::move (analysedIr);
    response_ = std::move (response);
    analysisSampleRate_ = sampleRate_;
    analysisError_.clear();
    settings_.path = loadedPath_;
    settings_.gainDb = 0.0;
    ++settings_.revision;

    updateDisplay();
    return true;
}

void ConvolutionPanel::paint (juce::Graphics& g)
{
    drawSectionCard (g, getLocalBounds(), "CONVOLUTION");

    auto titleArea = getLocalBounds().reduced (14, 0).removeFromTop (26);

    g.setFont (uiFont (10.0f));
    g.setColour (palette::muted.withAlpha (0.85f));
    g.drawFittedText ("Zero latency  |  applied after the EQ",
                      titleArea.withTrimmedLeft (116).withTrimmedRight (196),
                      juce::Justification::centredLeft, 1);

    if (peakOver_)
    {
        g.setColour (palette::danger.withAlpha (0.12f));
        g.fillRoundedRectangle (peakLabel_->getBounds().toFloat().expanded (6.0f, 2.0f),
                                4.0f);
    }
}

void ConvolutionPanel::resized()
{
    auto area = getLocalBounds().reduced (14);
    auto titleArea = area.removeFromTop (26);
    peakLabel_->setBounds (titleArea.removeFromRight (190));

    const auto graphWidth = juce::jlimit (260, 320, area.getWidth() * 36 / 100);
    graph_->setBounds (area.removeFromLeft (graphWidth));
    area.removeFromLeft (12);

    auto buttonRow = area.removeFromBottom (28);
    area.removeFromBottom (6);

    loadButton_->setBounds (buttonRow.removeFromLeft (96));
    buttonRow.removeFromLeft (8);
    clearButton_->setBounds (buttonRow.removeFromLeft (72));
    buttonRow.removeFromLeft (8);
    normaliseButton_->setBounds (buttonRow.removeFromLeft (98));

    fileLabel_->setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    hintLabel_->setBounds (area);
}

bool ConvolutionPanel::refreshAnalysis()
{
    if (settings_.path.empty())
    {
        source_.reset();
        loadedPath_.clear();
        analysisError_.clear();
        response_ = {};
        analysisSampleRate_ = 0.0;
        return false;
    }

    if (source_ == nullptr || loadedPath_ != settings_.path)
    {
        auto loaded = std::make_unique<ImpulseResponseFile>();
        std::string error;

        if (! loadImpulseResponseFile (juce::File (juce::String (settings_.path)),
                                       *loaded, error))
        {
            source_.reset();
            loadedPath_ = settings_.path;
            analysisError_ = std::move (error);
            response_ = {};
            analysisSampleRate_ = 0.0;
            return false;
        }

        source_ = std::move (loaded);
        loadedPath_ = settings_.path;
        analysisError_.clear();
        analysisSampleRate_ = 0.0;
    }

    if (analysisSampleRate_ <= 0.0 || std::abs (analysisSampleRate_ - sampleRate_) > 0.5)
    {
        std::string error;

        if (! prepareImpulseResponse (*source_, sampleRate_, 0.0, responseIr_, error))
        {
            analysisError_ = std::move (error);
            response_ = {};
            analysisSampleRate_ = 0.0;
            return false;
        }

        response_ = analyseImpulseResponse (responseIr_, sampleRate_);
        analysisSampleRate_ = sampleRate_;
        analysisError_.clear();
    }

    return response_.valid;
}

void ConvolutionPanel::updateDisplay()
{
    graph_->update (response_, settings_.gainDb);

    const auto hasPath = ! settings_.path.empty();
    const auto fileName = hasPath
                              ? juce::File (juce::String (settings_.path)).getFileName()
                              : juce::String();

    fileLabel_->setText (hasPath ? fileName : "No impulse response",
                         juce::dontSendNotification);

    juce::String fileTooltip = hasPath ? juce::String (settings_.path) : juce::String();

    if (hasPath && ! analysisError_.empty())
        fileTooltip += "\n" + juce::String (analysisError_);

    fileLabel_->setTooltip (fileTooltip);
    fileLabel_->setColour (juce::Label::textColourId,
                           response_.valid || ! hasPath ? palette::text : palette::danger);

    clearButton_->setEnabled (hasPath);
    normaliseButton_->setEnabled (response_.valid);

    if (! response_.valid)
    {
        peakOver_ = false;
        peakLabel_->setText (hasPath ? "Unreadable file" : "No impulse response",
                             juce::dontSendNotification);
        peakLabel_->setColour (juce::Label::textColourId,
                               hasPath ? palette::danger : palette::muted);
        hintLabel_->setText (hasPath ? "Could not read this impulse-response file."
                                     : "Load a WAV, AIFF or FLAC impulse response.",
                             juce::dontSendNotification);
    }
    else
    {
        const auto peak = response_.peakDb + settings_.gainDb;
        peakOver_ = peak > 0.05;

        peakLabel_->setText (peakOver_
                                 ? juce::String::formatted ("Over 0 dB  +%.1f dB", peak)
                                 : juce::String ("Peak ") + formatDb (peak),
                             juce::dontSendNotification);
        peakLabel_->setColour (juce::Label::textColourId,
                               peakOver_ ? palette::danger : palette::muted);

        const auto milliseconds = response_.sampleCount > 0
                                      ? 1000.0 * static_cast<double> (response_.sampleCount)
                                            / sampleRate_
                                      : 0.0;
        hintLabel_->setText (juce::String (response_.sampleCount) + " samples  |  "
                                 + juce::String (milliseconds, 1) + " ms  |  "
                                 + (response_.channelCount >= 2 ? "stereo" : "mono"),
                             juce::dontSendNotification);
    }

    repaint();
}

void ConvolutionPanel::normalise()
{
    if (! response_.valid)
        return;

    settings_.gainDb = convolutionNormaliseGainDb (response_);
    updateDisplay();
    notifyChanged();
}

void ConvolutionPanel::clear()
{
    settings_.path.clear();
    settings_.gainDb = 0.0;
    source_.reset();
    loadedPath_.clear();
    analysisError_.clear();
    response_ = {};
    analysisSampleRate_ = 0.0;
    updateDisplay();
    notifyChanged();
}

void ConvolutionPanel::notifyChanged()
{
    if (onSettingsChanged != nullptr)
        onSettingsChanged();
}

} // namespace sinefold
