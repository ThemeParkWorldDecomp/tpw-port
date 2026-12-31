// guest_panel.h: the guest-inspector mod's panel (include/GuestInspector.h), drawn by platform/guest_panel.cpp. Only with
// the port's fixes.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tpw {

// The panel over the frame about to be presented, under the cursor; nothing without a pinned visitor.
void DrawGuestPanel();
// Where the panel goes on a picture of wide x high pixels: at the right, under the golden tickets and keys, and above the
// adviser and first person's exit button. `scale` is the panel's own.
struct GuestPanelPlace {
    float scale = 1.0f;
    int32_t left = 0, top = 0, wide = 0, high = 0;
};
GuestPanelPlace PlaceGuestPanel(int32_t wide, int32_t high);
// Its picture, 310 x 286 pixels times `scale`, as rows of red, green, blue and alpha from the top.
std::vector<uint8_t> PaintGuestPanel(const std::vector<std::string>& lines, float scale);

}  // namespace tpw
