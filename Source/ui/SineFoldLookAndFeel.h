#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sinefold
{

namespace palette
{

inline const juce::Colour background { 0xff14161a };
inline const juce::Colour card { 0xff1c1f26 };
inline const juce::Colour cardBorder { 0xff2a2f3a };
inline const juce::Colour control { 0xff232732 };
inline const juce::Colour controlHover { 0xff2b3140 };
inline const juce::Colour controlPressed { 0xff333a4b };
inline const juce::Colour accent { 0xff4fc3f7 };
inline const juce::Colour text { 0xffe7eaf0 };
inline const juce::Colour muted { 0xff8d94a5 };
inline const juce::Colour danger { 0xfff07a6a };
inline const juce::Colour warning { 0xfff0b45a };
inline const juce::Colour success { 0xff62d18b };

} // namespace palette

// Shared UI font helper so every window uses the same sizing and tracking.
juce::Font uiFont (float height, int style = juce::Font::plain, float kerning = 0.0f);

// Rounded card with an accent-tinted section title, used by the control panel
// and the native EQ card.
void drawSectionCard (juce::Graphics&, juce::Rectangle<int> bounds,
                      const juce::String& title);

// Flat dark theme used by the control panel and the plug-in browser. It avoids
// gradients, bevelled edges and drop shadows so the panel reads as one surface.
class SineFoldLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SineFoldLookAndFeel();
    ~SineFoldLookAndFeel() override = default;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getPopupMenuFont() override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool isHighlighted, bool isDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&,
                         bool isHighlighted, bool isDown) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool isHighlighted, bool isDown) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height,
                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height,
                                   juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height,
                                juce::TextEditor&) override;
    void drawProgressBar (juce::Graphics&, juce::ProgressBar&, int width, int height,
                          double progress, const juce::String& textToShow) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;

    juce::AlertWindow* createAlertWindow (const juce::String& title, const juce::String& message,
                                          const juce::String& button1, const juce::String& button2,
                                          const juce::String& button3,
                                          juce::MessageBoxIconType iconType, int numButtons,
                                          juce::Component* associatedComponent) override;
};

// One long-lived instance shared by the windows.
SineFoldLookAndFeel& sineFoldLookAndFeel();

} // namespace sinefold
