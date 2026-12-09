#include "ui/TrayIcon.h"

#include "asio/ShimDriver.h"
#include "platform/DebugLog.h"

#include <cmath>
#include <utility>

namespace sinefold
{
namespace
{

juce::Image makeIconImage()
{
    juce::Image image (juce::Image::ARGB, 16, 16, true);
    juce::Graphics graphics (image);

    juce::Path wave;

    for (int x = 1; x < 15; ++x)
    {
        const auto phase = static_cast<float> (x - 1) / 14.0f
                           * juce::MathConstants<float>::twoPi;
        const auto y = 8.0f - 4.5f * std::sin (phase);

        if (x == 1)
            wave.startNewSubPath (static_cast<float> (x), y);
        else
            wave.lineTo (static_cast<float> (x), y);
    }

    graphics.setColour (juce::Colour (0xff4fc3f7));
    graphics.strokePath (wave, juce::PathStrokeType (1.6f));
    return image;
}

} // namespace

TrayIcon::TrayIcon (ShimDriver& driver, std::function<void()> openPanel)
    : driver_ (driver)
    , openPanel_ (std::move (openPanel))
{
    const auto image = makeIconImage();
    setIconImage (image, image);
    refresh();
    debugLog ("TrayIcon created native=%p", getNativeHandle());
}

void TrayIcon::refresh()
{
    const auto profile = driver_.settings().activeProfile == "headphones"
                             ? "Headphones"
                             : "Monitors";
    setIconTooltip (juce::String ("SineFold Monitor - ") + profile);
}

void TrayIcon::mouseDown (const juce::MouseEvent&)
{
    showMenu();
}

void TrayIcon::showMenu()
{
    const auto headphones = driver_.settings().activeProfile == "headphones";

    juce::PopupMenu menu;
    menu.addItem (1, "Monitors", true, ! headphones);
    menu.addItem (2, "Headphones", true, headphones);
    menu.addSeparator();
    menu.addItem (3, "Open control panel");

    menu.showMenuAsync (juce::PopupMenu::Options(),
                        [this] (int result)
                        {
                            if (result == 1 || result == 2)
                            {
                                driver_.setActiveProfile (result - 1);
                                refresh();
                            }
                            else if (result == 3 && openPanel_)
                            {
                                openPanel_();
                            }
                        });
}

} // namespace sinefold
