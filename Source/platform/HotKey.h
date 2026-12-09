#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>

namespace sinefold
{

// A shortcut expressed with JUCE key codes and modifier flags so it can be
// persisted and shown without depending on the Windows virtual-key numbers.
struct HotKeySpec
{
    int keyCode = 0;
    int modifiers = 0;

    bool isEmpty() const noexcept { return keyCode == 0; }
    bool isUsable() const noexcept;
    std::string description() const;

    static HotKeySpec fromKeyPress (const juce::KeyPress& key);

    bool operator== (const HotKeySpec& other) const noexcept
    {
        return keyCode == other.keyCode && modifiers == other.modifiers;
    }
};

unsigned int windowsVirtualKeyFor (int juceKeyCode);
unsigned int windowsModifiersFor (int juceModifiers);

// Registers one process-wide hotkey and invokes the callback from the message
// thread that pumps the host's window messages.
class GlobalHotKey final
{
public:
    GlobalHotKey();
    ~GlobalHotKey();

    GlobalHotKey (const GlobalHotKey&) = delete;
    GlobalHotKey& operator= (const GlobalHotKey&) = delete;

    void setCallback (std::function<void()> callback);
    bool registerHotKey (const HotKeySpec& spec, std::string& error);
    void unregister();
    bool isRegistered() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sinefold
