#pragma once

#include "config/Settings.h"

#include <string>

namespace sinefold
{

// Moves a slot to a new row. Returns false when either index is out of range
// or the slot would stay in place.
bool moveSlot (ChainSettings& chain, int from, int to);

// Sets the bypass flag on one slot. Returns false when the index is invalid or
// the flag already has the requested value.
bool setSlotBypassed (ChainSettings& chain, int index, bool bypassed);

// The name shown for a chain, with a fallback when the stored name is empty.
std::string chainName (const Settings& settings, int index);

// Returns desired, or desired with a numeric suffix when another chain already
// uses that name. Names are compared case-insensitively.
std::string uniqueChainName (const Settings& settings, const std::string& desired);

// Appends a chain with a unique name and returns its index.
int addChain (Settings& settings, const std::string& name);

// Removes a chain, keeping at least one chain and adjusting activeChain.
bool removeChain (Settings& settings, int index);

// Renames a chain. Returns false for an invalid index or when the resulting
// name matches the current one.
bool renameChain (Settings& settings, int index, const std::string& name);

} // namespace sinefold
