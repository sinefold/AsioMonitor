#pragma once

#include <string>
#include <vector>

namespace juce { class File; }

namespace sinefold
{

struct PluginSlotSettings
{
    std::string path;
    std::string stateBase64;
    bool bypassed = false;
    float wetDry = 1.0f;
    std::string name; // user label shown in the chain list; empty means derive it
};

struct ProfileSettings
{
    std::vector<PluginSlotSettings> slots;
};

struct Settings
{
    std::string realDriverName;
    std::string activeProfile = "monitors";
    int fadeMs = 20;
    double outputTrimDb = 0.0;
    bool trayEnabled = true;
    bool hotkeyEnabled = false;
    int hotkeyKeyCode = 0;
    int hotkeyModifiers = 0;
    ProfileSettings monitors;
    ProfileSettings headphones;

    // Returns defaults when the file is missing or invalid; error describes
    // what happened without preventing startup.
    static Settings load (std::string& error);
    static Settings loadFromFile (const juce::File& file, std::string& error);
    bool save (std::string& error) const;
    bool saveToFile (const juce::File& file, std::string& error) const;

    static juce::File defaultFile();
};

} // namespace sinefold
