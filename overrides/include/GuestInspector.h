// GuestInspector.h: the guest-inspector mod's switch (TPW_MOD_HOOK guest_inspector). Its code is
// src/game/ui/GuestInspector.cpp; the pointer and the click in the park (src/game/ui/ui_main.cpp) and the camera's frame
// (src/game/TPCamera.cpp) call it, and the window's swap draws its panel (platform/guest_panel.cpp) from
// gPinnedGuestLines, which is set only while a visitor is pinned.
#pragma once


#include <string>
#include <vector>

class CThing;

// TPW_PORT_FIX mods gModGuestInspector | Mac: no such flag | Port: TPW_MOD_HOOK guest_inspector, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, a visitor under the pointer is seen with Control held too (ContextMouse), a click there pins the visitor's figures to the right side of the screen (ContextMouseClick) and the camera follows the visitor (HandleCamera) | Why: tpw-mods guest-inspector, contributed by CornyDonkeh
inline bool gModGuestInspector = false;

// A click on a thing in the park (ContextMouseClick): true when Control was held and the thing is a visitor, and then the
// visitor is pinned, or let go if it was the pinned one. With Shift held as well the camera stays free.
bool GuestInspectorClick(CThing* thing);
// The camera's frame (HandleCamera): looks at the pinned visitor, unless the player is in first person or flies.
void FollowPinnedGuest();
// The panel's lines for the pinned visitor as they are now; none while the main menu, the island screen, a panel or a dialog
// of the game is up, and none once the visitor has left, who is then let go.
std::vector<std::string> PinnedGuestLines();
// PinnedGuestLines while a visitor is pinned.
inline std::vector<std::string> (*gPinnedGuestLines)() = nullptr;

