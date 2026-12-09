#pragma once

#include "config/Settings.h"

namespace sinefold
{

// Moves a slot to a new row. Returns false when either index is out of range
// or the slot would stay in place.
bool moveSlot (ProfileSettings& profile, int from, int to);

// Sets the bypass flag on one slot. Returns false when the index is invalid or
// the flag already has the requested value.
bool setSlotBypassed (ProfileSettings& profile, int index, bool bypassed);

} // namespace sinefold
