#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>

namespace sinefold
{

class ShimDriver;

// The taskbar icon. It owns no audio state; the menu only asks the driver to
// switch profiles or to show the control panel.
class TrayIcon final : public juce::SystemTrayIconComponent
{
public:
    TrayIcon (ShimDriver& driver, std::function<void()> openPanel);
    ~TrayIcon() override = default;

    void refresh();

    void mouseDown (const juce::MouseEvent& event) override;

private:
    void showMenu();

    ShimDriver& driver_;
    std::function<void()> openPanel_;
};

} // namespace sinefold
