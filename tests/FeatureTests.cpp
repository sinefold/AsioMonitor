#include "TestFramework.h"

#include "config/ChainModel.h"
#include "config/Settings.h"
#include "platform/HotKey.h"
#include "asio/DriverIds.h"
#include "asio/Registration.h"

#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <windows.h>

using namespace sinefold;

TEST_CASE (move_slot_reorders_both_directions)
{
    ProfileSettings profile;
    profile.slots = { { "a", "", false, 1.0f },
                      { "b", "", false, 1.0f },
                      { "c", "", false, 1.0f } };

    CHECK (moveSlot (profile, 0, 2));
    CHECK_EQ (profile.slots[0].path, std::string ("b"));
    CHECK_EQ (profile.slots[1].path, std::string ("c"));
    CHECK_EQ (profile.slots[2].path, std::string ("a"));

    CHECK (moveSlot (profile, 2, 0));
    CHECK_EQ (profile.slots[0].path, std::string ("a"));
    CHECK_EQ (profile.slots[1].path, std::string ("b"));
    CHECK_EQ (profile.slots[2].path, std::string ("c"));
}

TEST_CASE (move_slot_rejects_invalid_indices)
{
    ProfileSettings profile;
    profile.slots = { { "a", "", false, 1.0f }, { "b", "", false, 1.0f } };

    CHECK (! moveSlot (profile, -1, 0));
    CHECK (! moveSlot (profile, 0, 2));
    CHECK (! moveSlot (profile, 1, 1));
    CHECK_EQ (profile.slots[0].path, std::string ("a"));
    CHECK_EQ (profile.slots[1].path, std::string ("b"));
}

TEST_CASE (set_slot_bypassed_updates_only_the_slot)
{
    ProfileSettings profile;
    profile.slots = { { "a", "", false, 1.0f }, { "b", "", false, 1.0f } };

    CHECK (setSlotBypassed (profile, 1, true));
    CHECK (! profile.slots[0].bypassed);
    CHECK (profile.slots[1].bypassed);
    CHECK (! setSlotBypassed (profile, 1, true));
    CHECK (! setSlotBypassed (profile, 2, false));
}

TEST_CASE (settings_round_trips_tray_and_hotkey)
{
    const auto file = juce::File::createTempFile (".json");
    Settings settings;
    settings.trayEnabled = false;
    settings.hotkeyEnabled = true;
    settings.hotkeyKeyCode = 'M';
    settings.hotkeyModifiers = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier;

    std::string error;
    CHECK (settings.saveToFile (file, error));
    CHECK (error.empty());

    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK (! loaded.trayEnabled);
    CHECK (loaded.hotkeyEnabled);
    CHECK_EQ (loaded.hotkeyKeyCode, static_cast<int> ('M'));
    CHECK_EQ (loaded.hotkeyModifiers,
              static_cast<int> (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier));

    file.deleteFile();
}

TEST_CASE (hotkey_spec_describes_and_maps_keys)
{
    const auto key = juce::KeyPress ('m',
                                     juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier,
                                     'm');
    const auto spec = HotKeySpec::fromKeyPress (key);

    CHECK (spec.isUsable());
    CHECK_EQ (spec.description(), std::string ("Ctrl+Alt+M"));
    CHECK_EQ (windowsVirtualKeyFor (spec.keyCode), static_cast<unsigned int> ('M'));
    CHECK_EQ (windowsModifiersFor (spec.modifiers),
              static_cast<unsigned int> (MOD_CONTROL | MOD_ALT));
}

TEST_CASE (hotkey_spec_rejects_plain_and_shift_only_keys)
{
    CHECK (! HotKeySpec::fromKeyPress (juce::KeyPress ('M')).isUsable());
    CHECK (! HotKeySpec::fromKeyPress (juce::KeyPress ('M', juce::ModifierKeys::shiftModifier, 'M'))
                .isUsable());
}

TEST_CASE (global_hotkey_rejects_unusable_spec)
{
    GlobalHotKey hotkey;
    std::string error;

    CHECK (! hotkey.registerHotKey ({}, error));
    CHECK (! error.empty());
    CHECK (! hotkey.isRegistered());
}

TEST_CASE (hotkey_spec_maps_function_keys)
{
    const auto spec = HotKeySpec::fromKeyPress (
        juce::KeyPress (juce::KeyPress::F1Key, juce::ModifierKeys::ctrlModifier, 0));

    CHECK (spec.isUsable());
    CHECK_EQ (windowsVirtualKeyFor (spec.keyCode), static_cast<unsigned int> (VK_F1));
    CHECK_EQ (spec.description(), std::string ("Ctrl+F1"));
}

TEST_CASE (registration_round_trips_in_a_temporary_hive)
{
    constexpr wchar_t testRoot[] = L"Software\\SineFoldMonitorTests";
    RegDeleteTreeW (HKEY_CURRENT_USER, testRoot);

    RegistrationRoots roots;
    roots.asioRoot = HKEY_CURRENT_USER;
    roots.asioKeyPath = std::wstring (testRoot) + L"\\ASIO\\SineFold Monitor";
    roots.classRoot = HKEY_CURRENT_USER;
    roots.classKeyPath = std::wstring (testRoot) + L"\\Classes\\CLSID\\" + driverClsidString();

    std::wstring error;
    CHECK (registerDriverAt (L"C:\\test\\SineFoldMonitorAsio.dll", roots, error));
    CHECK (error.empty());

    HKEY key = nullptr;
    CHECK_EQ (RegOpenKeyExW (HKEY_CURRENT_USER, roots.asioKeyPath.c_str(), 0, KEY_READ, &key),
              static_cast<LSTATUS> (ERROR_SUCCESS));

    wchar_t description[128] = {};
    DWORD descriptionBytes = sizeof (description);
    DWORD type = 0;
    CHECK_EQ (RegQueryValueExW (key, L"Description", nullptr, &type,
                                reinterpret_cast<BYTE*> (description), &descriptionBytes),
              static_cast<LSTATUS> (ERROR_SUCCESS));
    CHECK_EQ (std::wstring (description), std::wstring (L"SineFold Monitor"));
    RegCloseKey (key);

    CHECK (unregisterDriverAt (roots, error));
    CHECK (error.empty());
    CHECK_EQ (RegOpenKeyExW (HKEY_CURRENT_USER, roots.asioKeyPath.c_str(), 0, KEY_READ, &key),
              static_cast<LSTATUS> (ERROR_FILE_NOT_FOUND));
    CHECK_EQ (RegOpenKeyExW (HKEY_CURRENT_USER, roots.classKeyPath.c_str(), 0, KEY_READ, &key),
              static_cast<LSTATUS> (ERROR_FILE_NOT_FOUND));

    RegDeleteTreeW (HKEY_CURRENT_USER, testRoot);
}
