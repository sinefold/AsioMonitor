#include "config/ChainModel.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace sinefold
{
namespace
{

std::string trimmed (const std::string& text)
{
    const auto first = text.find_first_not_of (" \t\r\n");

    if (first == std::string::npos)
        return {};

    const auto last = text.find_last_not_of (" \t\r\n");
    return text.substr (first, last - first + 1);
}

bool sameName (const std::string& left, const std::string& right)
{
    if (left.size() != right.size())
        return false;

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        if (std::tolower (static_cast<unsigned char> (left[i]))
            != std::tolower (static_cast<unsigned char> (right[i])))
            return false;
    }

    return true;
}

bool nameInUse (const Settings& settings, const std::string& name, int skipIndex)
{
    for (int i = 0; i < static_cast<int> (settings.chains.size()); ++i)
    {
        if (i != skipIndex && sameName (chainName (settings, i), name))
            return true;
    }

    return false;
}

std::string uniqueName (const Settings& settings, const std::string& desired, int skipIndex)
{
    const auto base = trimmed (desired).empty() ? std::string ("Chain") : trimmed (desired);

    if (! nameInUse (settings, base, skipIndex))
        return base;

    for (int suffix = 2;; ++suffix)
    {
        auto candidate = base + " " + std::to_string (suffix);

        if (! nameInUse (settings, candidate, skipIndex))
            return candidate;
    }
}

} // namespace

bool moveSlot (ChainSettings& chain, int from, int to)
{
    const auto count = static_cast<int> (chain.slots.size());

    if (from < 0 || from >= count || to < 0 || to >= count || from == to)
        return false;

    auto slot = std::move (chain.slots[static_cast<std::size_t> (from)]);
    chain.slots.erase (chain.slots.begin() + from);
    chain.slots.insert (chain.slots.begin() + to, std::move (slot));
    return true;
}

bool setSlotBypassed (ChainSettings& chain, int index, bool bypassed)
{
    if (index < 0 || index >= static_cast<int> (chain.slots.size()))
        return false;

    auto& slot = chain.slots[static_cast<std::size_t> (index)];

    if (slot.bypassed == bypassed)
        return false;

    slot.bypassed = bypassed;
    return true;
}

std::string chainName (const Settings& settings, int index)
{
    if (index < 0 || index >= static_cast<int> (settings.chains.size()))
        return "Chain";

    const auto& name = settings.chains[static_cast<std::size_t> (index)].name;

    if (name.empty())
        return "Chain " + std::to_string (index + 1);

    return name;
}

std::string uniqueChainName (const Settings& settings, const std::string& desired)
{
    return uniqueName (settings, desired, -1);
}

int addChain (Settings& settings, const std::string& name)
{
    ChainSettings chain;
    chain.name = uniqueName (settings, name, -1);
    settings.chains.push_back (std::move (chain));

    return static_cast<int> (settings.chains.size()) - 1;
}

bool removeChain (Settings& settings, int index)
{
    if (settings.chains.size() <= 1)
        return false;

    if (index < 0 || index >= static_cast<int> (settings.chains.size()))
        return false;

    settings.chains.erase (settings.chains.begin() + index);

    if (index < settings.activeChain)
        --settings.activeChain;
    else if (index == settings.activeChain)
        settings.activeChain = std::min (index, static_cast<int> (settings.chains.size()) - 1);

    settings.activeChain = std::clamp (settings.activeChain, 0,
                                       static_cast<int> (settings.chains.size()) - 1);
    return true;
}

bool renameChain (Settings& settings, int index, const std::string& name)
{
    if (index < 0 || index >= static_cast<int> (settings.chains.size()))
        return false;

    const auto renamed = uniqueName (settings, name, index);
    auto& current = settings.chains[static_cast<std::size_t> (index)].name;

    if (sameName (current, renamed))
        return false;

    current = renamed;
    return true;
}

} // namespace sinefold
