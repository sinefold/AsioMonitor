#include "config/Settings.h"

#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>

namespace sinefold
{
namespace
{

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

juce::var toVar (const ProfileSettings& profile)
{
    juce::Array<juce::var> slots;

    for (const auto& slot : profile.slots)
        slots.add (toVar (slot));

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("slots", slots);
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

ProfileSettings profileFromVar (const juce::var& value)
{
    ProfileSettings profile;

    if (! value.isObject())
        return profile;

    const auto slots = value.getProperty ("slots", juce::var());

    if (auto* array = slots.getArray())
    {
        for (const auto& item : *array)
            profile.slots.push_back (slotFromVar (item));
    }

    return profile;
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
    settings.activeProfile = parsed.getProperty ("activeProfile", "monitors").toString().toStdString();
    settings.fadeMs = std::clamp (static_cast<int> (parsed.getProperty ("fadeMs", 20)), 0, 1000);
    settings.outputTrimDb = static_cast<double> (parsed.getProperty ("outputTrimDb", 0.0));
    settings.trayEnabled = static_cast<bool> (parsed.getProperty ("trayEnabled", true));
    settings.hotkeyEnabled = static_cast<bool> (parsed.getProperty ("hotkeyEnabled", false));
    settings.hotkeyKeyCode = std::max (0, static_cast<int> (parsed.getProperty ("hotkeyKeyCode", 0)));
    settings.hotkeyModifiers = static_cast<int> (parsed.getProperty ("hotkeyModifiers", 0))
                               & (juce::ModifierKeys::shiftModifier
                                  | juce::ModifierKeys::ctrlModifier
                                  | juce::ModifierKeys::altModifier
                                  | juce::ModifierKeys::commandModifier);

    const auto profiles = parsed.getProperty ("profiles", juce::var());

    if (profiles.isObject())
    {
        settings.monitors = profileFromVar (profiles.getProperty ("monitors", juce::var()));
        settings.headphones = profileFromVar (profiles.getProperty ("headphones", juce::var()));
    }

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

    juce::DynamicObject::Ptr profiles = new juce::DynamicObject();
    profiles->setProperty ("monitors", toVar (monitors));
    profiles->setProperty ("headphones", toVar (headphones));

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty ("version", 1);
    object->setProperty ("realDriverName", juce::String (realDriverName));
    object->setProperty ("activeProfile", juce::String (activeProfile));
    object->setProperty ("fadeMs", fadeMs);
    object->setProperty ("outputTrimDb", outputTrimDb);
    object->setProperty ("trayEnabled", trayEnabled);
    object->setProperty ("hotkeyEnabled", hotkeyEnabled);
    object->setProperty ("hotkeyKeyCode", hotkeyKeyCode);
    object->setProperty ("hotkeyModifiers", hotkeyModifiers);
    object->setProperty ("profiles", juce::var (profiles.get()));

    if (! file.replaceWithText (juce::JSON::toString (juce::var (object.get()), false)))
    {
        error = "could not write settings: " + file.getFullPathName().toStdString();
        return false;
    }

    error.clear();
    return true;
}

} // namespace sinefold
