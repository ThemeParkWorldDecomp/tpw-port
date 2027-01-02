// ServiceCounter.h: the live-service-counter mod's switch (TPW_MOD_HOOK live_service_counter). Its code is
// src/game/ui/ServiceCounter.cpp; the status panels of toilets, shops and sideshows (src/game/ui/ui_bogStatus.cpp,
// ui_shopStatus.cpp and ui_showStatus.cpp) call it.
#pragma once


#include <cstdint>

class CObject;
class InterfaceWindow;

// TPW_PORT_FIX mods gModLiveServiceCounter | Mac: no such flag | Port: TPW_MOD_HOOK live_service_counter, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, the customers' row of the status panels of toilets, shops and sideshows shows how many visitors are being served now, of how many can be (BogStatusPanel, ShopStatusPanel and ShowStatusPanel::UpdateStatusWindow) | Why: tpw-mods live-service-counter, contributed by CornyDonkeh
inline bool gModLiveServiceCounter = false;

// The visitors a toilet, shop or sideshow is serving now (the queue is not counted), and how many it can serve at once.
struct ServiceUse {
    int32_t serving, capacity;
};
ServiceUse ServiceUseOf(const CObject& object);

// Puts the count on the panel's customers row: "Using now" in the window `label`, "serving/capacity" in the window
// `figure`. In the online game the row stays the original's.
void ShowServiceCounter(InterfaceWindow* panel, int32_t label, int32_t figure, const CObject& object);

