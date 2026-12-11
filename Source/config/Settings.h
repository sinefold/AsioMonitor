#pragma once

#include "dsp/Convolution.h"
#include "dsp/Eq.h"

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

// One named monitoring chain. Users can keep a chain per set of headphones and
// switch between them without rebuilding the plugin graph.
struct ChainSettings
{
    std::string name;
    std::vector<PluginSlotSettings> slots;
    EqSettings eq;
    ConvolutionSettings convolution;
};

struct Settings
{
    std::string realDriverName;
    std::vector<ChainSettings> chains { ChainSettings { "Monitors", {} },
                                        ChainSettings { "Headphones", {} } };
    int activeChain = 0;
    int fadeMs = 20;
    double outputTrimDb = 0.0;
    bool trayEnabled = true;

    // Returns defaults when the file is missing or invalid; error describes
    // what happened without preventing startup.
    static Settings load (std::string& error);
    static Settings loadFromFile (const juce::File& file, std::string& error);
    bool save (std::string& error) const;
    bool saveToFile (const juce::File& file, std::string& error) const;

    static juce::File defaultFile();
};

// Writes one chain, including its slot state, as a standalone JSON file. Used
// by the panel's chain export.
bool saveChainToFile (const ChainSettings& chain, const juce::File& file, std::string& error);

// Reads a file written by saveChainToFile. A full settings file is not accepted;
// use Settings::loadFromFile for that.
bool loadChainFromFile (const juce::File& file, ChainSettings& chain, std::string& error);

// Writes an EQ as a standalone, reusable profile. Chains and full
// configurations keep embedding the same EQ object, so profiles also survive
// chain/configuration transfer.
bool saveEqProfileToFile (const EqSettings& eq, const std::string& name,
                          const juce::File& file, std::string& error);

// Reads a file written by saveEqProfileToFile. Also accepts a bare object with
// "preampDb"/"bands", or a chain file that contains an "eq" object.
bool loadEqProfileFromFile (const juce::File& file, EqSettings& eq, std::string& name,
                            std::string& error);

// Reads a profile from JSON text; loadEqProfileFromFile is this plus file access.
// `title` receives the optional human label that generated profiles carry
// ("Sennheiser HD600") and stays empty when the file has none, so callers can
// fall back to `name`. It may be nullptr.
bool loadEqProfileFromText (const std::string& text, EqSettings& eq, std::string& name,
                            std::string& error, std::string* title = nullptr);

} // namespace sinefold
