// StaffHiring.h: the unlimited-staff mod's switch (TPW_MOD_HOOK unlimited_staff) and the point where the caps come back.
// The original stops offering candidates for a job once the park has its cap of them (CStaffDB::CountStaffTypes, the
// balance's StaffPoolInfo.Max...InPark). What limits the staff with the caps gone, from the code: the hire panel offers at
// most the 32 candidate records of CStaffDB, and that stays; the counts per job are 32 bit; the scripts' table and the
// staff list grow; the sprites a map cell draws are bounded (HLSprite.cpp). One table does not grow: the world's things
// (gThingArray, include/World.h), which staff share with the visitors and the objects. CWorld::AddThingToThingList
// answers entry 0 when it is full, and the thing made there breaks the world's list. So the mod lifts the caps only while
// the park holds fewer than tpw::ThingsBeforeReserve() things (include/ThingTable.h): the last 2,048 entries stay free for
// visitors (the original stops at 1500) and objects.
#pragma once


#include "ThingTable.h"

// TPW_PORT_FIX mods gModUnlimitedStaff | Mac: no such flag | Port: TPW_MOD_HOOK unlimited_staff, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, a job's candidates go on being offered past its cap (CStaffDB::CountStaffTypes) | Why: tpw-mods unlimited-staff, contributed by CornyDonkeh
inline bool gModUnlimitedStaff = false;

