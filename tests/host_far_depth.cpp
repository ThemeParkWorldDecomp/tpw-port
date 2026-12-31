// host_far_depth.cpp: the shadows that lie on the park's ground, seen from the original's zoom limit (130) out to the limit of "Zoom
// out further" (800) (the port's fix fardepth, include/PortFarDepth.h). The engine's own math does all of it: CMatrix::
// AdjustProjection and CDisplay::ZSetup make the projection and the depth curve, PreprocessMatrices the final matrix, and
// CMatrixPowerPC::Transform and Project put the corners of ground cells and of shadows on the screen, 0.25 over them (the
// original's distance with fog) or 0.6 (without). What is left to the card is done here: the divide, the depth between the
// corners, and a 24-bit depth buffer. With the port's fixes a shadow is ahead of the ground at every sample of every zoom, and at
// zoom 130, or with none of the port's farther views on, every depth is the original's to the last bit. Without them the test
// shows the fault: at 800 the ground is ahead of part of the shadows. No game data.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>

#include "MatrixPowerPC.h"
#include "tb_matrix.h"
#include "tb_resource_display.h"
#include "tb_resource_system.h"
#ifdef TPW_TEST_PORT_FIX
#include "PortFarDepth.h"
#endif

CDisplay gei_Display;
CDisplay::CDisplay() {}
CSystem gei_System;
CSystem::CSystem() {}
void DebugStr(const unsigned char*) {}

namespace {
int gChecks = 0, gFailures = 0;
void Check(bool ok, const char* what) {
    ++gChecks;
    if (!ok) { ++gFailures; std::printf("FAIL %s\n", what); }
}

// The zoom and the park view's far plane there.
struct View { float zoom, farPlane; };
constexpr View kViews[] = {{130, 204}, {200, 281}, {300, 399}, {500, 631}, {800, 980}};
constexpr double kPi = 3.14159265358979;
constexpr double kSteps = 16777215.0;   // a 24-bit depth buffer's

struct Vertex { float v[4]; };
using Point = double[3];

// The camera `zoom` from the middle of the park, looking down at it.
void Look(const View& view, double yaw, double pitch) {
    const double forward[3] = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const double right[3] = {std::cos(yaw), 0.0, -std::sin(yaw)};
    const double up[3] = {forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2],
                          forward[0] * right[1] - forward[1] * right[0]};
    const double middle[3] = {475.0, 0.0, 475.0};
    CMatrix& m = gei_InternalViewMatrix[0];
    m.SetIdentity();
    for (int i = 0; i < 3; ++i) {
        m.m[0][i] = static_cast<float>(right[i]);
        m.m[1][i] = static_cast<float>(up[i]);
        m.m[2][i] = static_cast<float>(forward[i]);
        m.m[3][i] = static_cast<float>(middle[i] - forward[i] * view.zoom);
    }
    gei_ProjectionMatrix.Projection(0.1f, view.farPlane, 90.0f);
    gei_ProjectionMatrix.AdjustProjection(view.farPlane);
    PreprocessMatrices();
}

Vertex Transformed(const Point& p) {
    float in[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
    Vertex out;
    gei_MathUnit->Transform(gei_FinalMatrix, &out, in, sizeof out, sizeof in, 1, 0);
    return out;
}

struct Screen { double x, y, depth; };
Screen ToScreen(const Point& p) {
    Vertex v = Transformed(p);
    gei_MathUnit->Project(&v, sizeof v, 1, 0);
    const float ndc = v.v[2] / v.v[3];
    return {static_cast<double>(v.v[0] / v.v[3]), static_cast<double>(v.v[1] / v.v[3]), (static_cast<double>(ndc) + 1.0) / 2.0};
}

struct Result { long samples = 0, behind = 0; double least = 1e9; };

// Shadows of `lift` over random ground cells: how many depth steps each sample is ahead of the ground at the same place.
Result Shadows(const View& view, double lift) {
    std::mt19937 random(1);
    const auto unit = [&] { return static_cast<double>(random()) / 4294967296.0; };
    Result result;
    for (int turn = 0; turn < 400; ++turn) {
        Look(view, unit() * 2.0 * kPi, 0.6 + 0.6 * unit());
        const double reach = std::min(400.0, view.zoom * 0.5);
        for (int n = 0; n < 50; ++n) {
            const double x = std::floor((475.0 + (unit() - 0.5) * reach) / 5.0) * 5.0;
            const double z = std::floor((475.0 + (unit() - 0.5) * reach) / 5.0) * 5.0;
            const double y = 20.0 * unit();
            const Point cell[3] = {{x, y, z}, {x + 5.0, y, z + 5.0}, {x + 5.0, y, z}};
            const double angle = unit() * 2.0 * kPi, middleX = x + 2.5 + 1.5 * unit(), middleZ = z + 0.5 + unit();
            Screen ground[3], shadow[3];
            for (int i = 0; i < 3; ++i) {
                const Point corner = {middleX + 1.5 * std::cos(angle + i * kPi / 2), y + lift, middleZ + 1.5 * std::sin(angle + i * kPi / 2)};
                ground[i] = ToScreen(cell[i]);
                shadow[i] = ToScreen(corner);
            }
            const Screen &a = ground[0], &b = ground[1], &c = ground[2];
            const double area = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
            for (int s = 0; s < 8; ++s) {
                double u = unit(), v = unit();
                if (u + v > 1.0) { u = 1.0 - u; v = 1.0 - v; }
                const double w = 1.0 - u - v;
                const double px = u * shadow[0].x + v * shadow[1].x + w * shadow[2].x;
                const double py = u * shadow[0].y + v * shadow[1].y + w * shadow[2].y;
                const double ga = ((b.y - c.y) * (px - c.x) + (c.x - b.x) * (py - c.y)) / area;
                const double gb = ((c.y - a.y) * (px - c.x) + (a.x - c.x) * (py - c.y)) / area;
                const double gc = 1.0 - ga - gb;
                if (ga < 0.0 || gb < 0.0 || gc < 0.0) continue;   // beside this triangle of the ground
                const double over = std::rint((u * shadow[0].depth + v * shadow[1].depth + w * shadow[2].depth) * kSteps);
                const double under = std::rint((ga * a.depth + gb * b.depth + gc * c.depth) * kSteps);
                ++result.samples;
                if (over > under) ++result.behind;
                result.least = std::min(result.least, under - over);
            }
        }
    }
    return result;
}

void Report(const char* how, const View& view, double lift, const Result& r) {
    std::printf("%s, zoom %3.0f, %.2f over the ground: %ld of %ld samples behind it, the least ahead by %.0f steps\n", how,
                static_cast<double>(view.zoom), lift, r.behind, r.samples, r.least);
}

#ifdef TPW_TEST_PORT_FIX
void AllOff() {
    gPortFarZoom = false;
    gPortFreeCamera = false;
    gPortDrawDistance = kPortDrawOriginal;
}

// Projects the same vertices with the port's farther zoom off and on, as `type`; answers whether every bit, the sum returned too,
// is the same. `sums` (when given) answers for the sum alone.
bool SameAsOriginal(int32_t type, float moved, bool* sums = nullptr) {
    std::mt19937 random(2);
    Vertex off[256], on[256];
    for (Vertex& v : off) {
        const Point p = {300.0 + random() % 3500 * 0.1, random() % 200 * 0.1, 300.0 + random() % 3500 * 0.1};
        v = Transformed(p);
        v.v[2] -= moved;
    }
    std::memcpy(on, off, sizeof on);
    AllOff();
    const float sumOff = gei_MathUnit->Project(off, sizeof(Vertex), 256, 0);
    gPortFarZoom = true;
    const float sumOn = gei_MathUnit->Project(on, sizeof(Vertex), 256, type);
    AllOff();
    if (sums != nullptr) *sums = std::memcmp(&sumOff, &sumOn, sizeof sumOn) == 0;
    return std::memcmp(off, on, sizeof on) == 0 && std::memcmp(&sumOff, &sumOn, sizeof sumOn) == 0;
}

void Port() {
    char what[160];
    for (const double lift : {0.25, 0.6}) {
        for (const View& view : kViews) {
            gPortFarZoom = true;
            const Result r = Shadows(view, lift);
            AllOff();
            Report("with the fix", view, lift, r);
            std::snprintf(what, sizeof what, "zoom %.0f, %.2f: a shadow is ahead of the ground at every sample", static_cast<double>(view.zoom), lift);
            Check(r.samples > 20000 && r.behind == 0 && r.least >= 1.0, what);
        }
    }
    // Each of the three settings that let a view reach farther turns it on; none, and the original's fault is there.
    const View& far = kViews[4];
    gPortFreeCamera = true;
    Check(Shadows(far, 0.25).behind == 0, "with the Free camera on, a shadow stays ahead of the ground");
    AllOff();
    gPortDrawDistance = kPortDrawFarther;
    Check(Shadows(far, 0.25).behind == 0, "with a farther Draw distance, a shadow stays ahead of the ground");
    AllOff();
    // The original's zoom, and what is not on the projection's line between z and w.
    Look(kViews[0], 0.7, 0.9);
    Check(SameAsOriginal(0, 0.0f), "zoom 130: every depth is the original's to the last bit");
    Look(far, 0.7, 0.9);
    bool sums = false;
    Check(!SameAsOriginal(0, 0.0f, &sums), "zoom 800: the depths are not the original's");
    Check(sums, "zoom 800: the sum that sorts the primitives is the original's");
    Check(SameAsOriginal(tpw::fardepth::kMovedNearer, 0.0003f), "zoom 800: a sprite moved nearer keeps the depth its moved z gives");
    Check(SameAsOriginal(0, 0.02f), "zoom 800: a vertex with a z of its own keeps the original's depth");
    // The park view changes the projection once the final matrix is made, for the next frame: the line is the final matrix's.
    gei_ProjectionMatrix.AdjustProjection(850.0f);
    Check(!SameAsOriginal(0, 0.0f), "zoom 800: the line stays that of the projection the vertices went through");
    // Without perspective (CDisplay::kFlag200) there is no line.
    gei_Display.mFlags |= CDisplay::kFlag200;
    Look(far, 0.7, 0.9);
    Check(SameAsOriginal(0, 0.0f), "without perspective every depth is the original's");
    gei_Display.mFlags &= ~CDisplay::kFlag200;
}
#endif

// The original's depths (the port's with its farther views off).
void Original() {
    for (const double lift : {0.25, 0.6}) {
        for (const View& view : kViews) {
            const Result r = Shadows(view, lift);
            Report("the original's", view, lift, r);
            if (view.zoom <= 300) Check(r.samples > 20000 && r.behind == 0, "up to zoom 300 the original's shadows are ahead of the ground");
            if (view.zoom == 800) Check(r.behind > 0, "at zoom 800 the original's depths put the ground ahead of part of the shadows");
        }
    }
}
}  // namespace

int main() {
    gei_Display.mZ48 = 1.0f;
    gei_Display.mZ4C = 0.003f;
    gei_Display.mZ54 = 0.1f;
    gei_Display.mZ58 = 0.2f;
    gei_Display.mZ5C = 1.0f;
    gei_Display.mF04 = 0.75f;
    Matrix_Init();
    Original();
#ifdef TPW_TEST_PORT_FIX
    Port();
#endif
    Matrix_Close();
    std::printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
