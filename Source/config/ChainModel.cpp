#include "config/ChainModel.h"

#include <utility>

namespace sinefold
{

bool moveSlot (ProfileSettings& profile, int from, int to)
{
    const auto count = static_cast<int> (profile.slots.size());

    if (from < 0 || from >= count || to < 0 || to >= count || from == to)
        return false;

    auto slot = std::move (profile.slots[static_cast<std::size_t> (from)]);
    profile.slots.erase (profile.slots.begin() + from);
    profile.slots.insert (profile.slots.begin() + to, std::move (slot));
    return true;
}

bool setSlotBypassed (ProfileSettings& profile, int index, bool bypassed)
{
    if (index < 0 || index >= static_cast<int> (profile.slots.size()))
        return false;

    auto& slot = profile.slots[static_cast<std::size_t> (index)];

    if (slot.bypassed == bypassed)
        return false;

    slot.bypassed = bypassed;
    return true;
}

} // namespace sinefold
