#include "ui/SineFoldLookAndFeel.h"

namespace sinefold
{
namespace
{

const juce::Identifier accentProperty { "sinefoldAccent" };

bool isAccentButton (const juce::Button& button)
{
    return static_cast<bool> (button.getProperties()[accentProperty]);
}

juce::Colour enabledColour (bool enabled, juce::Colour colour)
{
    return enabled ? colour : colour.withMultipliedAlpha (0.45f);
}

} // namespace

juce::Font uiFont (float height, int style, float kerning)
{
    return juce::Font (juce::FontOptions (height, style).withKerningFactor (kerning));
}

void drawSectionCard (juce::Graphics& g, juce::Rectangle<int> bounds,
                      const juce::String& title)
{
    if (bounds.isEmpty())
        return;

    auto rounded = bounds.toFloat().reduced (0.5f);
    g.setColour (palette::card);
    g.fillRoundedRectangle (rounded, 10.0f);
    g.setColour (palette::cardBorder);
    g.drawRoundedRectangle (rounded, 10.0f, 1.0f);

    auto titleArea = bounds.reduced (14, 0).removeFromTop (26);

    g.setColour (palette::accent);
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) titleArea.getX(),
                                                    (float) titleArea.getY() + 7.5f,
                                                    3.0f, 11.0f), 1.5f);

    g.setColour (palette::muted);
    g.setFont (uiFont (10.5f, juce::Font::bold, 0.12f));
    g.drawText (title, titleArea.withTrimmedLeft (10), juce::Justification::centredLeft, false);
}

SineFoldLookAndFeel::SineFoldLookAndFeel()
{
    using namespace juce;

    setColour (ResizableWindow::backgroundColourId, palette::background);
    setColour (DocumentWindow::textColourId, palette::text);

    setColour (Label::textColourId, palette::text);
    setColour (Label::backgroundColourId, Colours::transparentBlack);
    setColour (Label::outlineColourId, Colours::transparentBlack);

    setColour (TextButton::buttonColourId, palette::control);
    setColour (TextButton::buttonOnColourId, palette::accent);
    setColour (TextButton::textColourOffId, palette::text);
    setColour (TextButton::textColourOnId, palette::background);

    setColour (ToggleButton::textColourId, palette::text);
    setColour (ToggleButton::tickColourId, palette::accent);
    setColour (ToggleButton::tickDisabledColourId, palette::muted);

    setColour (ComboBox::backgroundColourId, palette::control);
    setColour (ComboBox::textColourId, palette::text);
    setColour (ComboBox::outlineColourId, palette::cardBorder);
    setColour (ComboBox::buttonColourId, Colours::transparentBlack);
    setColour (ComboBox::arrowColourId, palette::muted);
    setColour (ComboBox::focusedOutlineColourId, palette::accent);

    setColour (TextEditor::backgroundColourId, palette::control);
    setColour (TextEditor::textColourId, palette::text);
    setColour (TextEditor::outlineColourId, palette::cardBorder);
    setColour (TextEditor::focusedOutlineColourId, palette::accent);
    setColour (TextEditor::highlightColourId, palette::accent.withAlpha (0.28f));
    setColour (TextEditor::shadowColourId, Colours::transparentBlack);
    setColour (CaretComponent::caretColourId, palette::accent);

    setColour (Slider::backgroundColourId, palette::controlPressed);
    setColour (Slider::trackColourId, palette::accent);
    setColour (Slider::thumbColourId, palette::accent);
    setColour (Slider::rotarySliderFillColourId, palette::accent);
    setColour (Slider::rotarySliderOutlineColourId, palette::cardBorder);
    setColour (Slider::textBoxTextColourId, palette::text);
    setColour (Slider::textBoxBackgroundColourId, palette::control);
    setColour (Slider::textBoxHighlightColourId, palette::accent.withAlpha (0.28f));
    setColour (Slider::textBoxOutlineColourId, palette::cardBorder);

    setColour (ListBox::backgroundColourId, palette::background);
    setColour (ListBox::outlineColourId, palette::cardBorder);
    setColour (ListBox::textColourId, palette::text);

    setColour (ScrollBar::backgroundColourId, Colours::transparentBlack);
    setColour (ScrollBar::thumbColourId, palette::muted.withAlpha (0.5f));

    setColour (PopupMenu::backgroundColourId, palette::card);
    setColour (PopupMenu::textColourId, palette::text);
    setColour (PopupMenu::headerTextColourId, palette::muted);
    setColour (PopupMenu::highlightedBackgroundColourId, palette::accent.withAlpha (0.18f));
    setColour (PopupMenu::highlightedTextColourId, palette::text);

    setColour (TooltipWindow::backgroundColourId, palette::card);
    setColour (TooltipWindow::textColourId, palette::text);
    setColour (TooltipWindow::outlineColourId, palette::cardBorder);

    setColour (ProgressBar::backgroundColourId, palette::controlPressed);
    setColour (ProgressBar::foregroundColourId, palette::accent);

    setColour (AlertWindow::backgroundColourId, palette::card);
    setColour (AlertWindow::textColourId, palette::text);
    setColour (AlertWindow::outlineColourId, palette::cardBorder);
}

juce::Font SineFoldLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return uiFont (13.0f, juce::Font::bold);
}

juce::Font SineFoldLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return uiFont (13.0f);
}

juce::Font SineFoldLookAndFeel::getLabelFont (juce::Label&)
{
    return uiFont (13.0f);
}

juce::Font SineFoldLookAndFeel::getPopupMenuFont()
{
    return uiFont (13.0f);
}

void SineFoldLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                const juce::Colour&, bool isHighlighted,
                                                bool isDown)
{
    const auto accent = isAccentButton (button);
    auto fill = accent ? palette::accent : palette::control;

    if (! button.isEnabled())
        fill = fill.withMultipliedAlpha (0.45f);
    else if (isDown)
        fill = accent ? palette::accent.darker (0.16f) : palette::controlPressed;
    else if (isHighlighted)
        fill = accent ? palette::accent.brighter (0.10f) : palette::controlHover;

    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, 5.0f);

    g.setColour (accent ? fill.brighter (0.06f)
                        : (isHighlighted ? palette::accent.withAlpha (0.45f)
                                         : palette::cardBorder));
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);

    if (button.hasKeyboardFocus (true) && button.isEnabled())
    {
        g.setColour (accent ? palette::text.withAlpha (0.85f) : palette::accent);
        g.drawRoundedRectangle (bounds.reduced (1.5f), 4.0f, 1.0f);
    }
}

void SineFoldLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
                                          bool, bool isDown)
{
    const auto accent = isAccentButton (button);
    auto colour = accent ? palette::background : palette::text;

    if (! button.isEnabled())
        colour = accent ? palette::background.withAlpha (0.55f) : palette::muted.withAlpha (0.6f);

    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.setColour (colour);
    if (isDown)
        g.addTransform (juce::AffineTransform::translation (0.0f, 1.0f));

    g.drawFittedText (button.getButtonText(),
                      button.getLocalBounds().reduced (8, 0),
                      juce::Justification::centred, 1);
}

void SineFoldLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height,
                                        bool, int buttonX, int buttonY, int buttonW,
                                        int buttonH, juce::ComboBox& box)
{
    const auto focus = box.hasKeyboardFocus (true) || box.isPopupActive();
    const auto hover = box.isMouseOverOrDragging (true);
    auto bounds = juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);

    g.setColour (hover ? palette::controlHover : palette::control);
    g.fillRoundedRectangle (bounds, 5.0f);

    g.setColour (focus ? palette::accent
                       : (hover ? palette::cardBorder.brighter (0.25f) : palette::cardBorder));
    g.drawRoundedRectangle (bounds, 5.0f, focus ? 1.5f : 1.0f);

    juce::Rectangle<int> arrowArea (buttonX, buttonY, buttonW, buttonH);

    if (arrowArea.isEmpty())
        arrowArea = juce::Rectangle<int> (width - 26, 0, 26, height);

    const auto centre = arrowArea.toFloat().getCentre();
    juce::Path chevron;
    chevron.startNewSubPath (centre.x - 4.0f, centre.y - 2.0f);
    chevron.lineTo (centre.x, centre.y + 2.5f);
    chevron.lineTo (centre.x + 4.0f, centre.y - 2.0f);

    g.setColour (focus || hover ? palette::accent : palette::muted);
    g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
}

void SineFoldLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                            bool isHighlighted, bool)
{
    const auto on = button.getToggleState();
    const auto enabled = button.isEnabled();
    constexpr float trackWidth = 34.0f;
    constexpr float trackHeight = 18.0f;

    auto track = juce::Rectangle<float> (0.0f,
                                         ((float) button.getHeight() - trackHeight) * 0.5f,
                                         trackWidth, trackHeight);

    auto trackColour = on ? palette::accent : palette::control;

    if (! enabled)
        trackColour = trackColour.withMultipliedAlpha (0.45f);
    else if (isHighlighted && ! on)
        trackColour = palette::controlHover;

    g.setColour (trackColour);
    g.fillRoundedRectangle (track, trackHeight * 0.5f);

    if (! on)
    {
        g.setColour (palette::cardBorder);
        g.drawRoundedRectangle (track.reduced (0.5f), trackHeight * 0.5f, 1.0f);
    }

    const auto knobSize = trackHeight - 4.0f;
    const auto knobX = on ? track.getRight() - knobSize - 2.0f : track.getX() + 2.0f;

    g.setColour (on ? palette::background : palette::muted);
    g.fillEllipse (knobX, track.getY() + 2.0f, knobSize, knobSize);

    auto textColour = on ? palette::text : palette::muted;

    if (! enabled)
        textColour = textColour.withMultipliedAlpha (0.55f);

    g.setColour (textColour);
    g.setFont (uiFont (12.5f, on ? juce::Font::bold : juce::Font::plain));
    g.drawFittedText (button.getButtonText(),
                      button.getLocalBounds().withTrimmedLeft ((int) trackWidth + 10),
                      juce::Justification::centredLeft, 1);

    if (button.hasKeyboardFocus (true) && enabled)
    {
        g.setColour (palette::accent.withAlpha (0.65f));
        g.drawRoundedRectangle (button.getLocalBounds().toFloat().reduced (1.0f), 4.0f, 1.0f);
    }
}

void SineFoldLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width,
                                            int height, float sliderPos, float minSliderPos,
                                            float maxSliderPos, juce::Slider::SliderStyle style,
                                            juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal && style != juce::Slider::LinearVertical)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos,
                                          minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const auto colour = enabledColour (slider.isEnabled(), palette::accent);
    const auto trackColour = palette::controlPressed;
    const auto clamp = [minSliderPos, maxSliderPos] (float value)
    {
        return juce::jlimit (juce::jmin (minSliderPos, maxSliderPos),
                             juce::jmax (minSliderPos, maxSliderPos), value);
    };

    if (style == juce::Slider::LinearHorizontal)
    {
        const auto centreY = (float) y + (float) height * 0.5f;
        juce::Rectangle<float> track ((float) x, centreY - 2.0f, (float) width, 4.0f);

        g.setColour (trackColour);
        g.fillRoundedRectangle (track, 2.0f);

        const auto thumbX = clamp (sliderPos);
        g.setColour (colour);
        g.fillRoundedRectangle (track.withRight (thumbX), 2.0f);

        const auto radius = 6.5f;
        g.setColour (palette::background);
        g.fillEllipse (thumbX - radius - 2.0f, centreY - radius - 2.0f,
                       (radius + 2.0f) * 2.0f, (radius + 2.0f) * 2.0f);
        g.setColour (colour);
        g.fillEllipse (thumbX - radius, centreY - radius, radius * 2.0f, radius * 2.0f);
    }
    else
    {
        const auto centreX = (float) x + (float) width * 0.5f;
        juce::Rectangle<float> track (centreX - 2.0f, (float) y, 4.0f, (float) height);

        g.setColour (trackColour);
        g.fillRoundedRectangle (track, 2.0f);

        const auto thumbY = clamp (sliderPos);
        g.setColour (colour);
        g.fillRoundedRectangle (track.withTop (thumbY), 2.0f);

        const auto radius = 6.5f;
        g.setColour (palette::background);
        g.fillEllipse (centreX - radius - 2.0f, thumbY - radius - 2.0f,
                       (radius + 2.0f) * 2.0f, (radius + 2.0f) * 2.0f);
        g.setColour (colour);
        g.fillEllipse (centreX - radius, thumbY - radius, radius * 2.0f, radius * 2.0f);
    }
}

void SineFoldLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y,
                                         int width, int height, bool isScrollbarVertical,
                                         int thumbStartPosition, int thumbSize,
                                         bool isMouseOver, bool isMouseDown)
{
    if (thumbSize <= 0)
        return;

    const auto alpha = isMouseDown ? 0.85f : (isMouseOver ? 0.65f : 0.4f);
    juce::Rectangle<float> thumb;

    if (isScrollbarVertical)
        thumb = juce::Rectangle<float> ((float) x + (float) width * 0.5f - 2.5f,
                                        (float) thumbStartPosition, 5.0f, (float) thumbSize);
    else
        thumb = juce::Rectangle<float> ((float) thumbStartPosition,
                                        (float) y + (float) height * 0.5f - 2.5f,
                                        (float) thumbSize, 5.0f);

    g.setColour (palette::muted.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (thumb, 2.5f);
}

void SineFoldLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height,
                                                    juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f, 5.0f);
}

void SineFoldLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height,
                                                 juce::TextEditor& editor)
{
    const auto focused = editor.hasKeyboardFocus (true);
    auto bounds = juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);

    g.setColour (focused ? palette::accent : palette::cardBorder);
    g.drawRoundedRectangle (bounds, 5.0f, focused ? 1.5f : 1.0f);
}

void SineFoldLookAndFeel::drawProgressBar (juce::Graphics& g, juce::ProgressBar&, int width,
                                           int height, double progress,
                                           const juce::String&)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);

    g.setColour (palette::controlPressed);
    g.fillRoundedRectangle (bounds, (float) height * 0.5f);

    if (progress > 0.0)
    {
        g.setColour (palette::accent);
        g.fillRoundedRectangle (bounds.withWidth ((float) width * (float) progress),
                                (float) height * 0.5f);
    }
}

void SineFoldLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (juce::Colours::transparentBlack);

    auto bounds = juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);
    g.setColour (palette::card);
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (palette::cardBorder);
    g.drawRoundedRectangle (bounds, 7.0f, 1.0f);
}

void SineFoldLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text,
                                       int width, int height)
{
    auto bounds = juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);
    g.setColour (palette::card);
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (palette::cardBorder);
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);

    g.setColour (palette::text);
    g.setFont (uiFont (12.0f));
    g.drawFittedText (text, juce::Rectangle<int> (width, height).reduced (8, 3),
                      juce::Justification::centredLeft, 2);
}

SineFoldLookAndFeel& sineFoldLookAndFeel()
{
    static SineFoldLookAndFeel instance;
    return instance;
}

juce::AlertWindow* SineFoldLookAndFeel::createAlertWindow (
    const juce::String& title, const juce::String& message, const juce::String& button1,
    const juce::String& button2, const juce::String& button3,
    juce::MessageBoxIconType iconType, int numButtons, juce::Component* associatedComponent)
{
    auto* alert = LookAndFeel_V4::createAlertWindow (title, message, button1, button2, button3,
                                                     iconType, numButtons, associatedComponent);

    if (alert != nullptr)
        alert->setLookAndFeel (this);

    return alert;
}

} // namespace sinefold
