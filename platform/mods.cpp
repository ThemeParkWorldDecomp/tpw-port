// mods.cpp: the hooks the mods that are on switch on, put into the game (mods.h).
#include "mods.h"

#include "AdmissionGuide.h"
#include "CheatMenu.h"
#include "EntertainerSecondActs.h"
#include "GuestInspector.h"
#include "LargeCrowds.h"
#include "PatrolManager.h"
#include "Ps1PickRotation.h"
#include "Ps1SaveRepair.h"
#include "Ps2Characters.h"
#include "QuickFireStaff.h"
#include "RideBadges.h"
#include "SavedCapacities.h"
#include "ServiceCounter.h"
#include "SideshowEnjoyment.h"
#include "StaffHiring.h"
#include "ThingReceivers.h"
#include "TpiWorlds.h"

namespace tpw::mods {

void Apply(const Hooks& hooks) {
    gModStrikeGate = hooks.strikeGate;
    gModStrikeMessages = hooks.strikeMessages;
    gModStaffBridgeWander = hooks.staffBridgeWander;
    gModLandRoughEdges = hooks.landRoughEdges;
    gModLandFairPrice = hooks.landFairPrice;
    gModLandThinStrips = hooks.landThinStrips;
    gModLandUnbought = hooks.landUnbought;
    gModPs1Badge = hooks.ps1Badge;
    gModPs1Ground = hooks.ps1Ground;
    gModPs1SaveRepair = hooks.ps1SaveRepair;
    gModPs1PickRotation = hooks.ps1PickRotation;
    gModTpiWorlds = hooks.tpiWorlds;
    gModTpiIslands = hooks.tpiIslands;
    gModEntertainerSecondActs = hooks.entertainerSecondActs;
    gModPs2Characters = hooks.ps2Characters;
    gModUnlimitedStaff = hooks.unlimitedStaff;
    gModQuickFireStaff = hooks.quickFireStaff;
    gModAdmissionGuide = hooks.admissionGuide;
    gModGuestInspector = hooks.guestInspector;
    gModCheatMenu = hooks.cheatMenu;
    gModPatrolManager = hooks.patrolManager;
    gModSideshowEnjoyment = hooks.sideshowEnjoyment;
    gModLargeCrowds = hooks.largeCrowds;
    gModRefreshSavedCapacities = hooks.refreshSavedCapacities;
    gModLiveServiceCounter = hooks.liveServiceCounter;
}

}  // namespace tpw::mods
