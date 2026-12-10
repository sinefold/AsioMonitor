#include "ui/TrayIcon.h"

#include "asio/ShimDriver.h"
#include "config/ChainModel.h"
#include "platform/DebugLog.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sinefold
{
namespace
{

constexpr int openPanelMenuId = 10000;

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
    const auto& settings = driver_.settings();
    const auto active = settings.chains.empty()
                            ? 0
                            : std::clamp (settings.activeChain, 0,
                                          static_cast<int> (settings.chains.size()) - 1);

    setIconTooltip (juce::String ("SineFold Monitor - ")
                    + juce::String (chainName (settings, active)));
}

void TrayIcon::mouseDown (const juce::MouseEvent&)
{
    showMenu();
}

void TrayIcon::showMenu()
{
    const auto& settings = driver_.settings();
    const auto active = settings.chains.empty()
                            ? -1
                            : std::clamp (settings.activeChain, 0,
                                          static_cast<int> (settings.chains.size()) - 1);

    juce::PopupMenu menu;

    for (int i = 0; i < static_cast<int> (settings.chains.size()); ++i)
        menu.addItem (i + 1, juce::String (chainName (settings, i)), true, i == active);

    menu.addSeparator();
    menu.addItem (openPanelMenuId, "Open control panel");

    menu.showMenuAsync (juce::PopupMenu::Options(),
                        [this] (int result)
                        {
                            if (result == openPanelMenuId)
                            {
                                if (openPanel_)
                                    openPanel_();

                                return;
                            }

                            if (result > 0)
                            {
                                driver_.setActiveChain (result - 1);
                                refresh();
                            }
                        });
}

} // namespace sinefold
