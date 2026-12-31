// CheatMenu.h: the cheat-menu mod's switch (TPW_MOD_HOOK cheat_menu). Its code is src/game/ui/CheatMenu.cpp; the game
// window's and the panels' message functions (src/game/ui/ui_main.cpp) pass it the keys and the clicks.
#pragma once


#include <cstdint>

// TPW_PORT_FIX mods gModCheatMenu | Mac: no such flag | Port: TPW_MOD_HOOK cheat_menu, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, F10 opens a panel for the game's cheats, with a button for each that does something (Engine_GameWinMsg, UIMain_DefaultPanelMsg), not in online parks | Why: tpw-mods cheat-menu, contributed by CornyDonkeh
inline bool gModCheatMenu = false;

// A message of the game window (Engine_GameWinMsg) or of a panel (UIMain_DefaultPanelMsg): true when it was the menu's,
// and then the caller does nothing more with it. F10 opens and closes the menu. While a cheat waits for its place in the
// park, a click runs it there, and Escape or the right button drops it.
bool CheatMenuInput(int32_t message, int32_t a, int32_t b);

