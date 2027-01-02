#pragma once
#include "ThingTable.h"
#include "tb_starfield.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// TPW_PORT_FIX mods kSpriteStorage | Mac: 2,048 sprites a picture, listed one by one | Port: TPW_MOD_HOOK large_crowds: room for a sprite of every thing in the large table, sorted in one go; the original's 2,048 in every other park | Why: tpw-mods large-crowds: 10,000 visitors can be in view at once
// The picture of a large crowd (tpw-mods large-crowds, platform/mods.h): a park of 10,000 visitors can show more people at once
// than the original's 2,048 sprites a picture. The sprite manager's tables have room for kSpriteStorage in the port; how many
// of them a picture takes is the original's 2,048 unless the park has the large table of things (include/ThingTable.h), so with
// the mod off, and in the online game, the picture is the original's.

namespace tpw {

// What one picture may hold: with the large table a sprite for every thing it can hold.
constexpr int32_t kSpriteStorage = kThingArrayLarge;
constexpr int32_t kOriginalSprites = 0x800;

inline int32_t SpriteLimit() { return LargeThingTable() ? kSpriteStorage : kOriginalSprites; }

// A primitive's corners are numbered in 16 bits. A polygon adds at most kPolygonCorners of them, so a primitive with more than
// this is drawn and the next one begun before a sprite is added to it.
constexpr int32_t kPolygonCorners = 16;
constexpr int32_t kLastFullPrimitive = 0x10000 - kPolygonCorners;
inline bool PrimitiveIsFull(int32_t corners) { return LargeThingTable() && corners > kLastFullPrimitive; }

// Puts a sprite into its kind's list as CSpriteManager::RenderSprites does: before the first one that is not farther away.
inline void InsertByDepth(SSpriteGroup& group, SSpriteGameData* sprite) {
    SSpriteGameData* before = nullptr;
    SSpriteGameData* after = group.mFirst;
    while (after != nullptr && sprite->mDepth < after->mDepth) {
        before = after;
        after = after->mNext;
    }
    sprite->mNext = after;
    if (before != nullptr) before->mNext = sprite;
    else group.mFirst = sprite;
}

// The same list in one go, for the thousands of sprites of a large crowd. The caller put each new sprite at the front of the
// list, so the last added is first; the order that InsertByDepth gives is the farthest first and, of equally far ones, the last
// added first, which is a stable sort of it. A depth that is not a number compares false both ways and has no place in a sort:
// a list with one is made by InsertByDepth, in the order the sprites were added.
inline void SortByDepth(SSpriteGroup& group, std::vector<SSpriteGameData*>& work) {
    work.clear();
    bool numbers = true;
    for (SSpriteGameData* sprite = group.mFirst; sprite != nullptr; sprite = sprite->mNext) {
        numbers = numbers && !std::isnan(sprite->mDepth);
        work.push_back(sprite);
    }
    group.mFirst = nullptr;
    if (!numbers) {
        for (size_t i = work.size(); i-- > 0;) InsertByDepth(group, work[i]);
        return;
    }
    std::stable_sort(work.begin(), work.end(),
                     [](const SSpriteGameData* a, const SSpriteGameData* b) { return a->mDepth > b->mDepth; });
    for (size_t i = work.size(); i-- > 0;) {
        work[i]->mNext = group.mFirst;
        group.mFirst = work[i];
    }
}

}  // namespace tpw
