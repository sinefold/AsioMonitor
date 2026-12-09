#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace sinefold
{

class ShimDriver;

class ControlPanel final : public juce::DocumentWindow
{
public:
    explicit ControlPanel (ShimDriver& driver);
    ~ControlPanel() override;

    void show();

    void closeButtonPressed() override;

private:
    class Content;
    std::unique_ptr<Content> content_;
};

} // namespace sinefold
