// SideshowEnjoyment.h: the friendlier-sideshows mod's switch (TPW_MOD_HOOK sideshow_enjoyment) and its sums.
// The original treats a sideshow as a ride: its excitement level (20 to 100, from the chance and the prize) is matched with
// what the visitor likes on rides, at the choice, at the queue and after a win, and a loss takes the medium amount of
// happiness (15). With the mod a sideshow is a game of chance: taking part is fun by itself, a better chance and a better
// prize make it more so, and a loss is a small one. Every number is a whole number and comes from the sideshow's own chance,
// prize and price, so nothing here draws a random number or keeps anything of its own in the park.
#pragma once


#include <cstdint>

// TPW_PORT_FIX mods gModSideshowEnjoyment | Mac: no such flag | Port: TPW_MOD_HOOK sideshow_enjoyment, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, visitors judge a sideshow as a game and not as a ride (src/game/people/Person.cpp) | Why: tpw-mods friendlier-sideshows, contributed by CornyDonkeh
inline bool gModSideshowEnjoyment = false;

namespace tpw {

constexpr int32_t kSideshowTakingPart = 3;   // the happiness any game gives, won or lost
constexpr int32_t kSideshowRisk = 3;         // what a prize worth more than the price adds, times the chance to lose: 2 at most
constexpr int32_t kSideshowLoss = 6;         // the happiness a loss takes (the original's medium amount is 15)

// The excitement level as the pull of a game: 0 to 100.
constexpr int32_t SideshowPull(int32_t level) { return level < 0 ? 0 : level > 100 ? 100 : level; }

// The losses in 100 games: the game's draw is won when the chance is not below rand() % 100.
constexpr int32_t SideshowLosses(int32_t chance) { return chance >= 99 ? 0 : chance < 0 ? 100 : 99 - chance; }

// The happiness a game gives, won or lost: 3, up to 2 more for a risk worth taking and up to 4 more for its excitement level.
constexpr int32_t SideshowFun(int32_t level, int32_t chance, uint32_t prize, uint32_t price) {
    const int32_t risk = price != 0 && prize > price ? SideshowLosses(chance) * kSideshowRisk / 100 : 0;
    return kSideshowTakingPart + risk + SideshowPull(level) / 25;
}

// What the visitor would pay for a game: up to a quarter more than the original's sum when the prize is worth more than the price.
constexpr uint32_t SideshowWorth(uint32_t value, int32_t chance, uint32_t prize, uint32_t price) {
    if (price == 0 || prize <= price) return value;
    const uint64_t worth = value + static_cast<uint64_t>(value) * static_cast<uint32_t>(SideshowLosses(chance)) / 400;
    return worth > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(worth);
}

}  // namespace tpw

