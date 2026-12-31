// PortOpaqueAlpha.h: the alpha a cut-out texture's texel needs to be drawn (COpenGLDrawPrimitive::SetBlendingMode). The game draws
// its cut-out textures (the river banks, a ride's fur) with the alpha test "at least 1.0". A filtered alpha between texels that are
// all 1.0 is 1.0 on the cards the game was made for, but some come out a little under it (0.9999, or a step or two of 255 where the
// card drops the rest instead of rounding), which fails that test: the bank is then missing in stripes, and what is behind it shows.
// The Vulkan renderer had the same stripes and compares rounded to 8 bits (platform/vulkan/shaders/tpw.frag); OpenGL's own test
// cannot be told to, so it is given a reference a little under 1.0. The texture pages hold 16 steps of alpha, the last two 14 and 15
// of 15 (0.933 and 1.0), so no texel lies between it and 1.0: only the edge of a cut-out moves, by a hundredth of a texel beside a
// clear one and by about a seventh of a texel beside one of 14. Header only and pure, so the host test
// (tests/host_opaque_alpha.cpp) sees what the game runs.
#pragma once


// TPW_PORT_FIX opaquealpha PortOpaqueAlpha | Mac: no such header | Port: a reference of 0.99 for the alpha test of cut-out textures, and the switch the launcher sets | Why: a card whose filtered alpha falls a little short of 1.0 left stripes out of the river banks (an old Linux laptop, reported on Discord)

namespace tpw::opaquealpha {

// Set once by the launcher at the start of a game. The differential tests keep the Mac's reference.
inline bool enabled = false;

inline constexpr float kOpaque = 0.99f;

inline float Reference() { return enabled ? kOpaque : 1.0f; }

}  // namespace tpw::opaquealpha
