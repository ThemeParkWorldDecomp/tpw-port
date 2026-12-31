// PortFarDepth.h: the depth of what the game draws in a view wider than the original's (CMatrixPowerPC::Project). The depth
// curve of the far part of a view is 1 - s + s * (z / w), s being its slope (gei_Display.mZ6C): 7 at zoom 130, the original's
// limit, 22 at 500 and 33 at 800, the limit of "Zoom out further". z and w are each rounded in single precision when a vertex is
// transformed, a few parts in ten million of a number near 700, and the curve multiplies the difference of those two roundings by
// s: a vertex lands up to about 210 steps of a 24-bit depth buffer off its place at zoom 800. A visitor's shadow or a cloud's lies
// 0.25 to 0.6 over the ground, which is some 280 steps at zoom 130 but only 21 to 72 at 800, so there the ground won the depth
// test on some of their triangles, others each time a visitor or the camera moved: shadows blinked and light patches flashed. It
// happens before the card, so OpenGL and Vulkan both showed it, whatever the depth buffer.
// Of a vertex seen through the perspective projection, z says nothing w does not: z = perW * w + offset, exactly, with two numbers
// of the projection. The far part of the curve is then 1 - s + s * perW + s * offset / w, where w's rounding is divided by w
// twice, and a vertex lands within a step of its place at every zoom. Header only and pure, so the host test
// (tests/host_far_depth.cpp) sees what the game runs.
#pragma once


// TPW_PORT_FIX fardepth PortFarDepth | Mac: no such header | Port: the depth of a view wider than the original's, worked out from w alone in double precision and rounded once | Why: at the port's farther zooms the rounding of z and w was larger than the distance between the ground and the shadows on it, so shadows blinked and light patches flashed over the ground (0.7.0, reported on Discord)

#include <cmath>

#include "TPCamera.h"
#include "tb_matrix.h"

namespace tpw::fardepth {

// A sprite's projection type for a quad whose z was moved toward the camera on purpose (SSpriteGameData::CalcRegular). Project
// treats it as 0, the perspective, and leaves its z alone here: the move is no larger than some roundings.
inline constexpr int32_t kMovedNearer = 3;

// The far slope the original's own zooms stay under (6.95 at 130): up to it every depth is the original's to the last bit.
inline constexpr float kOriginalSlope = 8.0f;

// How far a transformed vertex's z may be from the line and still be on it. Roundings leave it within 0.0002 at zoom 800; the
// rain, which gives its own z, is 0.02 off or more and keeps the original's depth.
inline constexpr double kOnLine = 0.002;

// The line z = perW * w + offset of the projection the final matrix was last made with. Kept when it is made (PreprocessMatrices),
// as the park view changes gei_ProjectionMatrix afterwards, for the next frame.
struct Line {
    double perW = 0.0, offset = 0.0;
    bool perspective = false;
};
inline Line gLine;

inline void Keep(const sMatrix& projection) {
    gLine.perspective = projection.m[2][3] != 0.0f && projection.m[3][3] == 0.0f;
    if (!gLine.perspective) return;
    gLine.perW = static_cast<double>(projection.m[2][2]) / static_cast<double>(projection.m[2][3]);
    gLine.offset = static_cast<double>(projection.m[3][2]);
}

// Whether one of the settings that let a view reach farther than the original's is on. All are off in the differential tests.
inline bool FarViews() { return gPortFarZoom || gPortFreeCamera || gPortDrawDistance != kPortDrawOriginal; }

// Whether this view's far depths are worked out from w: such a setting is on, and the view does reach farther.
inline bool Active(float farZ) { return farZ > kOriginalSlope && gLine.perspective && FarViews(); }

// Puts a projected vertex of the curve's far part (v[2] already the original's clip z, `z` its z before) at its exact depth.
inline void Place(float* v, float z, float farW, float farZ) {
    const double w = static_cast<double>(v[3]);
    if (!(std::fabs(static_cast<double>(z) - (gLine.perW * w + gLine.offset)) <= kOnLine)) return;
    const double slope = static_cast<double>(farZ);
    const double depth = static_cast<double>(farW) + slope * gLine.perW + slope * gLine.offset / w;
    v[2] = static_cast<float>(w * (2.0 * depth - 1.0));
}

}  // namespace tpw::fardepth
