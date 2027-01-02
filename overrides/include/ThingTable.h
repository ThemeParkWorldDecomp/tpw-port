// ThingTable.h: how many entries of the world's table of things (gThingArray, include/World.h) are in use. The original has
// 0x2800 of them, for the visitors, the staff, the rides, the shops and every other object together, and that stays the size
// in every game but one: an offline park with the large-crowds mod on (include/LargeCrowds.h), which has kThingArrayLarge.
// The size comes from what such a park can hold: 10,000 visitors (0x2710), one object for each placed ride, shop and
// feature (the ride system has room for 0x2800 of them, kMaxRideInstances), the staff, and some 16 things there is one of
// each (the park's offices, its bank account, its weather): about 20,260, so 0x8000 leaves some 12,500 over. A thing's number
// is 16 bits everywhere (the map's cells, the visitors' groups, the saved park), and the last one here, 0x7fff, is positive
// in a signed 16 bit word too.
// CWorld::InitThingHeap picks the size each time a park is made or loaded. No other header is needed here, so that the
// engine's sprite lists (src/engine/SpriteManager.cpp) can follow the same size.
#pragma once


#include <cstdint>

// TPW_PORT_FIX mods gThingTableLimit | Mac: the table always has 0x2800 entries | Port: TPW_MOD_HOOK large_crowds: the entries in use, 0x2800 or, in an offline park with the mod on, kThingArrayLarge; set by CWorld::InitThingHeap | Why: tpw-mods large-crowds: 10,000 visitors and the rest of a park do not fit in the original's table
constexpr int32_t kThingArrayOriginal = 0x2800;
constexpr int32_t kThingArrayLarge = 0x8000;
inline int32_t gThingTableLimit = kThingArrayOriginal;

namespace tpw {

// Whether the park in play has the larger table.
inline bool LargeThingTable() { return gThingTableLimit > kThingArrayOriginal; }

// The things in the park from which the mods make no more of them (visitors, staff past the original's caps): the last 2,048
// entries stay free for what the player builds and hires. CWorld::AddThingToThingList answers entry 0 when the table is
// full, and the thing made there breaks the world's list.
constexpr int32_t kThingReserve = 0x800;
inline int32_t ThingsBeforeReserve() { return gThingTableLimit - kThingReserve; }

}  // namespace tpw

