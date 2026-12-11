#include "config/Settings.h"

#include <juce_core/juce_core.h>

#include <algorithm>

namespace sinefold
{
namespace
{

constexpr int settingsVersion = 4;
constexpr int chainFileVersion = 3;
constexpr int eqProfileVersion = 1;

juce::String eqTypeToString (EqFilterType type)
{
    switch (type)
    {
        case EqFilterType::lowShelf: return "lowShelf";
        case EqFilterType::highShelf: return "highShelf";
        case EqFilterType::peak:
        default: return "peak";
    }
}

EqFilterType eqTypeFromString (const juce::String& text)
{
    const auto value = text.trim().toLowerCase().replaceCharacter (' ', '_');

    if (value == "low_shelf" || value == "lowshelf")
        return EqFilterType::lowShelf;

    if (value == "high_shelf" || value == "highshelf")
        return EqFilterType::highShelf;

    return EqFilterType::peak;
}

EqBand clampedEqBand (const EqBand& band)
{
    EqBand result = band;
    result.frequency = std::clamp (result.frequency, kEqMinFrequency, kEqMaxFrequency);
    result.gainDb = std::clamp (result.gainDb, kEqMinGainDb, kEqMaxGainDb);
    result.q = std::clamp (result.q, kEqMinQ, kEqMaxQ);
    return result;
}

juce::var toVar (const EqBand& band)
{
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("type", eqTypeToString (band.type));
    object->setProperty ("frequency", band.frequency);
    object->setProperty ("gainDb", band.gainDb);
    object->setProperty ("q", band.q);
    return juce::var (object.get());
}

juce::var toVar (const EqSettings& eq)
{
    juce::Array<juce::var> bands;

    for (const auto& band : eq.bands)
        bands.add (toVar (band));

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("preampDb", eq.preampDb);
    object->setProperty ("bands", bands);
    return juce::var (object.get());
}

EqBand eqBandFromVar (const juce::var& value, const EqBand& fallback)
{
    EqBand band = fallback;

    if (! value.isObject())
        return band;

    band.type = eqTypeFromString (value.getProperty ("type", eqTypeToString (fallback.type))
                                      .toString());
    band.frequency = static_cast<double> (value.getProperty ("frequency",
                                                              fallback.frequency));
    band.gainDb = static_cast<double> (value.getProperty ("gainDb",
                                                           value.getProperty ("gain",
                                                                              fallback.gainDb)));
    band.q = static_cast<double> (value.getProperty ("q", fallback.q));
    return clampedEqBand (band);
}

EqSettings eqFromVar (const juce::var& value)
{
    EqSettings eq;

    if (! value.isObject())
        return eq;

    eq.preampDb = std::clamp (static_cast<double> (value.getProperty ("preampDb", 0.0)),
                              kEqMinPreampDb, kEqMaxPreampDb);

    const auto bands = value.getProperty ("bands", juce::var());

    if (auto* array = bands.getArray())
    {
        for (int i = 0; i < kEqBandCount && i < array->size(); ++i)
        {
            auto& target = eq.bands[static_cast<std::size_t> (i)];
            target = eqBandFromVar ((*array)[i], target);
        }
    }

    return eq;
}

juce::var toVar (const ConvolutionSettings& convolution)
{
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("path", juce::String (convolution.path));
    object->setProperty ("gainDb", std::clamp (convolution.gainDb, kConvolutionMinGainDb,
                                               kConvolutionMaxGainDb));
    return juce::var (object.get());
}

ConvolutionSettings convolutionFromVar (const juce::var& value)
{
    ConvolutionSettings convolution;

    if (! value.isObject())
        return convolution;

    convolution.path = value.getProperty ("path", "").toString().toStdString();
    convolution.gainDb = std::clamp (
        static_cast<double> (value.getProperty ("gainDb", 0.0)),
        kConvolutionMinGainDb, kConvolutionMaxGainDb);
    return convolution;
}

juce::var toVar (const PluginSlotSettings& slot)
{
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("path", juce::String (slot.path));
    object->setProperty ("state", juce::String (slot.stateBase64));
    object->setProperty ("bypassed", slot.bypassed);
    object->setProperty ("wetDry", slot.wetDry);
    object->setProperty ("name", juce::String (slot.name));
    return juce::var (object.get());
}

juce::var toVar (const ChainSettings& chain)
{
    juce::Array<juce::var> slots;

    for (const auto& slot : chain.slots)
        slots.add (toVar (slot));

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("name", juce::String (chain.name));
    object->setProperty ("slots", slots);
    object->setProperty ("eq", toVar (chain.eq));
    object->setProperty ("convolution", toVar (chain.convolution));
    return juce::var (object.get());
}

PluginSlotSettings slotFromVar (const juce::var& value)
{
    PluginSlotSettings slot;

    if (! value.isObject())
        return slot;

    slot.path = value.getProperty ("path", "").toString().toStdString();
    slot.stateBase64 = value.getProperty ("state", "").toString().toStdString();
    slot.bypassed = static_cast<bool> (value.getProperty ("bypassed", false));
    slot.wetDry = static_cast<float> (static_cast<double> (value.getProperty ("wetDry", 1.0)));
    slot.name = value.getProperty ("name", "").toString().toStdString();
    return slot;
}

std::vector<PluginSlotSettings> slotsFromVar (const juce::var& value)
{
    std::vector<PluginSlotSettings> slots;

    if (auto* array = value.getArray())
    {
        for (const auto& item : *array)
            slots.push_back (slotFromVar (item));
    }

    return slots;
}

ChainSettings chainFromVar (const juce::var& value)
{
    ChainSettings chain;

    if (! value.isObject())
        return chain;

    chain.name = value.getProperty ("name", "").toString().trim().toStdString();
    chain.slots = slotsFromVar (value.getProperty ("slots", juce::var()));
    chain.eq = eqFromVar (value.getProperty ("eq", juce::var()));
    chain.convolution = convolutionFromVar (value.getProperty ("convolution", juce::var()));
    return chain;
}

std::vector<ChainSettings> defaultChains()
{
    return { ChainSettings { "Monitors", {} }, ChainSettings { "Headphones", {} } };
}

} // namespace

juce::File Settings::defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("SineFold")
        .getChildFile ("Monitor")
        .getChildFile ("settings.json");
}

Settings Settings::load (std::string& error)
{
    return loadFromFile (defaultFile(), error);
}

Settings Settings::loadFromFile (const juce::File& file, std::string& error)
{
    Settings settings;

    if (! file.existsAsFile())
    {
        error = "settings file not found: " + file.getFullPathName().toStdString();
        return settings;
    }

    juce::var parsed;
    const auto result = juce::JSON::parse (file.loadFileAsString(), parsed);

    if (result.failed())
    {
        error = "could not parse settings: " + result.getErrorMessage().toStdString();
        return settings;
    }

    if (! parsed.isObject())
    {
        error = "settings root is not a JSON object";
        return settings;
    }

    settings.realDriverName = parsed.getProperty ("realDriverName", "").toString().toStdString();
    settings.fadeMs = std::clamp (static_cast<int> (parsed.getProperty ("fadeMs", 20)), 0, 1000);
    settings.outputTrimDb = static_cast<double> (parsed.getProperty ("outputTrimDb", 0.0));
    settings.trayEnabled = static_cast<bool> (parsed.getProperty ("trayEnabled", true));

    settings.chains.clear();

    const auto chainsVar = parsed.getProperty ("chains", juce::var());

    if (auto* chains = chainsVar.getArray())
    {
        for (const auto& item : *chains)
            settings.chains.push_back (chainFromVar (item));
    }

    // Version 1 stored two fixed profiles. Import them under their old names so
    // an existing installation keeps its chains after the upgrade.
    if (settings.chains.empty())
    {
        const auto profiles = parsed.getProperty ("profiles", juce::var());

        if (profiles.isObject())
        {
            const auto monitorsVar = profiles.getProperty ("monitors", juce::var());
            const auto headphonesVar = profiles.getProperty ("headphones", juce::var());

            ChainSettings monitors;
            monitors.name = "Monitors";
            monitors.slots = slotsFromVar (monitorsVar.getProperty ("slots", juce::var()));

            ChainSettings headphones;
            headphones.name = "Headphones";
            headphones.slots = slotsFromVar (headphonesVar.getProperty ("slots", juce::var()));

            settings.chains.push_back (std::move (monitors));
            settings.chains.push_back (std::move (headphones));
        }
    }

    if (settings.chains.empty())
        settings.chains = defaultChains();

    for (std::size_t i = 0; i < settings.chains.size(); ++i)
    {
        if (settings.chains[i].name.empty())
            settings.chains[i].name = "Chain " + std::to_string (i + 1);
    }

    if (parsed.hasProperty ("activeChain"))
    {
        settings.activeChain = static_cast<int> (parsed.getProperty ("activeChain", 0));
    }
    else
    {
        settings.activeChain = parsed.getProperty ("activeProfile", "monitors").toString() == "headphones"
                                   ? 1
                                   : 0;
    }

    settings.activeChain = std::clamp (settings.activeChain, 0,
                                       static_cast<int> (settings.chains.size()) - 1);

    error.clear();
    return settings;
}

bool Settings::save (std::string& error) const
{
    return saveToFile (defaultFile(), error);
}

bool Settings::saveToFile (const juce::File& file, std::string& error) const
{
    const auto directory = file.getParentDirectory();

    if (! directory.exists() && directory.createDirectory().failed())
    {
        error = "could not create settings directory: " + directory.getFullPathName().toStdString();
        return false;
    }

    juce::Array<juce::var> chainArray;

    for (const auto& chain : chains)
        chainArray.add (toVar (chain));

    const auto active = std::clamp (activeChain, 0,
                                    std::max (0, static_cast<int> (chains.size()) - 1));

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("version", settingsVersion);
    object->setProperty ("realDriverName", juce::String (realDriverName));
    object->setProperty ("activeChain", active);
    object->setProperty ("fadeMs", fadeMs);
    object->setProperty ("outputTrimDb", outputTrimDb);
    object->setProperty ("trayEnabled", trayEnabled);
    object->setProperty ("chains", chainArray);

    if (! file.replaceWithText (juce::JSON::toString (juce::var (object.get()), false)))
    {
        error = "could not write settings: " + file.getFullPathName().toStdString();
        return false;
    }

    error.clear();
    return true;
}

bool saveChainToFile (const ChainSettings& chain, const juce::File& file, std::string& error)
{
    const auto directory = file.getParentDirectory();

    if (! directory.exists() && directory.createDirectory().failed())
    {
        error = "could not create chain directory: " + directory.getFullPathName().toStdString();
        return false;
    }

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("format", "sinefold-chain");
    object->setProperty ("version", chainFileVersion);
    object->setProperty ("name", juce::String (chain.name));
    const auto chainObject = toVar (chain);
    object->setProperty ("slots", chainObject.getProperty ("slots", juce::var()));
    object->setProperty ("eq", chainObject.getProperty ("eq", juce::var()));
    object->setProperty ("convolution",
                         chainObject.getProperty ("convolution", juce::var()));

    if (! file.replaceWithText (juce::JSON::toString (juce::var (object.get()), false)))
    {
        error = "could not write chain: " + file.getFullPathName().toStdString();
        return false;
    }

    error.clear();
    return true;
}

bool loadChainFromFile (const juce::File& file, ChainSettings& chain, std::string& error)
{
    if (! file.existsAsFile())
    {
        error = "chain file not found: " + file.getFullPathName().toStdString();
        return false;
    }

    juce::var parsed;
    const auto result = juce::JSON::parse (file.loadFileAsString(), parsed);

    if (result.failed())
    {
        error = "could not parse chain: " + result.getErrorMessage().toStdString();
        return false;
    }

    if (! parsed.isObject())
    {
        error = "chain file root is not a JSON object";
        return false;
    }

    const auto nested = parsed.getProperty ("chain", juce::var());
    const auto source = nested.isObject() ? nested : parsed;

    if (! source.getProperty ("slots", juce::var()).isArray())
    {
        error = "not a SineFold chain file";
        return false;
    }

    chain = chainFromVar (source);

    if (chain.name.empty())
        chain.name = "Imported chain";

    error.clear();
    return true;
}

bool saveEqProfileToFile (const EqSettings& eq, const std::string& name,
                          const juce::File& file, std::string& error)
{
    const auto directory = file.getParentDirectory();

    if (! directory.exists() && directory.createDirectory().failed())
    {
        error = "could not create EQ profile directory: "
                + directory.getFullPathName().toStdString();
        return false;
    }

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("format", "sinefold-eq");
    object->setProperty ("version", eqProfileVersion);
    object->setProperty ("name", juce::String (name));
    object->setProperty ("eq", toVar (eq));

    if (! file.replaceWithText (juce::JSON::toString (juce::var (object.get()), false)))
    {
        error = "could not write EQ profile: " + file.getFullPathName().toStdString();
        return false;
    }

    error.clear();
    return true;
}

bool loadEqProfileFromFile (const juce::File& file, EqSettings& eq, std::string& name,
                            std::string& error)
{
    if (! file.existsAsFile())
    {
        error = "EQ profile not found: " + file.getFullPathName().toStdString();
        return false;
    }

    if (! loadEqProfileFromText (file.loadFileAsString().toStdString(), eq, name, error))
        return false;

    if (name.empty())
        name = file.getFileNameWithoutExtension().toStdString();

    return true;
}

bool loadEqProfileFromText (const std::string& text, EqSettings& eq, std::string& name,
                            std::string& error, std::string* title)
{
    if (title != nullptr)
        title->clear();

    juce::var parsed;
    const auto result = juce::JSON::parse (juce::String (text), parsed);

    if (result.failed())
    {
        error = "could not parse EQ profile: " + result.getErrorMessage().toStdString();
        return false;
    }

    if (! parsed.isObject())
    {
        error = "EQ profile root is not a JSON object";
        return false;
    }

    // Accept the profile we write, a bare { preampDb, bands } object, or the
    // "eq" member of a chain/configuration file.
    auto source = parsed.getProperty ("eq", juce::var());

    if (! source.isObject())
        source = parsed;

    if (! source.getProperty ("bands", juce::var()).isArray()
        && ! source.hasProperty ("preampDb"))
    {
        error = "not a SineFold EQ profile";
        return false;
    }

    eq = eqFromVar (source);
    name = parsed.getProperty ("name", juce::var()).toString().trim().toStdString();

    if (title != nullptr)
        *title = parsed.getProperty ("title", juce::var()).toString().trim().toStdString();

    error.clear();
    return true;
}

} // namespace sinefold
