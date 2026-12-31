// PatrolManager.h: the patrol-manager mod's switch (TPW_MOD_HOOK patrol_manager). Its code is src/game/ui/PatrolManager.cpp;
// the park map (src/game/ui/ui_2dmap.cpp) tells it of its opening, its messages, its closing and its drawing.
#pragma once


#include <cstdint>

class CUI2DMap;
class InterfaceWindow;
namespace bfl::draw {
class CDraw;
}

// TPW_PORT_FIX mods gModPatrolManager | Mac: no such flag | Port: TPW_MOD_HOOK patrol_manager, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, the park map has a "Patrol manager" button (CUI2DMap::CreateMapPanel) that opens a list of the staff and their numbered patrol zones, drawn on the map | Why: tpw-mods patrol-manager, contributed by CornyDonkeh
inline bool gModPatrolManager = false;

// The map panel was made, or is going.
void PatrolManagerOpen(InterfaceWindow* panel);
void PatrolManagerClose(InterfaceWindow* panel);
// Whether the list is open. The map then shows the numbered zones in place of the original's frames.
bool PatrolManagerShown();
// A message of the map panel, or of the window its picture is in: true when it was the list's, and then the caller does
// nothing more with it. `pixels` is the map's screen pixels per pixel of its picture at zoom 1.
bool PatrolManagerPanel(InterfaceWindow* panel, int32_t message, int32_t a, int32_t b);
bool PatrolManagerMap(CUI2DMap* map, InterfaceWindow* window, int32_t message, int32_t a, int32_t b, float pixels);
// Draws the zones on the map's picture.
void PatrolManagerDraw(CUI2DMap* map, bfl::draw::CDraw& draw);

