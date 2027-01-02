// SavedCapacities.h: the refresh-saved-capacities mod's switch and rule (TPW_MOD_HOOK refresh_saved_capacities).
// A shop, toilet or sideshow gets its capacity once, when it is placed: the settings' Upgrades[0].InitCapacity, held to
// MinCapacity and MaxCapacity where the settings give them (CObject's constructor and CObject::SetOperatingCapacity,
// src/game/Object.cpp). A park keeps that number, so settings raised later reach only what is placed afterwards. The
// player cannot change it either: only the ride panel has a capacity to set and an upgrade to buy. With the mod on, a
// park's shops, toilets and sideshows whose number is below what one placed today would get are given that number as the
// park loads. None is ever lowered, and rides and other features are never touched.
#pragma once


#include <cstdint>

// TPW_PORT_FIX mods gModRefreshSavedCapacities | Mac: no such flag | Port: TPW_MOD_HOOK refresh_saved_capacities, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, a loaded park's shops, toilets and sideshows below today's starting capacity are raised to it (tpw::RefreshSavedCapacities, src/game/save/SaveLoad.cpp) | Why: tpw-mods refresh-saved-capacities, contributed by CornyDonkeh
inline bool gModRefreshSavedCapacities = false;

namespace tpw {

// The capacity an object placed today starts with: the settings' starting capacity as CObject::SetOperatingCapacity holds
// it to the bounds (only when their sum, which wraps, is above 0). 0: none (the settings give no starting capacity, or
// one a park cannot keep in its byte).
inline int32_t StartingCapacity(int32_t start, int32_t minimum, int32_t maximum) {
    if (start < 1 || start > 0xff) return 0;
    if (static_cast<int32_t>(static_cast<uint32_t>(minimum) + static_cast<uint32_t>(maximum)) > 0) {
        if (start < minimum) start = minimum;
        else if (start > maximum) start = maximum;
    }
    return start < 1 || start > 0xff ? 0 : start;
}

// The pass over the park just loaded: the number of shops, toilets and sideshows it raised. Named here so that the mod's
// test reaches it.
int32_t RefreshSavedCapacities();

}  // namespace tpw

