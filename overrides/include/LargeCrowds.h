// LargeCrowds.h: the large-crowds mod's switch (TPW_MOD_HOOK large_crowds) and the point where it stops visitors coming.
// The original lets nobody more in at 1,500 visitors (CArrival::HowManyPeople). With the mod on an offline park takes
// kLargeCrowdsVisitors. What had to grow for that: the world's table of things (include/ThingTable.h, which visitors share
// with the staff, the rides, the shops and the other objects) and the lists of sprites of a frame and of a map section
// (src/engine/SpriteManager.cpp, src/game/HLSprite.cpp). The script table and the people's lists grow by themselves, and the
// counts are 32 bit. Visitors also stop coming when the table of things is down to its reserve, so that the player can
// always build and hire.
#pragma once


#include "FS_Online.h"
#include "ThingReceivers.h"
#include "ThingTable.h"
#include "World.h"
#include <algorithm>
#include <cstdint>

// TPW_PORT_FIX mods gModLargeCrowds | Mac: no such flag | Port: TPW_MOD_HOOK large_crowds, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, visitors go on coming past the original's 1,500 | Why: tpw-mods large-crowds, contributed by CornyDonkeh
inline bool gModLargeCrowds = false;

namespace tpw {

// Whether a park made or loaded now gets the larger table (CWorld::InitThingHeap): the mod is on and the game is not the online
// one. (The game's type is read without making it: one that was not made yet is an offline one.)
inline bool LargeThingTableWanted() {
    return gModLargeCrowds &&
           !(gLoansGameTypeGuard != 0 && reinterpret_cast<const CGameType*>(gLoansGameTypeStorage)->mType == kGameTypeOnline);
}

// Whether the mod's limit counts in the park in play: the online game keeps the original's table and its own limit (500).
inline bool LargeCrowdsInPlay() { return gModLargeCrowds && LargeThingTable(); }

// The reserved ride number a saved park carries when it has a thing past the original's table (CSaveLoad::Save). A park's ride
// record (0x20 bytes, ride n is bit (n - 1) & 7 of byte (n - 1) >> 3) names the rides the park needs, and a game that has not
// got one of them refuses the park and keeps it, every port since 0.4.0 included. No ride has this number (the PlayStation
// rides have 201 to 208), so only a game with the larger table, which takes the mark off as it loads, opens such a park.
constexpr int kLargeCrowdsRideNumber = 209;
constexpr int kLargeCrowdsMarkByte = (kLargeCrowdsRideNumber - 1) >> 3;
constexpr unsigned kLargeCrowdsMarkBit = 1u << ((kLargeCrowdsRideNumber - 1) & 7);

// Whether the park in play has a thing the original's table has no room for.
inline bool ThingsPastOriginalTable() {
    if (!LargeThingTable()) return false;
    for (const CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed)
        if (entry->mF04[0] >= static_cast<uint32_t>(kThingArrayOriginal)) return true;
    return false;
}

// The visitors an offline park takes with the mod on.
constexpr int32_t kLargeCrowdsVisitors = 10000;

// The visitors there is room for. Every visitor the park has counts, one still on the way from the bus to the gates or back
// too, so the park never has more than kLargeCrowdsVisitors.
inline int32_t LargeCrowdsRoom() {
    int32_t things = 0, visitors = 0;
    for (const CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        ++things;
        const CThing* const thing = static_cast<const CThing*>(entry->mThing);
        if (thing != nullptr && thing->mKind == 1 && thing->mDead == 0) ++visitors;
    }
    return std::max(0, std::min(kLargeCrowdsVisitors - visitors, ThingsBeforeReserve() - things));
}

}  // namespace tpw

