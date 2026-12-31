// mods.h: the tpw-mods mods compiled into the launcher (the build's mods folder, TPW_MODS_DIR: tpw-mods next to this
// repository, mods/ in tpw-port; platform/mods.cmake). Each mod is a folder of tpw-mods with a mod.json, read at
// configure time into the catalog below, and a function that switches on the hooks it uses. A hook is a small point in
// the game's code, behind TPW_PORT_FIX with a "TPW_MOD_HOOK <name>" comment, that does nothing unless a mod switches it
// on; with every mod off (the default: launcher.ini's mod.<id> key absent or "0") the game is the original. Built only
// with TPW_PORT_FIX: a build without the port's fixes has no mods. launcher/main.cpp switches the mods that are on
// before the game starts.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tpw::mods {

// The editions a mod supports (mod.json's "editions": "US", "European", "Gold").
enum Edition : uint8_t {
    kUs = 1,
    kEuropean = 2,
    kGold = 4,
};

// What the mods that are on switch on, one field a hook (its TPW_MOD_HOOK name). All off: the original game.
struct Hooks {
    bool strikeGate = false;          // strike_gate: CStaffHQ::UpdateMonthly considers strikes in an open park with visitors in it
    bool strikeMessages = false;      // strike_messages: the advisor's "last warning" a week before a strike and "strike over" at its end
    bool staffBridgeWander = false;   // staff_bridge_wander: a staff member's random walk (CPeep::SetRandomDestination) may cross a footbridge
    bool landRoughEdges = false;      // land_rough_edges: the sides of a land purchase may cross rivers, lakes and rocks inside the land, not its outer walls
    bool landFairPrice = false;       // land_fair_price: a land purchase costs the unowned land inside its new fence line, rivers, lakes and rocks free
    bool landThinStrips = false;      // land_thin_strips: a land purchase may be one fence square wide, none beside the land in front of the gate
    bool landUnbought = false;        // land_unbought: land a purchase closes in stays unowned and fenced until bought (LLCC_ReviseHoarding, LLCC_FillInsideOfPark)
    bool ps1Badge = false;            // ps1_badge: the PlayStation rides have the "PS1" tag on the Buy Ride panel (include/RideBadges.h), while "Show Ride Badges" is on
    bool ps1Ground = false;           // ps1_ground: a PlayStation ride's own ground is blended into the park's ground cell by cell (CalculateSkirtVertices)
    bool ps1SaveRepair = false;       // ps1_save_repair: a park's PlayStation rides whose saved doors are not their record's have them moved as it loads (include/Ps1SaveRepair.h)
    bool ps1PickRotation = false;     // ps1_pick_rotation: a PlayStation ride picked from Buy Ride starts half a turn round, its entrance at the bottom like a PC ride's (include/Ps1PickRotation.h)
    bool tpiWorlds = false;           // tpi_worlds: the game's worlds are the original four and the three made from the player's Theme Park Inc copy (include/TpiWorlds.h)
    bool tpiIslands = false;          // tpi_islands: the island screen has a second group of islands for those worlds, and a switch between the groups (include/TpiWorlds.h)
    bool entertainerSecondActs = false;   // entertainer_second_acts: the eight costumes with an unused second act play it at random as well as their first (include/EntertainerSecondActs.h)
    bool ps2Characters = false;       // ps2_characters: the children, staff and entertainers with a converted PS2 model are drawn as that 3D model instead of their sprite, draw only (include/Ps2Characters.h)
    bool unlimitedStaff = false;      // unlimited_staff: a job's candidates go on being offered past its cap of staff in the park (include/StaffHiring.h)
    bool quickFireStaff = false;      // quick_fire_staff: each row of the All Staff panel has a boot that fires its worker at once (include/QuickFireStaff.h)
    bool admissionGuide = false;      // admission_guide: the park gate's ticket panel shows what visitors think of each ticket price (include/AdmissionGuide.h)
    bool guestInspector = false;      // guest_inspector: a click on a visitor with Control held pins the visitor's figures to the right side of the screen (include/GuestInspector.h)
    bool cheatMenu = false;           // cheat_menu: F10 opens a panel for the game's cheats, with a button for each that does something (include/CheatMenu.h)
    bool patrolManager = false;       // patrol_manager: a list of the staff and their numbered patrol zones on the park map (include/PatrolManager.h)
};

// A compiled-in mod, as its mod.json describes it.
struct Mod {
    std::string id;        // its folder's name and launcher.ini's mod.<id> key: enable-strikes
    std::string name;      // Enable strikes
    std::string version;   // 1.0.0
    std::string author;
    std::string license;
    std::string text;      // what it does, for the player
    uint8_t editions = 0;  // Edition bits
    std::vector<std::string> conflicts;   // ids of mods it cannot be on with
    bool changesSaves = false;            // a saved game made with it on differs from the original's
    std::vector<std::string> hooks;       // the TPW_MOD_HOOK names it switches on
    void (*switchOn)(Hooks& hooks) = nullptr;   // its own code: sets the fields of its hooks
    std::string content;   // its content's folder in the data folder's assets (mod.json's "content", optional): ps1, tpi.
                           // The launcher lays it over the game folder (platform/content_overlay.h) with the mod on,
                           // and keeps the mod locked until the folder holds it
    std::string category;  // the Mods box's group it is in (mod.json's "category", Gameplay without one): Bonus Content,
                           // Gameplay (mods.cmake's TPW_MOD_CATEGORIES)
    std::string summary;   // one short line for its row (mod.json's "summary", optional; empty: the box uses the text's
                           // first sentence)
};

// The mods of this build, in their folders' order (mods.cmake's TPW_MODS); empty when the build found no mods folder.
// Generated at configure time (mods_catalog.cpp in the build folder, from platform/mods.cmake).
const std::vector<Mod>& Catalog();

// launcher.ini's key of a mod: "1" on, absent or "0" off.
inline std::string Key(const Mod& mod) { return "mod." + mod.id; }

// Puts `hooks` into the game (the hooks' flags, include/ThingReceivers.h's gModStrikeGate, gModStrikeMessages,
// gModStaffBridgeWander, gModLandRoughEdges, gModLandFairPrice, gModLandThinStrips, gModLandUnbought and gModPs1Ground,
// include/RideBadges.h's gModPs1Badge, include/Ps1SaveRepair.h's gModPs1SaveRepair
// include/Ps1PickRotation.h's gModPs1PickRotation and
// include/TpiWorlds.h's gModTpiWorlds and gModTpiIslands, include/EntertainerSecondActs.h's gModEntertainerSecondActs,
// include/StaffHiring.h's gModUnlimitedStaff, include/QuickFireStaff.h's gModQuickFireStaff,
// include/AdmissionGuide.h's gModAdmissionGuide, include/GuestInspector.h's gModGuestInspector,
// include/CheatMenu.h's gModCheatMenu and
// include/PatrolManager.h's gModPatrolManager). Before the game starts, once; never called, the game's hooks stay off.
void Apply(const Hooks& hooks);

}  // namespace tpw::mods
