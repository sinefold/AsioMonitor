#include "ui/EqPanel.h"

#include "ui/SineFoldLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace sinefold
{
namespace
{

constexpr double displayMinDb = -18.0;
constexpr double displayMaxDb = 18.0;

int comboIdForType (EqFilterType type) noexcept
{
    switch (type)
    {
        case EqFilterType::lowShelf: return 2;
        case EqFilterType::highShelf: return 3;
        case EqFilterType::peak:
        default: return 1;
    }
}

EqFilterType typeForComboId (int id) noexcept
{
    if (id == 2)
        return EqFilterType::lowShelf;

    if (id == 3)
        return EqFilterType::highShelf;

    return EqFilterType::peak;
}

juce::String formatDb (double value)
{
    if (std::abs (value) < 0.05)
        return "0.0 dB";

    return juce::String (value, 1) + " dB";
}

float frequencyToX (double frequency, juce::Rectangle<int> plot) noexcept
{
    const auto t = std::log (frequency / kEqDisplayMinHz)
                   / std::log (kEqDisplayMaxHz / kEqDisplayMinHz);
    return static_cast<float> (plot.getX()) + static_cast<float> (t) * plot.getWidth();
}

float dbToY (double db, juce::Rectangle<int> plot) noexcept
{
    const auto t = (db - displayMinDb) / (displayMaxDb - displayMinDb);
    return static_cast<float> (plot.getBottom())
           - static_cast<float> (t) * static_cast<float> (plot.getHeight());
}

} // namespace

// Compact numeric field: click to type an exact Oratory1990 value, or use the
// mouse wheel. Commits on Return and when focus moves away.
class EqPanel::ValueField final : public juce::TextEditor
{
public:
    ValueField (double minimum, double maximum, int decimals, double step)
        : minimum_ (minimum)
        , maximum_ (maximum)
        , decimals_ (decimals)
        , step_ (step)
    {
        setJustification (juce::Justification::centred);
        setFont (uiFont (11.5f));
        setIndents (4, 0);
        setInputRestrictions (12, "-0123456789.");
        setSelectAllWhenFocused (true);

        onReturnKey = [this] { commit(); };
        onEscapeKey = [this] { showValue(); };
        onFocusLost = [this] { commit(); };
    }

    void setValue (double value)
    {
        value_ = std::clamp (value, minimum_, maximum_);

        if (! hasKeyboardFocus (true))
            showValue();
    }

    double value() const noexcept { return value_; }

    std::function<void()> onValueChanged;

    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails& wheel) override
    {
        if (wheel.deltaY == 0.0f)
            return;

        const auto direction = wheel.deltaY > 0.0f ? 1.0 : -1.0;
        const auto next = std::clamp (value_ + direction * step_, minimum_, maximum_);

        if (std::abs (next - value_) < 1.0e-9)
            return;

        value_ = next;
        showValue();

        if (onValueChanged != nullptr)
            onValueChanged();
    }

private:
    void showValue()
    {
        setText (juce::String (value_, decimals_), false);
    }

    void commit()
    {
        const auto parsed = getText().trim().getDoubleValue();
        const auto factor = std::pow (10.0, decimals_);
        const auto rounded = std::round (std::clamp (parsed, minimum_, maximum_) * factor)
                             / factor;
        const auto next = std::clamp (rounded, minimum_, maximum_);
        const auto changed = std::abs (next - value_) > 1.0e-9;

        value_ = next;
        showValue();

        if (changed && onValueChanged != nullptr)
            onValueChanged();
    }

    double minimum_;
    double maximum_;
    int decimals_;
    double step_;
    double value_ = 0.0;
};

class EqPanel::Graph final : public juce::Component
{
public:
    Graph()
    {
        setInterceptsMouseClicks (false, false);
    }

    void update (const EqSettings& settings, double sampleRate)
    {
        settings_ = settings;
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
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
        plot.removeFromLeft (28);
        plot.removeFromTop (6);
        plot.removeFromBottom (14);
        plot.removeFromRight (6);

        if (plot.getWidth() < 10 || plot.getHeight() < 10)
            return;

        const auto zeroY = dbToY (0.0, plot);

        // Horizontal dB grid and labels.
        const std::array<double, 7> dbLines { -18.0, -12.0, -6.0, 0.0,
                                              6.0, 12.0, 18.0 };
        g.setFont (uiFont (8.5f));

        for (const auto db : dbLines)
        {
            const auto y = dbToY (db, plot);
            g.setColour (db == 0.0 ? palette::cardBorder.brighter (0.30f)
                                   : palette::cardBorder.withAlpha (0.65f));
            g.drawHorizontalLine (juce::roundToInt (y), (float) plot.getX(),
                                  (float) plot.getRight());

            if (db > -18.0 && db < 18.0)
            {
                g.setColour (palette::muted.withAlpha (0.8f));
                const auto label = db > 0.0 ? "+" + juce::String ((int) db)
                                            : juce::String ((int) db);
                g.drawText (label,
                            juce::Rectangle<int> (1, juce::roundToInt (y) - 6, 25, 12),
                            juce::Justification::centredRight, false);
            }
        }

        // Vertical frequency grid.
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

            if (frequency >= kEqDisplayMaxHz)
                labelArea.setRight (plot.getRight());

            g.drawText (text, labelArea, juce::Justification::centred, false);
        }

        // Build the response curve.
        const auto width = plot.getWidth();
        std::vector<juce::Point<float>> points;
        points.reserve (static_cast<std::size_t> (width) + 1);

        for (int x = 0; x <= width; ++x)
        {
            const auto t = static_cast<double> (x) / static_cast<double> (width);
            const auto frequency = kEqDisplayMinHz
                                   * std::pow (kEqDisplayMaxHz / kEqDisplayMinHz, t);
            const auto db = std::clamp (eqResponseDb (settings_, sampleRate_, frequency),
                                        -36.0, 36.0);
            points.push_back ({ static_cast<float> (plot.getX() + x), dbToY (db, plot) });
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

        // Anything above 0 dB is filled in the warning colour, so clipping
        // headroom is obvious at a glance.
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

        // Band positions as small ticks below the graph.
        g.setColour (palette::muted.withAlpha (0.28f));

        for (const auto& band : settings_.bands)
        {
            if (eqBandIsNeutral (band))
                continue;

            const auto x = juce::roundToInt (frequencyToX (band.frequency, plot));
            g.drawVerticalLine (x, (float) plot.getBottom() - 4.0f,
                                (float) plot.getBottom());
        }

        g.setColour (palette::accent);
        g.strokePath (curve, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        // Highlight the curve itself where it is above 0 dB.
        g.reduceClipRegion (plot.withBottom (juce::roundToInt (zeroY)));
        g.setColour (palette::danger);
        g.strokePath (curve, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        g.restoreState();
    }

private:
    EqSettings settings_;
    double sampleRate_ = 48000.0;
};

EqPanel::EqPanel()
{
    graph_ = std::make_unique<Graph>();
    addAndMakeVisible (*graph_);

    peakLabel_ = std::make_unique<juce::Label>();
    peakLabel_->setFont (uiFont (10.5f, juce::Font::bold));
    peakLabel_->setJustificationType (juce::Justification::centredRight);
    peakLabel_->setColour (juce::Label::textColourId, palette::muted);
    peakLabel_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*peakLabel_);

    preampLabel_ = std::make_unique<juce::Label>();
    preampLabel_->setText ("PREAMP", juce::dontSendNotification);
    preampLabel_->setFont (uiFont (9.0f, juce::Font::bold, 0.08f));
    preampLabel_->setColour (juce::Label::textColourId, palette::muted);
    preampLabel_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*preampLabel_);

    preamp_ = std::make_unique<ValueField> (kEqMinPreampDb, kEqMaxPreampDb, 1, 0.1);
    preamp_->setTooltip ("EQ preamp gain in dB. Lower it to keep boosts under 0 dB.");
    preamp_->onValueChanged = [this] { commitPreamp(); };
    addAndMakeVisible (*preamp_);

    preampUnit_ = std::make_unique<juce::Label>();
    preampUnit_->setText ("dB", juce::dontSendNotification);
    preampUnit_->setFont (uiFont (10.0f));
    preampUnit_->setColour (juce::Label::textColourId, palette::muted);
    preampUnit_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*preampUnit_);

    hintLabel_ = std::make_unique<juce::Label>();
    hintLabel_->setText ("Normalise aims the highest point at 0 dB.",
                         juce::dontSendNotification);
    hintLabel_->setFont (uiFont (10.0f));
    hintLabel_->setColour (juce::Label::textColourId, palette::muted.withAlpha (0.8f));
    hintLabel_->setInterceptsMouseClicks (false, false);
    addAndMakeVisible (*hintLabel_);

    normaliseButton_ = std::make_unique<juce::TextButton> ("Normalise");
    normaliseButton_->setTooltip ("Set the preamp so the highest point of the graph is 0 dB.");
    normaliseButton_->getProperties().set ("sinefoldAccent", true);
    normaliseButton_->onClick = [this] { normalise(); };
    addAndMakeVisible (*normaliseButton_);

    headphonesButton_ = std::make_unique<juce::TextButton> ("Headphones");
    headphonesButton_->setTooltip ("Pick a headphone from the built-in Oratory1990 profiles "
                                   "and load its EQ into this chain.");
    headphonesButton_->onClick = [this] { if (onChooseProfile != nullptr) onChooseProfile(); };
    addAndMakeVisible (*headphonesButton_);

    importProfileButton_ = std::make_unique<juce::TextButton> ("Import");
    importProfileButton_->setTooltip ("Load an EQ profile (JSON) into this chain, replacing the current EQ.");
    importProfileButton_->onClick = [this] { if (onImportProfile != nullptr) onImportProfile(); };
    addAndMakeVisible (*importProfileButton_);

    exportProfileButton_ = std::make_unique<juce::TextButton> ("Export");
    exportProfileButton_->setTooltip ("Save this chain's EQ as a reusable profile (JSON).");
    exportProfileButton_->onClick = [this] { if (onExportProfile != nullptr) onExportProfile(); };
    addAndMakeVisible (*exportProfileButton_);

    for (int band = 0; band < kEqBandCount; ++band)
    {
        auto type = std::make_unique<juce::ComboBox>();
        type->addItem ("PEAK", 1);
        type->addItem ("LOW SHELF", 2);
        type->addItem ("HIGH SHELF", 3);
        type->setTooltip ("Filter type. Oratory1990 profiles use PEAK, LOW_SHELF and HIGH_SHELF.");
        type->onChange = [this, band] { commitBand (band); };
        addAndMakeVisible (*type);
        type_[static_cast<std::size_t> (band)] = std::move (type);

        auto frequency = std::make_unique<ValueField> (kEqMinFrequency, kEqDisplayMaxHz,
                                                       0, 1.0);
        frequency->setTooltip ("Band frequency in Hz.");
        frequency->onValueChanged = [this, band] { commitBand (band); };
        addAndMakeVisible (*frequency);
        frequency_[static_cast<std::size_t> (band)] = std::move (frequency);

        auto gain = std::make_unique<ValueField> (kEqMinGainDb, kEqMaxGainDb, 1, 0.1);
        gain->setTooltip ("Band gain in dB.");
        gain->onValueChanged = [this, band] { commitBand (band); };
        addAndMakeVisible (*gain);
        gain_[static_cast<std::size_t> (band)] = std::move (gain);

        auto q = std::make_unique<ValueField> (kEqMinQ, kEqMaxQ, 2, 0.01);
        q->setTooltip ("Q-factor (sharpness) of the band.");
        q->onValueChanged = [this, band] { commitBand (band); };
        addAndMakeVisible (*q);
        q_[static_cast<std::size_t> (band)] = std::move (q);
    }

    setSettings (EqSettings {}, 48000.0);
}

EqPanel::~EqPanel() = default;

void EqPanel::setSettings (const EqSettings& settings, double sampleRate)
{
    settings_ = settings;
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;

    updating_ = true;

    for (int band = 0; band < kEqBandCount; ++band)
    {
        const auto index = static_cast<std::size_t> (band);
        const auto& value = settings_.bands[index];

        type_[index]->setSelectedId (comboIdForType (value.type),
                                     juce::dontSendNotification);
        frequency_[index]->setValue (value.frequency);
        gain_[index]->setValue (value.gainDb);
        q_[index]->setValue (value.q);
    }

    preamp_->setValue (settings_.preampDb);
    updating_ = false;

    updateDisplay();
}

void EqPanel::setSampleRate (double sampleRate)
{
    if (sampleRate <= 0.0 || std::abs (sampleRate - sampleRate_) < 0.5)
        return;

    sampleRate_ = sampleRate;
    updateDisplay();
}

void EqPanel::paint (juce::Graphics& g)
{
    drawSectionCard (g, getLocalBounds(), "EQ");

    auto titleArea = getLocalBounds().reduced (14, 0).removeFromTop (26);

    g.setFont (uiFont (10.0f));
    g.setColour (palette::muted.withAlpha (0.85f));
    g.drawFittedText ("Zero latency  |  applied after the plug-ins, before convolution",
                      titleArea.withTrimmedLeft (54).withTrimmedRight (440),
                      juce::Justification::centredLeft, 1);

    if (peakOver_)
    {
        g.setColour (palette::danger.withAlpha (0.12f));
        g.fillRoundedRectangle (peakLabel_->getBounds().toFloat().expanded (6.0f, 2.0f),
                                4.0f);
    }

    g.setFont (uiFont (9.0f, juce::Font::bold));
    g.setColour (palette::muted.withAlpha (0.85f));

    for (int band = 0; band < kEqBandCount; ++band)
        g.drawText (juce::String (band + 1), bandAreas_[static_cast<std::size_t> (band)],
                    juce::Justification::centred, false);

    g.setFont (uiFont (8.5f, juce::Font::bold, 0.08f));
    g.setColour (palette::muted.withAlpha (0.75f));

    const auto drawHeader = [&] (const juce::Rectangle<int>& area, const char* text)
    {
        g.drawText (text,
                    juce::Rectangle<int> (area.getX(), headerY_ - 6, area.getWidth(), 12),
                    juce::Justification::centredLeft, false);
    };

    for (const auto column : { 0, 5 })
    {
        const auto index = static_cast<std::size_t> (column);
        drawHeader (typeAreas_[index], "TYPE");
        drawHeader (frequencyAreas_[index], "FREQ");
        drawHeader (gainAreas_[index], "GAIN");
        drawHeader (qAreas_[index], "Q");
    }
}

void EqPanel::resized()
{
    auto area = getLocalBounds().reduced (14);
    auto titleArea = area.removeFromTop (26);
    peakLabel_->setBounds (titleArea.removeFromRight (190));
    exportProfileButton_->setBounds (titleArea.removeFromRight (66)
                                         .withSizeKeepingCentre (66, 22));
    titleArea.removeFromRight (6);
    importProfileButton_->setBounds (titleArea.removeFromRight (66)
                                         .withSizeKeepingCentre (66, 22));
    titleArea.removeFromRight (6);
    headphonesButton_->setBounds (titleArea.removeFromRight (96)
                                          .withSizeKeepingCentre (96, 22));

    const auto graphWidth = juce::jlimit (280, 320, area.getWidth() * 36 / 100);
    graph_->setBounds (area.removeFromLeft (graphWidth));
    area.removeFromLeft (12);

    auto preampRow = area.removeFromBottom (28);
    area.removeFromBottom (6);
    headerY_ = area.removeFromTop (14).getCentreY();

    constexpr int columnGap = 12;
    const auto columnWidth = (area.getWidth() - columnGap) / 2;
    auto left = area.removeFromLeft (columnWidth);
    area.removeFromLeft (columnGap);
    auto right = area;

    const auto typeWidth = juce::jmax (56, columnWidth - 160);
    const auto rowHeight = juce::jmax (22, left.getHeight() / 5);

    for (int band = 0; band < 5; ++band)
    {
        layoutBand (band, left.removeFromTop (rowHeight), typeWidth);
        layoutBand (band + 5, right.removeFromTop (rowHeight), typeWidth);
    }

    preampLabel_->setBounds (preampRow.removeFromLeft (52));
    preamp_->setBounds (preampRow.removeFromLeft (62));
    preampUnit_->setBounds (preampRow.removeFromLeft (20));
    preampRow.removeFromLeft (10);
    normaliseButton_->setBounds (preampRow.removeFromLeft (98));
    preampRow.removeFromLeft (12);
    hintLabel_->setBounds (preampRow);
}

void EqPanel::layoutBand (int band, juce::Rectangle<int> row, int typeWidth)
{
    const auto index = static_cast<std::size_t> (band);
    auto area = row.withSizeKeepingCentre (row.getWidth(), 22);

    bandAreas_[index] = area.removeFromLeft (16);
    area.removeFromLeft (4);
    typeAreas_[index] = area.removeFromLeft (typeWidth);
    type_[index]->setBounds (typeAreas_[index]);
    area.removeFromLeft (4);
    frequencyAreas_[index] = area.removeFromLeft (46);
    frequency_[index]->setBounds (frequencyAreas_[index]);
    area.removeFromLeft (4);
    gainAreas_[index] = area.removeFromLeft (42);
    gain_[index]->setBounds (gainAreas_[index]);
    area.removeFromLeft (4);
    qAreas_[index] = area.removeFromLeft (40);
    q_[index]->setBounds (qAreas_[index]);
}

void EqPanel::commitBand (int band)
{
    if (updating_ || band < 0 || band >= kEqBandCount)
        return;

    const auto index = static_cast<std::size_t> (band);
    auto& value = settings_.bands[index];

    value.type = typeForComboId (type_[index]->getSelectedId());
    value.frequency = frequency_[index]->value();
    value.gainDb = gain_[index]->value();
    value.q = q_[index]->value();

    notifyChanged();
}

void EqPanel::commitPreamp()
{
    if (updating_)
        return;

    settings_.preampDb = preamp_->value();
    notifyChanged();
}

void EqPanel::normalise()
{
    const auto target = eqNormalisePreampDb (settings_, sampleRate_);

    // Floor to 0.1 dB so rounding can never leave the peak above 0 dB.
    settings_.preampDb = std::clamp (std::floor (target * 10.0) / 10.0,
                                     kEqMinPreampDb, kEqMaxPreampDb);
    preamp_->setValue (settings_.preampDb);

    updateDisplay();

    if (onSettingsChanged != nullptr)
        onSettingsChanged();
}

void EqPanel::updateDisplay()
{
    graph_->update (settings_, sampleRate_);
    updatePeakReadout();
    repaint();
}

void EqPanel::updatePeakReadout()
{
    const auto peak = eqPeakDb (settings_, sampleRate_);
    peakOver_ = peak > 0.05;

    peakLabel_->setText (peakOver_
                             ? juce::String::formatted ("Over 0 dB  +%.1f dB", peak)
                             : juce::String ("Peak ") + formatDb (peak),
                         juce::dontSendNotification);
    peakLabel_->setColour (juce::Label::textColourId,
                           peakOver_ ? palette::danger : palette::muted);
    repaint (peakLabel_->getBounds().expanded (8, 4));
}

void EqPanel::notifyChanged()
{
    updateDisplay();

    if (onSettingsChanged != nullptr)
        onSettingsChanged();
}

} // namespace sinefold
