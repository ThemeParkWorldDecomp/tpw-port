// guest_panel.cpp: the guest-inspector mod's panel at the right of the picture (include/GuestInspector.h,
// src/game/ui/GuestInspector.cpp). It is drawn on the copy of the picture that goes to the screen, as the cursor is
// (cursor.cpp), so the game's own picture, and a postcard of it, never carries the panel.
#include "guest_panel.h"
#include "platform.h"

#ifdef TPW_PORT_FIX

#include "gdi_text.h"
#include "GuestInspector.h"
#include "platform/opengl.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace tpw {
namespace {

// The panel at 1024 x 768, in pixels; it grows and shrinks with the picture, down to three quarters.
constexpr int32_t kTextLeft = 12, kFirstLine = 25, kLineStep = 21, kTextSize = 16, kEdge = 3;
constexpr int32_t kLines = 13;   // PinnedGuestLines always gives this many
constexpr int32_t kWide = 310, kHigh = kFirstLine + (kLines - 1) * kLineStep + 9;   // below the last line, its descenders and a margin
constexpr int32_t kFromRight = 16, kFromTop = 145;   // the golden tickets and keys end at 139

struct {
    std::unique_ptr<gdi_text::Font> font;
    int32_t fontSize = 0;
    GLuint texture = 0;
    float scale = 0.0f;
    std::vector<std::string> lines;   // what the texture shows
} gPanel;

}  // namespace

GuestPanelPlace PlaceGuestPanel(int32_t wide, int32_t high) {
    const float whole = std::min(static_cast<float>(wide) / 1024.0f, static_cast<float>(high) / 768.0f);
    GuestPanelPlace place;
    place.scale = std::max(0.75f, whole);
    place.wide = static_cast<int32_t>(std::lround(kWide * place.scale));
    place.high = static_cast<int32_t>(std::lround(kHigh * place.scale));
    // The distances are the interface's, which has no smallest size.
    place.left = wide - static_cast<int32_t>(std::lround(kFromRight * whole)) - place.wide;
    place.top = static_cast<int32_t>(kFromTop * whole);
    return place;
}

std::vector<uint8_t> PaintGuestPanel(const std::vector<std::string>& lines, float scale) {
    const int32_t wide = static_cast<int32_t>(std::lround(kWide * scale)), high = static_cast<int32_t>(std::lround(kHigh * scale));
    const size_t pixels = static_cast<size_t>(wide) * static_cast<size_t>(high);
    std::vector<uint8_t> ink(pixels, 0);
    const int32_t size = std::max(8, static_cast<int32_t>(std::lround(kTextSize * scale)));
    if (gPanel.font == nullptr || gPanel.fontSize != size) {
        gdi_text::Style style;
        style.face = "Arial";
        style.height = size;
        gPanel.font = gdi_text::Font::Create(style);
        gPanel.fontSize = size;
    }
    if (gPanel.font != nullptr) {
        const int32_t left = static_cast<int32_t>(std::lround(kTextLeft * scale));
        const double room = wide - 2 * left;
        for (size_t i = 0; i < lines.size(); ++i) {
            const int32_t length = static_cast<int32_t>(lines[i].size());
            const int32_t base = static_cast<int32_t>(std::lround((kFirstLine + static_cast<int32_t>(i) * kLineStep) * scale));
            const double advance = gPanel.font->Advance(lines[i].c_str(), length);
            // A wide face (the system may have no Arial) is squeezed into the panel.
            const double squeeze = advance > room ? room / advance : 1.0;
            gPanel.font->Draw(ink.data(), wide, high, left, base, squeeze, lines[i].c_str(), length);
        }
    }
    const size_t edge = static_cast<size_t>(std::max(1L, std::lround(kEdge * scale))) * static_cast<size_t>(wide);
    static constexpr uint8_t kPlate[4] = {5, 15, 31, 240}, kTop[4] = {77, 219, 196, 255}, kInk[4] = {255, 255, 255, 255};
    std::vector<uint8_t> rgba(pixels * 4);
    for (size_t i = 0; i < pixels; ++i) std::memcpy(&rgba[i * 4], ink[i] != 0 ? kInk : i < edge ? kTop : kPlate, 4);
    return rgba;
}

void DrawGuestPanel() {
    if (gPinnedGuestLines == nullptr) return;
    const std::vector<std::string> lines = gPinnedGuestLines();
    if (lines.empty()) return;
    CursorPlace place;
    if (!CursorPlacement(place) || place.surfaceWide <= 0 || place.surfaceHigh <= 0) return;
    const GuestPanelPlace panel = PlaceGuestPanel(place.surfaceWide, place.surfaceHigh);
    const float scale = panel.scale;
    const int32_t wide = panel.wide, high = panel.high;
    const float x0 = static_cast<float>(panel.left), y0 = static_cast<float>(panel.top);
    const float x1 = x0 + static_cast<float>(wide), y1 = y0 + static_cast<float>(high);

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, static_cast<double>(place.surfaceWide), static_cast<double>(place.surfaceHigh), 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glViewport(0, 0, place.surfaceWide, place.surfaceHigh);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_LIGHTING);
    glDepthMask(0);
    glEnable(GL_TEXTURE_2D);
    if (gPanel.texture == 0) glGenTextures(1, &gPanel.texture);
    glBindTexture(GL_TEXTURE_2D, gPanel.texture);
    if (gPanel.lines != lines || gPanel.scale != scale) {
        const std::vector<uint8_t> rgba = PaintGuestPanel(lines, scale);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, wide, high, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        gPanel.lines = lines;
        gPanel.scale = scale;
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(x0, y0);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(x1, y0);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(x1, y1);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(x0, y1);
    glEnd();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glPopAttrib();
}

}  // namespace tpw

#endif
