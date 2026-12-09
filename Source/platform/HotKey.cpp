#include "platform/HotKey.h"

#include <windows.h>

#include <algorithm>
#include <utility>

namespace sinefold
{
namespace
{

constexpr int keyboardModifiers = juce::ModifierKeys::shiftModifier
                                  | juce::ModifierKeys::ctrlModifier
                                  | juce::ModifierKeys::altModifier
                                  | juce::ModifierKeys::commandModifier;

// On Windows the command flag aliases ctrl, so only treat it as a separate
// Windows-key modifier when the platform gives it its own bit.
constexpr int commandModifier = juce::ModifierKeys::commandModifier
                                & ~juce::ModifierKeys::ctrlModifier;

} // namespace

bool HotKeySpec::isUsable() const noexcept
{
    if (keyCode <= 0)
        return false;

    const auto modifiers = this->modifiers & keyboardModifiers;

    if ((modifiers & (juce::ModifierKeys::ctrlModifier
                      | juce::ModifierKeys::altModifier
                      | juce::ModifierKeys::commandModifier)) == 0)
        return false;

    return windowsVirtualKeyFor (keyCode) != 0;
}

std::string HotKeySpec::description() const
{
    if (keyCode == 0)
        return {};

    std::string text;
    const auto add = [&text] (const char* part)
    {
        if (! text.empty())
            text += "+";

        text += part;
    };

    const auto modifiers = this->modifiers & keyboardModifiers;

    if ((modifiers & juce::ModifierKeys::ctrlModifier) != 0)
        add ("Ctrl");

    if ((modifiers & juce::ModifierKeys::altModifier) != 0)
        add ("Alt");

    if ((modifiers & juce::ModifierKeys::shiftModifier) != 0)
        add ("Shift");

    if ((modifiers & commandModifier) != 0)
        add ("Win");

    const auto keyName = juce::KeyPress (keyCode, juce::ModifierKeys(), 0)
                             .getTextDescription()
                             .toStdString();

    if (! keyName.empty())
        add (keyName.c_str());

    return text;
}

HotKeySpec HotKeySpec::fromKeyPress (const juce::KeyPress& key)
{
    HotKeySpec spec;
    spec.keyCode = std::max (0, key.getKeyCode());
    spec.modifiers = key.getModifiers().getRawFlags() & keyboardModifiers;
    return spec;
}

unsigned int windowsVirtualKeyFor (int juceKeyCode)
{
    if (juceKeyCode <= 0)
        return 0;

    if (juceKeyCode >= 'a' && juceKeyCode <= 'z')
        return static_cast<unsigned int> (juceKeyCode - 'a' + 'A');

    const auto key = juceKeyCode & 0xffff;

    if (key <= 0 || key > 0xff)
        return 0;

    return static_cast<unsigned int> (key);
}

unsigned int windowsModifiersFor (int juceModifiers)
{
    unsigned int modifiers = 0;

    if ((juceModifiers & juce::ModifierKeys::ctrlModifier) != 0)
        modifiers |= MOD_CONTROL;

    if ((juceModifiers & juce::ModifierKeys::altModifier) != 0)
        modifiers |= MOD_ALT;

    if ((juceModifiers & juce::ModifierKeys::shiftModifier) != 0)
        modifiers |= MOD_SHIFT;

    if ((juceModifiers & commandModifier) != 0)
        modifiers |= MOD_WIN;

    return modifiers;
}

struct GlobalHotKey::Impl
{
    static constexpr int hotKeyId = 0x5346;
    static constexpr wchar_t className[] = L"SineFoldMonitorGlobalHotKey";

    static LRESULT CALLBACK windowProc (HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<Impl*> (GetWindowLongPtrW (window, GWLP_USERDATA));

        if (message == WM_NCCREATE)
        {
            auto* create = reinterpret_cast<CREATESTRUCTW*> (lParam);
            self = static_cast<Impl*> (create->lpCreateParams);
            SetWindowLongPtrW (window, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (self));

            if (self != nullptr)
                self->window = window;
        }

        if (message == WM_HOTKEY && self != nullptr && wParam == static_cast<WPARAM> (hotKeyId))
        {
            if (self->callback)
                self->callback();

            return 0;
        }

        return DefWindowProcW (window, message, wParam, lParam);
    }

    bool ensureWindow (std::string& error)
    {
        if (window != nullptr)
            return true;

        const auto instance = GetModuleHandleW (nullptr);
        WNDCLASSEXW windowClass {};
        windowClass.cbSize = sizeof (windowClass);
        windowClass.lpfnWndProc = &Impl::windowProc;
        windowClass.hInstance = instance;
        windowClass.lpszClassName = className;

        if (RegisterClassExW (&windowClass) == 0
            && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            error = "Could not create the hotkey window.";
            return false;
        }

        window = CreateWindowExW (0, className, L"", 0, 0, 0, 0, 0,
                                  HWND_MESSAGE, nullptr, instance, this);

        if (window == nullptr)
        {
            error = "Could not create the hotkey window.";
            return false;
        }

        return true;
    }

    HWND window = nullptr;
    bool registered = false;
    HotKeySpec spec;
    std::function<void()> callback;
};

GlobalHotKey::GlobalHotKey()
    : impl_ (std::make_unique<Impl>())
{
}

GlobalHotKey::~GlobalHotKey()
{
    unregister();

    if (impl_ != nullptr && impl_->window != nullptr)
        DestroyWindow (impl_->window);
}

void GlobalHotKey::setCallback (std::function<void()> callback)
{
    impl_->callback = std::move (callback);
}

bool GlobalHotKey::registerHotKey (const HotKeySpec& spec, std::string& error)
{
    error.clear();
    unregister();

    if (! spec.isUsable())
    {
        error = "Use Ctrl, Alt or Win with a letter, number or function key.";
        return false;
    }

    if (! impl_->ensureWindow (error))
        return false;

    if (RegisterHotKey (impl_->window, Impl::hotKeyId,
                        windowsModifiersFor (spec.modifiers),
                        windowsVirtualKeyFor (spec.keyCode))
        == FALSE)
    {
        error = "That shortcut is already in use by another application.";
        return false;
    }

    impl_->spec = spec;
    impl_->registered = true;
    return true;
}

void GlobalHotKey::unregister()
{
    if (impl_ == nullptr || ! impl_->registered)
        return;

    UnregisterHotKey (impl_->window, Impl::hotKeyId);
    impl_->registered = false;
}

bool GlobalHotKey::isRegistered() const noexcept
{
    return impl_ != nullptr && impl_->registered;
}

} // namespace sinefold
