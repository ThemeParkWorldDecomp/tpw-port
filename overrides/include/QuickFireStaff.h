// QuickFireStaff.h: the quick-fire-staff mod's switch (TPW_MOD_HOOK quick_fire_staff). Its code is
// src/game/ui/QuickFireStaff.cpp; the All Staff panel (src/game/ui/ui_allStaffPanel.cpp) calls it.
#pragma once


#include <cstdint>

class InterfaceListControl2;
class InterfaceWindow;

// TPW_PORT_FIX mods gModQuickFireStaff | Mac: no such flag | Port: TPW_MOD_HOOK quick_fire_staff, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, each row of the All Staff panel has a boot that fires its worker at once (AllStaffLCPostFormat, AllStaffPanelLCHandler) | Why: tpw-mods quick-fire-staff, contributed by CornyDonkeh
inline bool gModQuickFireStaff = false;

// Gives a new row of the list, already in its place, its boot (AllStaffLCPostFormat).
void AddFireBoot(InterfaceWindow* row);
// A message to the list (AllStaffPanelLCHandler): true when it was a boot's (a click on one, or the help text of one), and
// then it is dealt with and `answer` is its answer.
bool FireBootMessage(InterfaceListControl2* list, int32_t message, int32_t a, int32_t b, int32_t* answer);

