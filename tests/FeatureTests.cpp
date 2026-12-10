#include "TestFramework.h"

#include "config/ChainModel.h"
#include "config/Settings.h"
#include "asio/DriverIds.h"
#include "asio/Registration.h"

#include <juce_core/juce_core.h>

#include <windows.h>

using namespace sinefold;

TEST_CASE (move_slot_reorders_both_directions)
{
    ChainSettings chain;
    chain.slots = { { "a", "", false, 1.0f },
                    { "b", "", false, 1.0f },
                    { "c", "", false, 1.0f } };

    CHECK (moveSlot (chain, 0, 2));
    CHECK_EQ (chain.slots[0].path, std::string ("b"));
    CHECK_EQ (chain.slots[1].path, std::string ("c"));
    CHECK_EQ (chain.slots[2].path, std::string ("a"));

    CHECK (moveSlot (chain, 2, 0));
    CHECK_EQ (chain.slots[0].path, std::string ("a"));
    CHECK_EQ (chain.slots[1].path, std::string ("b"));
    CHECK_EQ (chain.slots[2].path, std::string ("c"));
}

TEST_CASE (move_slot_rejects_invalid_indices)
{
    ChainSettings chain;
    chain.slots = { { "a", "", false, 1.0f }, { "b", "", false, 1.0f } };

    CHECK (! moveSlot (chain, -1, 0));
    CHECK (! moveSlot (chain, 0, 2));
    CHECK (! moveSlot (chain, 1, 1));
    CHECK_EQ (chain.slots[0].path, std::string ("a"));
    CHECK_EQ (chain.slots[1].path, std::string ("b"));
}

TEST_CASE (set_slot_bypassed_updates_only_the_slot)
{
    ChainSettings chain;
    chain.slots = { { "a", "", false, 1.0f }, { "b", "", false, 1.0f } };

    CHECK (setSlotBypassed (chain, 1, true));
    CHECK (! chain.slots[0].bypassed);
    CHECK (chain.slots[1].bypassed);
    CHECK (! setSlotBypassed (chain, 1, true));
    CHECK (! setSlotBypassed (chain, 2, false));
}

TEST_CASE (settings_round_trips_tray_and_chains)
{
    const auto file = juce::File::createTempFile (".json");
    Settings settings;
    settings.trayEnabled = false;
    settings.activeChain = 1;
    settings.chains[1].name = "HD 600";

    std::string error;
    CHECK (settings.saveToFile (file, error));
    CHECK (error.empty());

    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK (! loaded.trayEnabled);
    CHECK_EQ (loaded.activeChain, 1);
    CHECK_EQ (loaded.chains.size(), static_cast<std::size_t> (2));
    CHECK_EQ (loaded.chains[0].name, std::string ("Monitors"));
    CHECK_EQ (loaded.chains[1].name, std::string ("HD 600"));

    file.deleteFile();
}

TEST_CASE (settings_migrates_legacy_profiles)
{
    const auto file = juce::File::createTempFile (".json");
    CHECK (file.replaceWithText (
        "{\"version\":1,\"activeProfile\":\"headphones\","
        "\"profiles\":{\"monitors\":{\"slots\":[{\"path\":\"C:/monitors.vst3\"}]},"
        "\"headphones\":{\"slots\":[{\"path\":\"C:/headphones.vst3\"}]}}}"));

    std::string error;
    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK_EQ (loaded.chains.size(), static_cast<std::size_t> (2));
    CHECK_EQ (loaded.chains[0].name, std::string ("Monitors"));
    CHECK_EQ (loaded.chains[1].name, std::string ("Headphones"));
    CHECK_EQ (loaded.chains[0].slots.size(), static_cast<std::size_t> (1));
    CHECK_EQ (loaded.chains[1].slots.size(), static_cast<std::size_t> (1));
    CHECK_EQ (loaded.chains[1].slots[0].path, std::string ("C:/headphones.vst3"));
    CHECK_EQ (loaded.activeChain, 1);

    file.deleteFile();
}

TEST_CASE (add_chain_gets_a_unique_name)
{
    Settings settings;

    const auto index = addChain (settings, "Monitors");
    CHECK_EQ (index, 2);
    CHECK_EQ (settings.chains.size(), static_cast<std::size_t> (3));
    CHECK_EQ (settings.chains[2].name, std::string ("Monitors 2"));

    const auto another = addChain (settings, "monitors");
    CHECK_EQ (another, 3);
    CHECK_EQ (settings.chains[3].name, std::string ("monitors 3"));

    const auto unnamed = addChain (settings, "  ");
    CHECK_EQ (unnamed, 4);
    CHECK_EQ (settings.chains[4].name, std::string ("Chain"));
}

TEST_CASE (remove_chain_adjusts_the_active_chain)
{
    Settings settings;
    addChain (settings, "HD 600");
    addChain (settings, "HD 800");
    settings.activeChain = 3;

    CHECK (removeChain (settings, 1));
    CHECK_EQ (settings.chains.size(), static_cast<std::size_t> (3));
    CHECK_EQ (settings.activeChain, 2);
    CHECK_EQ (settings.chains[1].name, std::string ("HD 600"));
    CHECK_EQ (settings.chains[2].name, std::string ("HD 800"));

    CHECK (removeChain (settings, 2));
    CHECK_EQ (settings.activeChain, 1);
    CHECK_EQ (settings.chains[1].name, std::string ("HD 600"));
}

TEST_CASE (remove_chain_keeps_at_least_one)
{
    Settings settings;
    CHECK (removeChain (settings, 0));
    CHECK_EQ (settings.chains.size(), static_cast<std::size_t> (1));
    CHECK (! removeChain (settings, 0));
    CHECK (! removeChain (settings, 1));
    CHECK_EQ (settings.chains.size(), static_cast<std::size_t> (1));
}

TEST_CASE (rename_chain_avoids_duplicate_names)
{
    Settings settings;

    CHECK (renameChain (settings, 0, "HD 600"));
    CHECK_EQ (settings.chains[0].name, std::string ("HD 600"));
    CHECK (! renameChain (settings, 0, "HD 600"));

    CHECK (renameChain (settings, 1, "hd 600"));
    CHECK_EQ (settings.chains[1].name, std::string ("hd 600 2"));

    CHECK (renameChain (settings, 1, "  "));
    CHECK_EQ (settings.chains[1].name, std::string ("Chain"));
}

TEST_CASE (chain_file_round_trips)
{
    const auto file = juce::File::createTempFile (".json");

    ChainSettings chain;
    chain.name = "HD 600";
    chain.slots = { { "C:/eq.vst3", "AAAA", true, 0.5f, "EQ" } };

    std::string error;
    CHECK (saveChainToFile (chain, file, error));
    CHECK (error.empty());

    ChainSettings loaded;
    CHECK (loadChainFromFile (file, loaded, error));
    CHECK (error.empty());
    CHECK_EQ (loaded.name, std::string ("HD 600"));
    CHECK_EQ (loaded.slots.size(), static_cast<std::size_t> (1));
    CHECK_EQ (loaded.slots[0].path, std::string ("C:/eq.vst3"));
    CHECK_EQ (loaded.slots[0].stateBase64, std::string ("AAAA"));
    CHECK (loaded.slots[0].bypassed);
    CHECK_NEAR (loaded.slots[0].wetDry, 0.5f, 1e-6);
    CHECK_EQ (loaded.slots[0].name, std::string ("EQ"));

    file.deleteFile();
}

TEST_CASE (chain_file_rejects_a_settings_file)
{
    const auto file = juce::File::createTempFile (".json");

    Settings settings;
    std::string error;
    CHECK (settings.saveToFile (file, error));

    ChainSettings loaded;
    error.clear();
    CHECK (! loadChainFromFile (file, loaded, error));
    CHECK (! error.empty());

    file.deleteFile();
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
