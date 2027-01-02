// First person (the camcorder) over the footbridges and through the tunnels of the TPI mod's worlds, walked as a player walks
// it: the Up or the Down key held in the camera's key table and HandleCamera each frame. The ground is made up here (no game
// data) and there is no window. A bridge each way over a gorge, a tunnel through a hill whose top opens once the land is
// bought, paths laid to their ends or not, the game's own starting fence across them, a queue, the pavement outside the gate.
// With the hook off, in an original world and in a build with the fixes OFF the original's rule stands: no step from a path
// onto a footbridge. Every pair of neighbouring cells is asked too, so the one change is that step, in first person alone.
// In a tunnel the eye also keeps a body's width from the side walls, which stand on the sides of the squares; in an original
// world it goes to the side itself.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ActionRecorder.h"
#include "AdvisorQueue.h"
#include "HFieldTextures.h"
#include "HoardingsBalance.h"
#include "LLCellSystem.h"
#include "LevelSystems.h"
#include "MainBalance.h"
#include "MapCell.h"
#include "TPCamera.h"
#include "TPEngine.h"
#include "TPSettings.h"
#include "UI_Base.h"
#include "World.h"
#include "WorldSavvy.h"
#include "keyboard.h"
#include "m3d2.h"
#include "platform.h"
#include "platform/arena.h"
#include "tb_matrix.h"
#if TPW_HOST_TPI_FP_CROSSINGS_FIXED
#include "TpiFootbridge.h"
#include "TpiTunnelTop.h"
#endif

extern float gGameWindowCentreX, gGameWindowCentreY, gGameWindowHalfWidth, gGameWindowHalfHeight;

static int gChecks = 0, gFailures = 0, gStandIns = 0;
void tpw_stub_called(const char* name, bool, bool first) {
    if (first) std::printf("unexpected stand-in: %s\n", name);
    ++gStandIns;
}

namespace {
constexpr bool kFixed = TPW_HOST_TPI_FP_CROSSINGS_FIXED != 0;
constexpr int kWidth = 60, kHeight = 40;
constexpr int kUp = 9728, kDown = 10240;                  // gKeyEntriesCamera's first two
constexpr int kNorth = 0, kEast = 1, kSouth = 2, kWest = 3;   // -z, +x, +z, -x
constexpr float kQuarter = 1.57079633f;

bool Check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) { ++gFailures; std::printf("FAIL: %s\n", what.c_str()); }
    return ok;
}

CMapCell& Cell(int x, int y) { return gGameWorld->mMapCells[x + y * 128]; }
int Mode(int x, int y) { return static_cast<int>(Cell(x, y).mType); }
bool In(int v, int a, int b) { return v >= a && v <= b; }
std::string At(int x, int y) { return "(" + std::to_string(x) + "," + std::to_string(y) + ")"; }

// A crossing: its cells run from `first` to `last` along x or along y, in the lanes lane0 and lane0 + 1.
struct Crossing {
    const char* name;
    bool alongX;
    int first, last, lane0;
    int X(int along, int lane) const { return alongX ? along : lane; }
    int Y(int along, int lane) const { return alongX ? lane : along; }
    int Up() const { return alongX ? kEast : kSouth; }
    int Down() const { return alongX ? kWest : kNorth; }
};
const Crossing kBridge{"bridge", true, 30, 33, 10}, kBridgeZ{"north-south bridge", false, 10, 13, 44},
    kTunnel{"tunnel", true, 14, 23, 28};
const Crossing* const kAll[] = {&kBridge, &kBridgeZ, &kTunnel};

// What the level gives a cell: its attribute byte (0x80 a walkway, 2 water, 8 the gate's path, 0x10 the pavement outside
// the gate) and whether its quad is hidden (no ground: a hidden cell with no attribute is no-go).
void Level(int x, int y, int& attribute, int& hidden) {
    attribute = hidden = 0;
    if (In(x, 30, 33) && In(y, 6, 15)) { hidden = 1; attribute = In(y, 10, 11) ? 0x80 : y < 10 ? 0 : 2; }
    if (In(x, 40, 49) && In(y, 10, 13)) { hidden = 1; attribute = In(x, 44, 45) ? 0x80 : x < 44 ? 0 : 2; }
    if (In(x, 14, 23) && In(y, 26, 31)) { hidden = 1; attribute = In(y, 28, 29) ? 0x80 : 0; }
    if (In(x, 20, 21) && In(y, 1, 2)) { hidden = 1; attribute = 0x90; }
    if (In(x, 20, 21) && In(y, 3, 4)) attribute = 8;
}

template <typename T> T* Zeroed(size_t count) { return static_cast<T*>(tpw::ArenaAllocZeroed(count * sizeof(T))); }

// A new park on this ground, with the level's own heights and hidden quads each time (the cleared top changes both). The
// top's node covers the hill's six middle columns, twenty units up.
void NewPark(bool bought) {
    const size_t points = size_t(kWidth + 1) * (kHeight + 1), cells = size_t(kWidth) * kHeight;
    static float *live, *original;
    static sHFieldQuad *quads, *saved;
    if (live == nullptr) {
        live = Zeroed<float>(points); original = Zeroed<float>(points);
        quads = Zeroed<sHFieldQuad>(cells); saved = Zeroed<sHFieldQuad>(cells);
        auto* field = Zeroed<sHField>(1); auto* copy = Zeroed<sHField>(1);
        field->mF18[0] = copy->mF18[0] = kWidth; field->mF18[1] = copy->mF18[1] = kHeight;
        field->mF08[2] = field->mF08[3] = copy->mF08[2] = copy->mF08[3] = 10;
        field->mHeights = live; copy->mHeights = original; field->mQuads = quads; copy->mQuads = saved;
        static const char kTop[] = "tpitop 14 26 10 6 16 26 6 6 20 fffffffff fffffffff";
        char* name = Zeroed<char>(sizeof kTop);
        std::memcpy(name, kTop, sizeof kTop);
        auto* node = Zeroed<tag_sNode>(1); node->mName = name;
        auto* root = Zeroed<tag_sNode>(1); root->mFlags = 0x200;   // no meshes: nothing to shade
        auto* header = Zeroed<tag_sM3D2Header>(1);
        header->mHField = field; header->mNodes = node; header->mNodeCount = 1; header->mFlags = 2; header->mF78 = root;
        gHeightfieldHeader = header; gHeightfieldCopy = copy;
        gHeightfieldWidth = kWidth; gHeightfieldHeight = kHeight;
    }
    std::memset(live, 0, points * sizeof *live);
    std::memset(original, 0, points * sizeof *original);
    for (int i = 0; i < 0x4000; ++i) {
        auto& map = gGameWorld->mMapCells[i]; auto& track = gGameWorld->mTrackCells[i];
        std::memset(static_cast<void*>(&map), 0, sizeof map); std::memset(static_cast<void*>(&track), 0, sizeof track);
        map.mCellId = track.mCellId = i + 1; map.mKind = 1; track.mKind = 2;
        const int x = i % 128, y = i / 128;
        int attribute = 1, hidden = 1;
        if (x < kWidth && y < kHeight) {
            Level(x, y, attribute, hidden);
            quads[x + y * kWidth].mF00 = saved[x + y * kWidth].mF00 = hidden;
        }
        map.mStatusFlags = attribute;
    }
    for (int i = 0; i < 0x4000; ++i) gGameWorld->mMapCells[i].Reset(false);
    if (bought) for (int i = 0; i < 0x4000; ++i) gGameWorld->mMapCells[i].mFlags &= uint16_t(~0x40u);
#if TPW_HOST_TPI_FP_CROSSINGS_FIXED
    TpiPrepareTunnelTop();
    TpiRepairTunnelTop();
#endif
}

void World(const char* theme, bool hook) {
#if TPW_HOST_TPI_FP_CROSSINGS_FIXED
    gModTpiWorlds = hook;
    tpw::TpiNoteTheme(theme);
#else
    (void)theme; (void)hook;
#endif
}

void Set(int x, int y, int mode) { Cell(x, y).mType = static_cast<CELL_MODES>(mode); }

// Three path cells before each end of a crossing, in both lanes or in the first alone.
void LayPaths(const Crossing& c, int lanes) {
    for (int lane = c.lane0; lane < c.lane0 + lanes; ++lane)
        for (int k = 1; k <= 3; ++k) {
            Set(c.X(c.first - k, lane), c.Y(c.first - k, lane), 1);
            Set(c.X(c.last + k, lane), c.Y(c.last + k, lane), 1);
        }
}

// The game's own starting fence (LLCC_DrawInitialHoarding), from the corners a level's hoardings file would name.
void DrawFence(const std::vector<std::pair<int, int>>& corners) {
    int i = 1;
    for (const auto& corner : corners) {
        gHoardingsBalance434C.mValues[i++].mInteger = corner.first - 24;    // from the gate's right post
        gHoardingsBalance434C.mValues[i++].mInteger = corner.second - 3;
    }
    gHoardingsBalance434C.mValues[i].mInteger = 0x200;
    gActionRecorder.mRecording = 0;
    LLCC_DrawInitialHoarding();
    gActionRecorder.mRecording = 1;
}

struct Walk {
    int x = 0, y = 0;                     // the cell it ends on
    std::set<std::pair<int, int>> cells;  // every cell it stood on
    bool barred = false;                  // it stood on a no-go or water cell
    float lowest = 1e9f, highest = -1e9f; // the eye's height
    std::vector<std::pair<float, float>> eye;   // where it stood after each frame
    bool Is(int gx, int gy) const { return x == gx && y == gy; }
};

// The camcorder put at (px, pz) with the given yaw, and one key held until it stands still or reaches the goal cell. `below`
// puts it under the tunnel's opened top, as one who walked in at a mouth.
Walk Hold(int key, float px, float pz, float yaw, int goalX = -1, int goalY = -1, bool below = false) {
    gFirstPersonFlags = 2;                       // SetCameraMode(2, 1, ...), without its window
    gCameraPosition[0] = px; gCameraPosition[1] = 0; gCameraPosition[2] = pz;
#if TPW_HOST_TPI_FP_CROSSINGS_FIXED
    tpw::gTpiFirstPersonRoof = !below;           // on the top, as ToggleFirstPersonWalkAround starts it
#else
    (void)below;
#endif
    gCameraF5BF4 = yaw;
    gCameraF5BB4[0] = gCameraF5BB4[1] = gCameraF5BB4[2] = 0;
    gKeyTableCamera->KeyDown(key, 0);
    Walk walk;
    int still = 0;
    for (int frame = 0; frame < 6000 && still < 60; ++frame) {
        for (int i = 0; i < 16; ++i) tpw::FixedClockYield();
        const float x = gCameraPosition[0], z = gCameraPosition[2];
        HandleCamera();
        still = std::fabs(x - gCameraPosition[0]) + std::fabs(z - gCameraPosition[2]) < 0.01f ? still + 1 : 0;
        walk.x = int(gCameraPosition[0] / 10); walk.y = int(gCameraPosition[2] / 10);
        walk.cells.insert({walk.x, walk.y});
        walk.eye.push_back({gCameraPosition[0], gCameraPosition[2]});
        const int mode = Mode(walk.x, walk.y);
        if (mode == 7 || mode == 5 || mode == 2) walk.barred = true;
        walk.lowest = std::fmin(walk.lowest, gCameraViewPoint.y); walk.highest = std::fmax(walk.highest, gCameraViewPoint.y);
        if (walk.Is(goalX, goalY)) break;
    }
    gKeyTableCamera->KeyUp(key, 0);
    return walk;
}

float Yaw(int direction) { return direction == kNorth ? 2 * kQuarter : direction == kEast ? kQuarter : direction == kSouth ? 0.0f : -kQuarter; }
Walk Go(int x, int y, int direction, int goalX = -1, int goalY = -1) {
    return Hold(kUp, x * 10 + 5.0f, y * 10 + 5.0f, Yaw(direction), goalX, goalY);
}

// Both ways along a lane, from the second path cell before one end to the second beyond the other. `crosses` is what is
// expected; a walk that does not cross stops on the path cell at the mouth.
void Along(const Crossing& c, int lane, bool crosses, const std::string& tag, int key = kUp) {
    const float back = key == kUp ? 0.0f : 2 * kQuarter;   // Down: turned round, and walked backwards
    for (const bool up : {true, false}) {
        const int from = up ? c.first - 2 : c.last + 2, to = up ? c.last + 2 : c.first - 2, mouth = up ? c.first - 1 : c.last + 1;
        const Walk w = Hold(key, c.X(from, lane) * 10 + 5.0f, c.Y(from, lane) * 10 + 5.0f, Yaw(up ? c.Up() : c.Down()) + back,
                            c.X(to, lane), c.Y(to, lane));
        const int want = crosses ? to : mouth;
        Check(w.Is(c.X(want, lane), c.Y(want, lane)) && !w.barred,
              tag + ", " + c.name + " lane " + std::to_string(lane) + (up ? " up" : " down") + ": " + (crosses ? "crosses to " : "stops at ") +
                  At(c.X(want, lane), c.Y(want, lane)) + ", ended on " + At(w.x, w.y));
    }
}

// Every step between neighbouring cells of the ground, in one nav mode.
std::vector<int> Steps(int mode) {
    std::vector<int> out;
    for (int y = 1; y < kHeight - 1; ++y) for (int x = 1; x < kWidth - 1; ++x) for (int d = 0; d < 4; ++d)
        out.push_back(MAP_wall_in_way(x, y, d, static_cast<NavMode>(mode)) != 0);
    return out;
}

void Crosses(const char* theme) {
    const std::string world = theme;
    World(theme, true);
    for (const bool bought : {false, true}) {
        const std::string land = world + (bought ? ", land bought" : ", land not bought");
        for (const Crossing* c : kAll) {
            NewPark(bought);
            for (const int lane : {c->lane0, c->lane0 + 1}) Along(*c, lane, true, land + ", grass at both ends");
            for (const int lanes : {1, 2}) {
                NewPark(bought);
                LayPaths(*c, lanes);
                const std::string tag = land + (lanes == 2 ? ", paths" : ", a path in one lane");
                for (const int lane : {c->lane0, c->lane0 + 1}) {
                    Along(*c, lane, true, tag);
                    Along(*c, lane, true, tag + ", walking backwards", kDown);
                }
            }
        }
    }
}

// The sides of a crossing and the corners of its end cells, with paths at both ends.
void Sides(bool bought) {
    const std::string land = bought ? "land bought, " : "land not bought, ";
    for (const Crossing* c : kAll) {
        NewPark(bought);
        LayPaths(*c, 2);
        const auto strip = [&](const Walk& w) {   // it never left the crossing's two lanes between its ends
            for (const auto& cell : w.cells) {
                const int along = c->alongX ? cell.first : cell.second, lane = c->alongX ? cell.second : cell.first;
                if (In(along, c->first, c->last) && !In(lane, c->lane0, c->lane0 + 1)) return false;
            }
            return !w.barred;
        };
        const float middle = (c->lane0 + 1) * 10.0f;   // between the lanes
        const auto from = [&](int key, float along, float lane, float yaw) {
            return Hold(key, c->alongX ? along : lane, c->alongX ? lane : along, yaw, -1, -1, true);
        };
        // Along yaw 0 is +z and a quarter is +x: `toward` turns an angle off the crossing's own direction into a yaw.
        const auto toward = [&](bool up, float off) { return Yaw(up ? c->Up() : c->Down()) + off; };
        for (const bool up : {true, false}) for (const float side : {-1.0f, 1.0f}) {
            const std::string tag = land + c->name + (up ? " up" : " down") + (side < 0 ? " left" : " right");
            const float end = (up ? c->first : c->last + 1) * 10.0f, on = up ? 1.0f : -1.0f;
            // From each cell of the crossing straight at its side.
            for (int k = c->first; k <= c->last; ++k) {
                const Walk w = from(kUp, k * 10 + 5.0f, middle + side * 5, toward(up, side * kQuarter));
                Check(strip(w), tag + ": the side of cell " + std::to_string(k) + " is a wall, ended on " + At(w.x, w.y));
            }
            // At a slant from the path across the corner of the first cell, and off the path at the gorge or the hill beside it.
            for (const float slant : {0.35f, 0.7f, 1.05f}) {
                const Walk in = from(kUp, end - on * 3, middle, toward(up, side * slant));
                bool entered = false;
                for (const auto& cell : in.cells) entered = entered || Mode(cell.first, cell.second) == 0x1e;
                Check(entered && strip(in), tag + ": enters at a slant of " + std::to_string(slant) + " and stays inside, ended on " + At(in.x, in.y));
                const Walk back = from(kDown, end - on * 3, middle, toward(up, side * slant) + 2 * kQuarter);
                Check(strip(back), tag + ": the same backwards, ended on " + At(back.x, back.y));
                const Walk off = from(kUp, end + on * 5, middle, toward(!up, side * slant));
                Check(strip(off), tag + ": out over the end cell's corner, ended on " + At(off.x, off.y));
            }
        }
    }
}

// How near a walk's eye came to the two sides of a crossing, over its cells from `first` on to `last`.
float Nearest(const Crossing& c, const Walk& w, int first, int last) {
    float nearest = 1e9f;
    for (const auto& eye : w.eye) {
        const float along = c.alongX ? eye.first : eye.second, across = c.alongX ? eye.second : eye.first;
        if (along < first * 10.0f || along >= (last + 1) * 10.0f) continue;
        nearest = std::fmin(nearest, std::fmin(across - c.lane0 * 10.0f, (c.lane0 + 2) * 10.0f - across));
    }
    return nearest;
}

// The eye in a crossing whose side walls stand on the sides of its squares. In the mod's two tunnels they do, the door posts
// reach 0.35 in and the Polar walls lean up to 1.8 in at the mouths, and what is nearer than about 0.2 to the eye is not
// drawn: at two units the eye sees every one of those walls. `kept` is what is expected; without it the walk goes to the
// side itself, as the original's does.
constexpr float kSeen = 1.8f + 0.2f;
void Walls(const char* theme, bool bought, bool kept) {
    const std::string land = std::string(theme) + (bought ? ", land bought, " : ", land not bought, ");
    if (kept) World(theme, true);
    for (const Crossing* c : kAll) {
        NewPark(bought);
        const auto from = [&](int key, float along, float across, float yaw, int goal = -1, int lane = 0) {
            return Hold(key, c->alongX ? along : across, c->alongX ? across : along, yaw, goal < 0 ? -1 : c->X(goal, lane), goal < 0 ? -1 : c->Y(goal, lane), true);
        };
        const auto apart = [&](const Walk& w, int first, int last, const std::string& what) {
            const float nearest = Nearest(*c, w, first, last);
            Check(kept ? nearest >= kSeen && nearest < 5.0f : nearest < 0.01f, land + c->name + what + ": the eye came to " + std::to_string(nearest) + " from the side");
        };
        for (const float side : {-1.0f, 1.0f}) {
            const float middle = (c->lane0 + 1) * 10.0f, edge = middle + side * 10;
            const int lane = side < 0 ? c->lane0 : c->lane0 + 1;
            const std::string hand = side < 0 ? ", low side" : ", high side";
            // Straight at the side from the middle of every cell, forwards and backwards.
            for (int k = c->first; k <= c->last; ++k) for (const int key : {kUp, kDown}) {
                const float yaw = (c->alongX ? (side > 0 ? 0.0f : 2 * kQuarter) : side * kQuarter) + (key == kUp ? 0.0f : 2 * kQuarter);
                const Walk w = from(key, k * 10 + 5.0f, middle, yaw);
                apart(w, k, k, hand + (key == kUp ? ", straight at it in cell " : ", backwards at it in cell ") + std::to_string(k));
                // Pressed against it the eye stands still: no shaking.
                float shake = 0;
                for (size_t i = w.eye.size() > 20 ? w.eye.size() - 20 : 0; i + 1 < w.eye.size(); ++i)
                    shake = std::fmax(shake, std::fabs(w.eye[i + 1].first - w.eye[i].first) + std::fabs(w.eye[i + 1].second - w.eye[i].second));
                Check(shake < 0.01f, land + c->name + hand + ": pressed against the side the eye stands still, moved " + std::to_string(shake));
            }
            for (const bool up : {true, false}) {
                const std::string way = hand + (up ? " up" : " down");
                const float start = (up ? c->first : c->last + 1) * 10.0f, on = up ? 1.0f : -1.0f;
                const int far = up ? c->last + 2 : c->first - 2;
                const float yaw = Yaw(up ? c->Up() : c->Down());
                // Slides along the side all the way, pushing into it, and comes out at the far mouth.
                const float turn = side * on * (c->alongX ? -0.3f : 0.3f);
                const Walk slide = from(kUp, start + on * 5, middle + side * 5, yaw + turn, up ? c->last + 1 : c->first - 1, lane);
                const int along = c->alongX ? slide.x : slide.y;
                Check(along == (up ? c->last + 1 : c->first - 1), land + c->name + way + ": slides along the side and out, ended on " + At(slide.x, slide.y));
                apart(slide, c->first, c->last, way + ", sliding along it");
                // In at a mouth close to the edge: through, away from the wall within the first cell, and never with a jump.
                const Walk edgeways = from(kUp, start - on * 15, edge - side * 0.5f, yaw, far, lane);
                Check(edgeways.Is(c->X(far, lane), c->Y(far, lane)), land + c->name + way + ": in along the edge and through, ended on " + At(edgeways.x, edgeways.y));
                const float nearest = Nearest(*c, edgeways, up ? c->first + 1 : c->first, up ? c->last : c->last - 1);
                Check(kept ? nearest >= kSeen : std::fabs(nearest - 0.5f) < 0.01f, land + c->name + way + ": in along the edge, then " + std::to_string(nearest) + " from the side");
                float jump = 0, stride = 0;
                for (size_t i = 0; i + 1 < edgeways.eye.size(); ++i) {
                    const float dx = std::fabs(edgeways.eye[i + 1].first - edgeways.eye[i].first), dz = std::fabs(edgeways.eye[i + 1].second - edgeways.eye[i].second);
                    stride = std::fmax(stride, c->alongX ? dx : dz); jump = std::fmax(jump, c->alongX ? dz : dx);
                }
                Check(jump <= 2.01f * stride, land + c->name + way + ": moved over by at most " + std::to_string(jump) + " in a frame, the walk " + std::to_string(stride));
            }
        }
    }
}

// The tunnel's two levels once its top is open: a path on the top never joins the mouths, and the walk under it is on the floor.
void TunnelTop() {
#if TPW_HOST_TPI_FP_CROSSINGS_FIXED
    NewPark(true);
    LayPaths(kTunnel, 2);
    for (int y = 26; y <= 31; ++y) for (int x = 16; x <= 21; ++x) Set(x, y, 1);   // the whole top paved
    TpiRepairTunnelTop();
    Along(kTunnel, 28, true, "under a paved top");
    Along(kTunnel, 29, true, "under a paved top");
    Walk w = Go(12, 28, kEast, 25, 28);
    Check(w.highest < 6.0f, "the eye stays five over the tunnel's floor, highest " + std::to_string(w.highest));
    for (const int y : {28, 29}) {
        w = Go(18, y, kWest);
        Check(w.Is(16, y) && w.lowest > 24.0f, "a path on the top ends over the west mouth, ended on " + At(w.x, w.y));
        w = Go(18, y, kEast);
        Check(w.Is(21, y) && w.lowest > 24.0f, "and over the east one, ended on " + At(w.x, w.y));
    }
    w = Go(18, 27, kSouth, 18, 31);
    Check(w.Is(18, 31) && w.lowest > 24.0f, "the top's path walks on over the route, ended on " + At(w.x, w.y));
    // On the top the walk goes to the top's own edge: the route's squares are under it, and its walls with them.
    for (const int y : {28, 29}) {
        w = Hold(kUp, 165.0f, y * 10 + 5.0f, Yaw(kWest));
        Check(gCameraPosition[0] < 160.01f, "the top's edge over the west mouth is reached, x " + std::to_string(gCameraPosition[0]));
    }
    for (const int y : {28, 29}) {
        Check(MAP_wall_in_way(16, y, kWest, static_cast<NavMode>(2)) == 1, "no step down from the top's path to a mouth");
        Check(MAP_wall_in_way(15, y, kEast, static_cast<NavMode>(2)) == 1, "nor up from the mouth to the top's path");
    }
#endif
}

// The game's starting fence over the bridge and over the tunnel, and a bare post that nothing raised over a walkway.
void Fence(bool crosses) {
    const std::vector<std::pair<int, int>> overBridge{{24, 3}, {32, 3}, {32, 21}, {10, 21}, {10, 3}, {16, 3}};
    const std::vector<std::pair<int, int>> overTunnel{{24, 3}, {28, 3}, {28, 23}, {18, 23}, {18, 35}, {10, 35}, {10, 3}, {16, 3}};
    for (const bool tunnel : {false, true}) {
        const Crossing& c = tunnel ? kTunnel : kBridge;
        NewPark(false);
        DrawFence(tunnel ? overTunnel : overBridge);
        int posts = 0, owned = 0;
        for (int lane = c.lane0; lane <= c.lane0 + 1; ++lane) for (int k = c.first; k <= c.last; ++k) {
            posts += Cell(c.X(k, lane), c.Y(k, lane)).IsTrack() != 0;
            owned += (Cell(c.X(k, lane), c.Y(k, lane)).mFlags & 0x40) == 0;
        }
        Check(posts >= 2 && owned > 0 && owned < 2 * (c.last - c.first + 1), std::string("the starting fence stands on the ") + c.name + ": " +
              std::to_string(posts) + " cells, " + std::to_string(owned) + " owned");
        for (const int lane : {c.lane0, c.lane0 + 1}) Along(c, lane, true, "the starting fence, grass at both ends");
        LayPaths(c, 2);
        for (const int lane : {c.lane0, c.lane0 + 1}) Along(c, lane, crosses, "the starting fence, paths");
    }
    // A track over the bridge's first cells that is no bridge itself stops first person from grass, and so from a path.
    for (const bool path : {false, true}) {
        NewPark(true);
        if (path) LayPaths(kBridge, 2);
        for (const int lane : {10, 11}) gGameWorld->mTrackCells[30 + lane * 128].mType = static_cast<CELL_MODES>(0xb);
        const Walk w = Go(28, 10, kEast);
        Check(w.Is(29, 10), std::string("a track on the bridge's end stops the walk from ") + (path ? "a path" : "grass") + ", ended on " + At(w.x, w.y));
    }
}

// What no build changes: a queue at the bridge, and the pavement outside the gate.
void Unchanged(const std::string& tag) {
    NewPark(true);
    LayPaths(kBridge, 2);
    Set(29, 10, 3);
    Cell(29, 10).mNeighbours = 0x44;
    Check(MAP_wall_in_way(29, 10, kEast, static_cast<NavMode>(2)) == 1, tag + ": first person does not step from a queue onto a bridge");
    Check(MAP_wall_in_way(30, 10, kWest, static_cast<NavMode>(2)) == 1, tag + ": nor from the bridge onto the queue");
    const Walk w = Go(20, 4, kNorth);
    Check(w.Is(20, 3), tag + ": the gate's path still ends at the pavement outside, ended on " + At(w.x, w.y));
}

// The original's rule: over a footbridge from grass, off it onto a path, never onto it from a path.
void Original(const char* theme, bool hook) {
    const std::string tag = std::string(theme) + (hook ? "" : ", the hook off") + (kFixed ? "" : ", fixes OFF");
    World(theme, hook);
    for (const Crossing* c : kAll) {
        NewPark(false);
        Along(*c, c->lane0, true, tag + ", grass at both ends");
        LayPaths(*c, 2);
        Along(*c, c->lane0, false, tag + ", paths");
        Along(*c, c->lane0 + 1, false, tag + ", paths, backwards", kDown);
        const int middle = (c->first + c->last) / 2;
        const Walk w = Go(c->X(middle, c->lane0), c->Y(middle, c->lane0), c->Up(), c->X(c->last + 2, c->lane0), c->Y(c->last + 2, c->lane0));
        Check(w.Is(c->X(c->last + 2, c->lane0), c->Y(c->last + 2, c->lane0)), tag + ", " + c->name + ": off it onto a path");
    }
    Unchanged(tag);
}

// Every step on the ground, against the original's own answers (an original world): first person differs in the steps from a
// path onto a crossing alone; guests and staff (modes 0 and 1) in the crossings' sides alone, as before this fix.
void EveryStep() {
#if TPW_HOST_TPI_FP_CROSSINGS_FIXED
    static const int dx[4] = {0, 1, 0, -1}, dy[4] = {-1, 0, 1, 0};
    for (const char* theme : {"arabian", "science", "water"}) for (const int mode : {0, 1, 2}) {
        World(theme, true);
        NewPark(false);   // the tunnel's top closed: one level
        for (const Crossing* c : kAll) LayPaths(*c, 2);
        Set(27, 12, 3); Set(28, 12, 3); Set(29, 12, 3); Set(29, 9, 4);
        World("jungle", true);
        const std::vector<int> original = Steps(mode);
        World(theme, true);
        const std::vector<int> now = Steps(mode);
        int changed = 0, wrong = 0;
        size_t i = 0;
        for (int y = 1; y < kHeight - 1; ++y) for (int x = 1; x < kWidth - 1; ++x) for (int d = 0; d < 4; ++d, ++i) {
            const int here = Mode(x, y), next = Mode(x + dx[d], y + dy[d]);
            const bool pavement = (Cell(x + dx[d], y + dy[d]).mFlags & 0x80) != 0 || (Cell(x, y).mFlags & 0x80) != 0;
            int want = original[i];
            if (mode == 2 && here == 1 && next == 0x1e && !pavement) want = 0;
            if (mode != 2 && here == 0x1e && !pavement && next != 1 && next != 0x1e) want = 1;
            changed += now[i] != original[i];
            if (now[i] != want) {
                ++wrong;
                std::printf("  %s, mode %d: %s (mode 0x%x) to %s (mode 0x%x): %s, the original %s\n", theme, mode, At(x, y).c_str(), unsigned(here),
                            At(x + dx[d], y + dy[d]).c_str(), unsigned(next), now[i] ? "wall" : "open", original[i] ? "wall" : "open");
            }
        }
        Check(wrong == 0, std::string(theme) + ", mode " + std::to_string(mode) + ": " + std::to_string(wrong) + " steps differ from the rule");
        // Two lanes at both ends of the three crossings: twelve steps.
        if (mode == 2) Check(changed == 12, std::string(theme) + ": first person has " + std::to_string(changed) + " new steps, not twelve");
    }
#endif
}
}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // the game's own lines go to stderr
#ifdef _WIN32
    _putenv_s("TPW_FIXED_CLOCK", "1000");
#else
    setenv("TPW_FIXED_CLOCK", "1000", 1);
#endif
    auto bytes = std::make_unique<unsigned char[]>(sizeof(CWorld));
    std::memset(bytes.get(), 0, sizeof(CWorld));
    gGameWorld = reinterpret_cast<CWorld*>(bytes.get());
    gWorld = gGameWorld; gWorldMap = gGameWorld->GetMap(); gLLCCDB4C = &gGameWorld->mMapCells[0];
    gTrackCostFree = 1; gActionRecorder.mRecording = 1;
    static CKeyTable camera{};
    camera.mEntries = gKeyEntriesCamera; camera.mCount = 25; camera.mEnabled = 1;
    gKeyTableCamera = &camera;
    static CMatrix view;
    if (gei_ViewMatrix == nullptr) gei_ViewMatrix = &view;
    gGameWindowCentreX = gPointerScreenXY[0] = 512; gGameWindowCentreY = gPointerScreenXY[1] = 384;
    gGameWindowHalfWidth = 512; gGameWindowHalfHeight = 384;
    // For the starting fence: the park's two entrance cells (Map.cpp), and the advisor and the bank that drawing it asks.
    gMainBalance.mValues[349].mInteger = 20; gMainBalance.mValues[350].mInteger = 3;
    gMainBalance.mValues[351].mInteger = 21; gMainBalance.mValues[352].mInteger = 3;
    gGameWorld->mAdvisorThing = 1; gThingArray[1].mThing = Zeroed<CAdvisor>(1);
    gGameWorld->mBankAccountThing = 2; gThingArray[2].mThing = Zeroed<char>(0x10000);

    if (kFixed) {
        for (const char* theme : {"arabian", "science", "water"}) Crosses(theme);
        World("arabian", true);
        Sides(false);
        Sides(true);
        TunnelTop();
        for (const char* theme : {"arabian", "water", "science"}) for (const bool bought : {false, true}) Walls(theme, bought, true);
        World("arabian", true);
        Fence(true);
        Unchanged("arabian");
        EveryStep();
        for (const char* theme : {"jungle", "hallow", "space", "fantasy"}) Original(theme, true);
        Fence(false);
        Original("arabian", false);
        Walls("arabian, the hook off", true, false);
        World("jungle", true);
        Walls("jungle", true, false);
    } else {
        Original("arabian", false);
        Walls("fixes OFF", true, false);
        Fence(false);
    }
    Check(gStandIns == 0, "no unexpected stand-ins");
    std::printf("tpi_first_person_crossings: %d checks, %d failures, %d stand-ins\n", gChecks, gFailures, gStandIns);
    return gFailures != 0 ? 1 : 0;
}
