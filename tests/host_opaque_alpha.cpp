// host_opaque_alpha.cpp: the alpha test of the cut-out textures (the port's fix opaquealpha, include/PortOpaqueAlpha.h). The real
// COpenGLDrawPrimitive::SetBlendingMode (src/engine/DrawPrimitiveOpenGL.cpp) chooses the test; made-up cards then put alphas to it:
// one that calculates exactly, one whose filtered alpha falls a hair short of 1.0, and ones that compare 8-bit values, rounded or
// cut off. With the port's fixes an opaque texel is drawn on every one of them, and no other step of alpha a texture page holds
// (16 of them, GL_RGBA4) is on any; without them, and with the switch off, the original's reference of 1.0 is sent. No OpenGL, no game files.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "platform/opengl.h"
#include "tb_drawprimitive.h"
#include "tb_printf_opengl.h"
#include "tb_resource_display.h"
#ifdef TPW_TEST_PORT_FIX
#include "PortOpaqueAlpha.h"
#endif

CDisplay gei_Display;
CDisplay::CDisplay() {}
// The rest of the draw primitive, which this test does not run.
CDrawPrimitive::CDrawPrimitive() {}
CDrawPrimitive::~CDrawPrimitive() {}
COpenGLDrawPrimitive::COpenGLDrawPrimitive() {}
COpenGLDrawPrimitive::~COpenGLDrawPrimitive() {}
int32_t COpenGLDrawPrimitive::Init() { return 1; }
int32_t COpenGLDrawPrimitive::SetTexture(int32_t, void*) { return 1; }
int32_t COpenGLDrawPrimitive::Execute(SPrimitive*) { return 1; }
int32_t COpenGLDrawPrimitive::ExecuteShadow(SPrimitive*) { return 1; }
int32_t COpenGLDrawPrimitive::SetFogParameters(float, float, uint32_t) { return 1; }
int32_t COpenGLDrawPrimitive::BeginDraw() { return 1; }
int32_t COpenGLDrawPrimitive::EndDraw() { return 1; }
int32_t COpenGLDrawPrimitive::DrawTestPoly() { return 1; }
int32_t COpenGLDrawPrimitive::DrawFilledBox(float, float, float, float, int32_t, CTextureBase*) { return 1; }
int32_t COpenGLDrawPrimitive::DrawEdgeBox() { return 1; }
int32_t COpenGLDrawPrimitive::DrawPoly(XZType*, int32_t, int32_t, float) { return 1; }
int32_t COpenGLDrawPrimitive::DrawProfileBox() { return 0; }
float COpenGLDrawPrimitive::GetPixelFillRate() { return 0.0f; }
int32_t COpenGLDrawPrimitive::DrawWiredframedBoundingBox(SVertex*, int32_t, int32_t) { return 1; }
int32_t COpenGLDrawPrimitive::GetPixel(int32_t, int32_t, uint32_t*) { return 1; }
int32_t COpenGLDrawPrimitive::DrawDetectPoly(float, int32_t, int32_t, float, float, float, float) { return 1; }

namespace {
int gChecks = 0, gFailures = 0;
void Check(bool ok, const char* what) {
    ++gChecks;
    if (!ok) { ++gFailures; std::printf("FAIL %s\n", what); }
}
bool gTest = false;
GLenum gFunc = 0;
float gRef = -1.0f;

enum class Card { Exact, Short, Rounds8, Cuts8 };
// Whether the card draws a pixel whose filtered alpha should be `alpha`, with the test last sent.
bool Draws(Card card, float alpha) {
    if (!gTest) return true;
    float ref = gRef;
    if (card == Card::Short) alpha *= 0.9999f;
    if (card == Card::Rounds8) alpha = static_cast<float>(static_cast<int>(alpha * 255.0f + 0.5f));
    if (card == Card::Cuts8) alpha = static_cast<float>(static_cast<int>(alpha * 0.9999f * 255.0f)) / 255.0f;
    if (card == Card::Rounds8) ref = static_cast<float>(static_cast<int>(ref * 255.0f + 0.5f));
    return gFunc == GL_GEQUAL ? alpha >= ref : alpha > ref;
}

constexpr int32_t kCutOut = 0x600;       // the alpha test, at least 1.0
constexpr int32_t kSeeThrough = 0x400;   // the alpha test, more than 0
}  // namespace

extern "C" {
void glEnable(GLenum cap) { if (cap == GL_ALPHA_TEST) gTest = true; }
void glDisable(GLenum cap) { if (cap == GL_ALPHA_TEST) gTest = false; }
void glAlphaFunc(GLenum func, GLfloat ref) { gFunc = func; gRef = ref; }
void glDepthMask(uint8_t) {}
void glBlendFunc(GLenum, GLenum) {}
void glHint(GLenum, GLenum) {}
GLenum glGetError() { return 0; }
}

int main() {
    COpenGLDrawPrimitive draw;
    std::memset(draw.mFields, 0, sizeof draw.mFields);
    std::memset(static_cast<void*>(&gei_Display), 0, sizeof gei_Display);
    draw.SetBlendingMode(kSeeThrough);
    Check(gTest && gFunc == 0, "the alpha test's function is sent only when the mode's changes");
    draw.SetBlendingMode(kCutOut);
    Check(gTest && gFunc == GL_GEQUAL && gRef == 1.0f, "the original's test: at least 1.0");
    Check(Draws(Card::Exact, 1.0f) && !Draws(Card::Exact, 254.0f / 255.0f), "the original's test on an exact card");
    Check(!Draws(Card::Short, 1.0f), "the original's test leaves an opaque texel out on a card that falls short");
#ifdef TPW_TEST_PORT_FIX
    tpw::opaquealpha::enabled = true;
    draw.SetBlendingMode(kSeeThrough);
    Check(gFunc == GL_GREATER && gRef == 0.0f, "a see-through texture's test: more than 0");
    draw.SetBlendingMode(kCutOut);
    Check(gTest && gFunc == GL_GEQUAL, "the port's test is on");
    for (Card card : {Card::Exact, Card::Short, Card::Rounds8, Card::Cuts8})
        Check(Draws(card, 1.0f), "an opaque texel is drawn on every card");
    bool same = true;
    for (int alpha = 0; alpha < 15; ++alpha)
        for (Card card : {Card::Exact, Card::Short, Card::Rounds8, Card::Cuts8})
            same = same && !Draws(card, static_cast<float>(alpha) / 15.0f);
    Check(same, "every other step of a page's alpha is left out, as in the original");
#endif
    std::printf("host_opaque_alpha: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
