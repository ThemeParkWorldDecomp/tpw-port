// TPCamera.cpp: name proven by __sinit_TPCamera_cpp in the main application.

#include "AdvisorQueue.h"
#include "AdvisorScoring.h"
#include "BMP_InsideArea.h"
#include "CellBase.h"
#include "Clock.h"
#include "Debug.h"
#include "ESP_sprites.h"
#include "FS_Online.h"
// TPW_PORT_FIX mods gModGuestInspector | Mac: no such header | Port: include/GuestInspector.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "GuestInspector.h"
#include "helpers/BumperRideHelpers.h"
#include "InterfaceWindow.h"
#include "keyboard.h"
#include "keytable_actions.h"
#include "LbFile.h"
#include "LbSCBack.h"
// TPW_PORT_FIX framerate Will_HandleCameraMessages | Mac: the middle-button turn moves the key yaw its amount once a frame | Port: that amount times the steps' times (kPortFrameStepTime) since the last (PortFrameScale) | Why: the turn kept one speed at any frame rate
#include "LbTime.h"
#include "Light.h"
#include "lobby.h"
#include "m3d2.h"
#include "MapCell.h"
#include "MapWho.h"
#include "platform/samsutils.h"
#include "ppc_math.h"
#include "Ptr32.h"
#include "Quickload.h"
#include "RideDB.h"
#include "rsse.h"
#include "Serialise.h"
#include "tb_hfield.h"
#include "tb_matrix.h"
#include "tb_resource_system.h"
#include "ThingReceivers.h"
#include "TPAdvisor.h"
#include "TPCamera.h"
#include "TPCoaster.h"
#include "TPEngine.h"
// TPW_PORT_FIX mods gTpiThemeIsMod/TpiRideCameraFallback | Mac: no such headers | Port: include/TpiGateFlow.h, include/TpiRideCamera.h, the fixes' own headers (tpw-port only) | Why: the fixes' code in this file
#include "TpiGateFlow.h"
#include "TpiRideCamera.h"
#include "TPMain.h"
#include "TPSettings.h"
#include "TPSound.h"
#include "UI_Base.h"
#include "ui_main.h"
#include "UIInterface.h"
#include "World.h"
#include "PortFreeCamera.h"
// TPW_PORT_FIX mods TpiTunnelTop | Mac: no such header | Port: the Arabian tunnel's walker layers (tpw::gTpiFirstPersonRoof, tpw::TpiFirstPersonNavMode) for first person's walk | Why: first person walks through the tunnel under its cleared top, or over it (TPW_MOD_HOOK tpi_worlds)
#include "TpiTunnelTop.h"
// TPW_PORT_FIX mods TpiFootbridge | Mac: no such header | Port: which squares are the TPI worlds' bridges and tunnels, and how far first person's eye stays from their closed sides | Why: see KeepFromTunnelWalls (TPW_MOD_HOOK tpi_worlds) | Off: not included
#include "TpiFootbridge.h"
// TPW_PORT_FIX androidcamera tpw::mobile::CameraAxes | Mac: no such header | Port: include/mobile_hooks.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "mobile_hooks.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

// TPAdvisor.cpp (main app of SimTheme Park 2.04b3): the advisor's model, 0x10031bc0..0x1003228c, and the slots'
// constructor 0x10032454. (The file's text reader is in src/TPAdvisor.cpp, which two other unit libraries link, so the
// model is kept apart.)
//
// The game keeps four slots (gAdvisorStore), each a ride animation set loaded from "Advisor<variant>.md2" in the global
// advisor folder, an instance of it that is drawn and animated (group 5 holds his animations), a matrix to stand on and a
// light. The instance is drawn in the interface's space, scaled down, lit by the slot's directional light, which is linked
// into map list 0x10. LoadAdvisor makes all that; ADV_Tick and DressAdvisor (src/Advisor.cpp) drive it.

// ---- the advisor's model

// __sinit_TPAdvisor_cpp (0x1003228c) constructs the four slots with this and registers their destruction at exit. The Mac
// constructor (0x10032454) makes the slot's CLight (flags 0), sets its flags to 2 (a directional light), then calls
// CLight::SetNormal(0, 0, 1) and CLight::SetColor(1, 1, 1, 1), each of which tells the engine the lights changed
// (CSystem::UpdateLights) and then stores: the normal; the four colour floats and the colour word, each byte the float
// times 255 (0xffffffff for white). The two are not translated (nothing else calls them) and are written out here.
// The set, the instance and the matrix are not touched (the storage is zero).
sAdvisorStore::sAdvisorStore() {
    mLight.mFlags = 2;
    gei_System.UpdateLights();
    mLight.mNormal = {0.0f, 0.0f, 1.0f};
    gei_System.UpdateLights();
    mLight.mColor[0] = 1.0f;
    mLight.mColor[1] = 1.0f;
    mLight.mColor[2] = 1.0f;
    mLight.mColor[3] = 1.0f;
    mLight.mColorWord = 0xffffffffu;
}

// TPCamera.cpp range of the main app (SimTheme Park 2.04b3): InitCamera (0x100334d4, 344 bytes) and Load1stPersonMesh
// (0x10032558, 4 bytes). The park camera's globals that these set are defined here.

// Initialised data (0x1029cc68..0x1029cc87) and BSS (0x102b5a90..0x102b5bf4).
float gCameraF68 = 110.0f;
float gCameraStartPosition[3] = {475.0f, 0.0f, 175.0f};
float gCameraPosition[3] = {0.0f, 0.0f, 0.0f};
float gCameraFov = 1.5707963705062866f;
uint32_t gCameraClockStamp;
uint32_t gCameraModeA;
uint32_t gCameraModeB;
uint32_t gCameraF5AAC;
sMatrix gCameraMatrixA;
sMatrix gCameraMatrixB;
sMatrix gCameraMatrix;
float gCameraF5BB4[3];
float gCameraF5BF4;

void Load1stPersonMesh() {}

// 0x10032584 (100 bytes): while the first-person ride bit is up, leaves the ride (the remembered instance) and, when that returned
// the player to walking, moves the camera over the ride's exit.
void StopRidingRideIn1stPerson() {
    if ((gFirstPersonFlags & kFirstPersonRideBit) != 0) {
        int32_t out;   // uninitialised in the original; ToggleRideRideIn1stPerson sets it
        ToggleRideRideIn1stPerson(static_cast<int32_t>(gFirstPersonRideInstance), 0, 0, &out, 1, 0);
        if (out != 0) MoveCameraOverRideExit();
    }
}

// Unit v51013: GetThingAtPosnIfEntrance(int, int), MoveCameraOverRideExit (camera over a ride's exit) and the collision object
// helpers of the advisor world (FreeTrackForRide, BMP_StartColObject, BMP_StartColObjectForRide).

namespace {

const char kThingZeroMessage[] = "Thing has been allocated in ThingArray index 0 - shouldn't happen\n";

float FloatFromBits(uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

}  // namespace

// 0x10032618 (308 bytes): the grid square's cell, when it is an entrance, names (halfword +0x10) the cell of the ride whose list of things
// (first id at +0x24, next ids at thing +0x0a, ended by gThingListEnd) is walked for the first thing of kind 3 whose ride record has 0 at +0x118.
CObject* GetThingAtPosnIfEntrance(int32_t gridX, int32_t gridZ) {
    const uint16_t index = static_cast<uint16_t>(gridX + (gridZ << 7) + 1);
    char* const map = reinterpret_cast<char*>(gGameWorldRef) + 0x2d8;
    CMapCell* const cell = reinterpret_cast<CMapCell*>(map + (static_cast<int32_t>(index) - 1) * 0x44);
    if (cell->IsEntrance() != 0) {
        const uint16_t link = At<uint16_t>(cell, 0x10);
        char* const target = map + (static_cast<int32_t>(link) - 1) * 0x44;
        if (target != nullptr) {
            uint16_t id = At<uint16_t>(target, 0x24);
            while (id != gThingListEnd) {
                GAME_ASSERTMSG(gThingArray[0].mThing == nullptr ? 1 : 0, kThingZeroMessage);
                char* const thing = static_cast<char*>(gThingArray[id].mThing);
                if (At<uint8_t>(thing, 2) == 3) {
                    const RideInfo* info = reinterpret_cast<CObject*>(thing)->GetDBInfo();
                    // The CannotRide slot (the Mac's +0x118) by name: the host's record is laid out wider.
                    if (info->Value(kRideSlot_CannotRide).mInteger == 0) return reinterpret_cast<CObject*>(thing);
                }
                id = At<uint16_t>(thing, 0xa);
            }
        }
    }
    return nullptr;
}

// 0x1003277c (140 bytes): the entrance object at a place; the place in tenths is clamped into the height field's grid.
CObject* GetThingAtPosnIfEntrance(float x, float z) {
    int32_t gx = ppc_fctiwz(static_cast<double>(x / 10.0f));
    int32_t gz = ppc_fctiwz(static_cast<double>(z / 10.0f));
    if (gx < 0) gx = 0;
    if (gz < 0) gz = 0;
    if (gx >= gHeightfieldWidth) gx = gHeightfieldWidth - 1;
    if (gz >= gHeightfieldHeight) gz = gHeightfieldHeight - 1;
    return GetThingAtPosnIfEntrance(gx, gz);
}

// 0x10032838 (356 bytes): when the camera stands over an entrance's thing, moves it to the middle of the thing's cell (10 units a cell, plus
// 5) and turns it to the cell's direction (bit 0: pi, bit 2: pi / 2, bit 4: 0, bit 6: 3 pi / 2; the other bits leave the angle).
void MoveCameraOverRideExit() {
    CObject* const object = GetThingAtPosnIfEntrance(gCameraPosition[0], gCameraPosition[2]);
    if (object == nullptr) return;
    const uint16_t cellIndex = At<uint16_t>(object, 0x34);
    const int32_t column = static_cast<int32_t>((static_cast<int32_t>(cellIndex) - 1) & 0x7f);
    const int32_t row = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(cellIndex) - 1) >> 7);
    const float x = ppc_fmadds(10.0f, static_cast<float>(column), 5.0f);
    const float z = ppc_fmadds(10.0f, static_cast<float>(row), 5.0f);
    gCameraPosition[0] = x;
    gCameraPosition[2] = z;
    char* const map = reinterpret_cast<char*>(gGameWorldRef) + 0x2d8;
    const CMapCell* const cell = reinterpret_cast<const CMapCell*>(map + (static_cast<int32_t>(cellIndex) - 1) * 0x44);
    switch (cell->GetDirection() & 0x55) {
        case 0x10: gCameraF5BF4 = FloatFromBits(0x00000000); break;
        case 0x04: gCameraF5BF4 = FloatFromBits(0x3fc90fdb); break;
        case 0x01: gCameraF5BF4 = FloatFromBits(0x40490fdb); break;
        case 0x40: gCameraF5BF4 = FloatFromBits(0x4096cbe4); break;
        default: break;
    }
}

// The way out of the lobby (main app): the key sparkle when the player enters an island (ui_islandLobbyController.cpp
// 0x101e1460), the interface's lobby tear-down (ui_main.cpp 0x10186434, ui_ErrorDisplay.cpp 0x101ef7a4) and the first-person
// ride test (TPCamera.cpp 0x100329cc).

// 1 when the ride `instance` is the one the player rides in first person: the first-person ride flag (bit 4 of the flags) is up,
// a ride set is current and the remembered instance, which must not be 0, is the argument.
int32_t IsRideFirstPersonRide(uint32_t instance) {
    if ((gFirstPersonFlags & kFirstPersonRideBit) != 0 && gFirstPersonRideSet != nullptr && gFirstPersonRideInstance != 0 &&
        gFirstPersonRideInstance == instance)
        return 1;
    return 0;
}

// 0x10032a44 (248 bytes): 1 when the object (words: +0x20 its script, +0x24 its camera mesh, either may be 0) or the ride animSet
// has a first-person camera: a bump camera mesh, a flying tour's camera mesh, a coaster's first-person car, or a data node 0x1000.
int32_t IsRideRideable(void* object, uint32_t animSet) {
    if (object != nullptr) {
        const uint8_t* bytes = static_cast<const uint8_t*>(object);
        int32_t mesh, script;
        std::memcpy(&script, bytes + 0x20, 4);
        std::memcpy(&mesh, bytes + 0x24, 4);
        if (mesh != 0 && BMP_GetCameraMesh(mesh) != 0) return 1;
        int32_t tour = RSSE_GetTourBaseID(RSSE_GetScriptPointer(script));
        if (tour != 0 && FLY_GetCameraMesh(tour) != 0) return 1;
    }
    if (IsCoaster(animSet) != 0 && GetCoaster1stPersonCar(animSet) != 0) return 1;
    return FindDataNodeIndexByID(gRideAnimSets[animSet], 0x1000, 1) != 0xffffffffu ? 1 : 0;
}

// Unit v51069: Advisor.cpp's static initialiser and save templates, and small leaves of the bump rides (TPAdvisor.cpp), the camera,
// the coasters and the lobby (main app).

// 0x10032300: the array destructor of gAdvisorStore.
void __arraydtor_3112() {
    __destroy_arr(gAdvisorStore, gAdvisorStoreDtorVector, 0xbc, 4);
}
unsigned char gAdvisorStoreDtorVector[16];   // stand-in for 0x10266010

// ---- the camera
// 0x10032b64: the ridden ride's instance while the first person view rides one, else 0.
uint32_t GetFirstPersonRideID() {
    if ((gFirstPersonFlags & 4) != 0 && gFirstPersonRideSet != nullptr) return gFirstPersonRideInstance;
    return 0;
}

// 0x10032bc4
int32_t ResetCameraPosition() {
    gCameraModeA |= 0x100;
    return 1;
}

// TPCamera.cpp (main app of SimTheme Park 2.04b3): the camera's small callees, unit w140: GetNextGridsquare (0x10033e14, 1,948 bytes),
// MatrixDifferenceTiny (0x10034784), ApplyHeadsOnRidesBumpage (0x100336f4), RoundRotationToNearest90Degrees (0x100346a0), SetCameraPOI
// (0x10033650), RideRideIfRequired (0x100345f8) and AllowFullCameraZoomout (0x10032c08). The two height lookups are in
// src/TPRide_height.cpp.
//
// Every float is a single in the listing's order. The fused multiply-adds of the listing are ppc_fmadds (GetNextGridsquare 10,
// ApplyHeadsOnRidesBumpage 9) and ppc_fnmsubs (GetNextGridsquare 4: `x -= x * t`). GetNextGridsquare calls __cvt_fp2unsigned 18 times
// (cw_cvt_fp2unsigned: a negative number gives 0, a huge one 0xFFFFFFFF), modf 4 times (only the fraction is used) and MAP_wall_in_way
// up to twice (the translation: once per call). The callees MAP_wall_in_way, GetThingAtPosnIfEntrance, CObject::GoFirstPerson and
// CRideDatabase::GetRideInfo are not translated.

namespace {
constexpr float Bits(uint32_t b) { return __builtin_bit_cast(float, b); }
constexpr float kHalfPi = Bits(0x3fc90fdbu);       // 0x102646d0
constexpr float kQuarterPi = Bits(0x3f490fdbu);    // 0x10264680, and its negative 0xbf490fdb
constexpr double kHalfPiD = __builtin_bit_cast(double, 0x3ff921fb60000000ull);   // 0x10264688: the double of the float pi / 2
constexpr float kCell = 10.0f;                      // 0x102646dc: the grid square's size
constexpr float kNoStep = 2.0f;                     // 0x10264698: "this axis never reaches a square edge"
}  // namespace

// Initialised data of the camera (0x1029cc5c..0x1029cc98; names invented).
float gCameraMatrixEpsilon = Bits(0x3727c5acu);   // 0x1029cc5c  1e-5
float gCameraPOIValue = Bits(0x3f800000u);        // 0x1029cc88  1.0
float gGridEdgeOffset = Bits(0x411ffbe7u);        // 0x1029cc90  9.999
float gGridStepScale = Bits(0x3f8147aeu);         // 0x1029cc94  1.01
float gGridNudge = Bits(0x3a83126fu);             // 0x1029cc98  0.001

int32_t AllowFullCameraZoomout() {
    if ((gCameraModeA & 0x200) != 0) gCameraModeA = gCameraModeA & ~0x200u;
    else gCameraModeA = gCameraModeA | 0x200u;
    return 1;
}

// TPCamera.cpp (main app of SimTheme Park 2.04b3), unit w141: the camera modes and the first person walk and ride.
//   __sinit_TPCamera_cpp 0x10036518 (36 bytes)  copies the start position over the camera position (a file-scope dynamic initialiser)
//   SetCameraMode 0x1003384c (792), ToggleFirstPersonWalkAround 0x10033b90 (508), Setup1stPersonRideMeshes 0x10032c64 (428),
//   SetupRideRideMatrixAndSuch 0x10032e40 (384), ToggleRideRideIn1stPerson 0x10032ff4 (408), SaveCamera 0x10035f4c (680),
//   LoadCamera 0x10036218 (732).
//
// gFirstPersonFlags: 2 walking, 4 riding a ride, 0x10 (with the others, see TPCamera.h), 0x200 procedural texturing was on, 0x400 a ride
// entered from walking (leaving it returns to walking), 0x800 the look angles were reset, 0x1000 cleared at the end of SetCameraMode.
// SaveCamera and LoadCamera swap the globals in place, as the original does (the file's words are little-endian).

tag_sRideAnimSet* gCameraHeadsRideSet;
uint32_t* gFirstPersonRideFlagWord;
void* gFirstPersonRideNode;
float gCameraSavedPosition[3];
float gCameraSavedYaw;
int8_t gRideRideOnceGuard;
int8_t gRideRideOnceValue;

namespace {
constexpr double kHalfPiD_2 = 1.5707963705062866;    // the float pi / 2 as a double (0x10264688)
constexpr float kHalfPi_2 = 1.57079637f;             // 0x3fc90fdb
constexpr float kQuarterPi_2 = 0.785398185f;         // 0x3f490fdb

// The Mac swaps the word in place (4 bytes reversed): the file is little-endian, so on the little-endian host the word already is
// the file's (the same convention as serialise::SwapWord in include/Serialise.h): the bytes are taken low to high.
uint32_t Swap(uint32_t v) {
    uint8_t bytes[4];
    for (int i = 0; i < 4; ++i) bytes[i] = static_cast<uint8_t>(v >> (8 * i));
    std::memcpy(&v, bytes, 4);
    return v;
}

void SwapWords(void* words, int32_t count) {
    uint32_t* w = static_cast<uint32_t*>(words);
    for (int32_t i = 0; i < count; ++i) w[i] = Swap(w[i]);
}

// Sets or clears the 0x8000 bit of the node of the embedded entry.
void SetNodeBit(tag_sM3D2Header* header, uint32_t entry, bool on) {
    tag_sMiniNode* const node = EmbeddedNode(header, entry);
    if (on) node->mFlags |= 0x8000;
    else node->mFlags &= ~0x8000u;
}
}  // namespace

// 0x10036518: the dynamic initialiser of TPCamera.cpp.
static void InitCameraPosition() {
    std::memcpy(gCameraPosition, gCameraStartPosition, sizeof gCameraPosition);
}
static const int kCameraPositionInit = (InitCameraPosition(), 0);

void Setup1stPersonRideMeshes(int32_t ride) {
    const uint32_t last = gRideCountB + gRideCountA;
    for (uint32_t s = 1; s <= last; ++s) {
        tag_sRideAnimSet* const set = gRideAnimSets[s];
        if (set == nullptr) continue;
        tag_sM3D2Header* const header = set->mHeads->mHeader;
        const sEmbeddedData* record = header->mEmbedded.get();
        for (uint32_t i = 0; i < header->mEmbeddedCount; ++i, ++record) {
            if ((gFirstPersonFlags & 0x16) == 0) SetNodeBit(header, i, false);
            else if ((record->mFlags & 0x4000000) != 0) SetNodeBit(header, i, true);
            else if ((record->mFlags & 0x8000000) != 0) SetNodeBit(header, i, false);
        }
    }
    if (ride != 0 && (gFirstPersonFlags & 4) != 0 && gRideAnimSets[ride] != nullptr) {
        tag_sM3D2Header* const header = gRideAnimSets[ride]->mHeads->mHeader;
        const sEmbeddedData* record = header->mEmbedded.get();
        for (uint32_t i = 0; i < header->mEmbeddedCount; ++i, ++record) {
            if ((record->mFlags & 0x10000000) != 0) SetNodeBit(header, i, true);
            else if ((record->mFlags & 0x20000000) != 0) SetNodeBit(header, i, false);
        }
    }
}

int32_t SetupRideRideMatrixAndSuch(int32_t ride, int32_t node) {
    if (ride == 0) return 0;
    if ((gFirstPersonFlags & 4) != 0) {
        if (gFirstPersonRideFlagWord != nullptr) *gFirstPersonRideFlagWord &= ~4u;
        gFirstPersonRideInstance = 0;
        gFirstPersonRideNode = nullptr;
        gFirstPersonRideFlagWord = nullptr;
        gFirstPersonRideMatrix = nullptr;
        return 1;
    }
    tag_sRideAnimSet* const set = gRideAnimSets[ride];
    if (set == nullptr) return 0;
    uint32_t index = FindDataNodeIndexByID(set, 0x1000, static_cast<uint32_t>(node));
    if (node != 1 && index == 0xffffffffu) index = FindDataNodeIndexByID(set, 0x1000, 1);
    // TPW_PORT_FIX mods SetupRideRideMatrixAndSuch | Mac: a mesh with no camera node (flag 0x1000) has no first person view | Port: TPW_MOD_HOOK tpi_worlds (gModTpiWorlds, include/TpiRideCamera.h): in the mod's worlds such a mesh puts the view at its first rider's head (tpw::TpiRideCameraFallback); off, an original world, or a mesh with a camera node, the Mac's | Why: tpw-mods tpi-worlds; Theme Park Inc's Polar ice skates (ride 6030) have a camera mesh with a head and no camera node, so riding them did nothing
    if (index == 0xffffffffu && tpw::TpiWorldInPlay()) {
        const tag_sM3D2Header* const header = set->mHeads->mHeader;
        index = tpw::TpiRideCameraFallback(header->mEmbeddedCount, [header](uint32_t i, uint32_t* id, uint32_t* flags) {
            *id = header->mEmbedded[i].mF04;
            *flags = header->mEmbedded[i].mFlags;
        });
    }
    if (index == 0xffffffffu) return 0;
    tag_sMesh* const mesh = set->mHeads;
    gFirstPersonRideInstance = static_cast<uint32_t>(ride);
    gFirstPersonRideNode = EmbeddedNode(mesh->mHeader, index);
    sEmbeddedRecord* const record = &static_cast<sEmbeddedSet*>(mesh->mF28)->mRecords[index];
    gFirstPersonRideFlagWord = &record->mFlags;
    gFirstPersonRideMatrix = reinterpret_cast<sMatrix*>(record->mBlock);
    gFirstPersonRideSet = set;
    record->mFlags |= 4;
    return 1;
}

// TPCamera.cpp (main app): Will_HandleCameraMessages 0x100331c4 (732 bytes), the park camera's share of the game window's
// messages (Engine_GameWinMsg and Engine_GameFirstPersonMsg pass every message on). Translated by the maintainer 2026-10-14
// from the listing; module test_CameraMessages.
//
// The pointer's position in a message is in the UI's 2048 x 1536 space (x in the high half, y in the low half); the camera
// keeps it in screen pixels in gPointerScreenXY, which HandleCamera reads for the edge scroll and the right-button drag. Bit
// 0x100 of gFirstPersonFlags stops the edge scroll: set while the pointer is outside the game window.

float gPointerScreenXY[2];          // 0x102b5a94
int8_t gCameraYawDragScaleOnce;     // 0x102b5a18
float gCameraYawDragScale;          // 0x102b5a1c
int8_t gCameraMessagesF5A10Once;    // 0x102b5a10
float gCameraMessagesF5A14;         // 0x102b5a14

namespace {
PortFramePace gCameraDragPace;   // the middle-button turn's (PortFrameScale, LbTime.h)
constexpr int32_t kMsgFrame = 0x1e;
constexpr int32_t kMsgModeOff = 0x20;
constexpr int32_t kMsgReset = 0x22;
constexpr int32_t kMsgPointerEnter = 0x10001;
constexpr int32_t kMsgPointerLeave = 0x10002;
constexpr int32_t kMsgPointerMove = 0x10003;
constexpr int32_t kMsgButtonUp = 0x10004;
constexpr int32_t kMsgButtonDown = 0x10005;
constexpr int32_t kMsgWheel = 0x1000d;

// The Mac's int-to-float: the magic double minus 2^52 + 2^31, rounded to single by fsubs.
float FromInt(int32_t v) { return static_cast<float>(static_cast<double>(v)); }

// The camera mode bit of a mouse button (0 left, 1 right, 2 middle); 0 for any other value.
uint32_t ButtonBit(int32_t button) {
    if (button == 0) return 1;
    if (button == 1) return 4;
    if (button == 2) return 2;
    return 0;
}

// TPW_PORT_FIX smoothzoom gWheelZoomTarget/gWheelZooming/gWheelZoomLeft | Mac: (none: the wheel set the zoom at once) | Port: where the wheel is taking the zoom, whether the zoom is on its way there, and the zoom it left last frame (anything else that moves the zoom ends the way) | Why: smooth wheel zoom toward the pointer; contributed by samueleagle91 (tpw-port PR #20)
float gWheelZoomTarget = 0.0f;
bool gWheelZooming = false;
float gWheelZoomLeft = 0.0f;
}  // namespace

void Will_HandleCameraMessages(int32_t message, int32_t a, int32_t b) {
    (void)b;
    // Both scaled positions are worked out before the switch (32-bit products; the divisions truncate toward zero).
    const int32_t width = gUIRealScreenWidth;
    const int32_t height = gUIRealScreenHeight;
    const int32_t x = static_cast<int32_t>((static_cast<uint32_t>(a) >> 16) * static_cast<uint32_t>(width)) / 2048;
    const int32_t y = static_cast<int32_t>((static_cast<uint32_t>(a) & 0xffffu) * static_cast<uint32_t>(height)) / 1536;

    // Function statics: the Mac gives them their values on the first call.
    if (gCameraYawDragScaleOnce == 0) {
        gCameraYawDragScale = 1.0f / 2048.0f;   // 0x3a000000
        gCameraYawDragScaleOnce = 1;
    }
    if (gCameraMessagesF5A10Once == 0) {
        gCameraMessagesF5A14 = 0.0f;
        gCameraMessagesF5A10Once = 1;
    }

    switch (message) {
    case kMsgPointerEnter:
        gFirstPersonFlags &= ~0x100u;
        [[fallthrough]];
    case kMsgPointerMove:
        gPointerScreenXY[0] = FromInt(x);
        gPointerScreenXY[1] = FromInt(y);
        break;
    case kMsgPointerLeave:
        gFirstPersonFlags |= 0x100u;
        break;
    case kMsgButtonUp:
        gCameraModeA &= ~ButtonBit(a);
        break;
    case kMsgButtonDown:
        gCameraModeA |= ButtonBit(a);
        break;
    case kMsgWheel:
        // TPW_PORT_FIX smoothzoom Will_HandleCameraMessages | Mac: each wheel step moves the zoom by 10 at once, toward the middle of the screen | Port: with the launcher's "Smooth wheel zoom" on (gUISmoothWheelZoom, off by default), over the park each step moves the zoom's target by 10, and HandleCamera takes the zoom there smoothly, toward the pointer (WheelZoom); with it off, and in a first-person view, the Mac's step | Why: a step jumps a sixth of the zoom range; the wheel can zoom smoothly toward the pointer, as modern camera controls do, as an opt-in that keeps the original's controls by default; contributed by samueleagle91 (tpw-port PR #20)
        if (gUISmoothWheelZoom != 0 && (gFirstPersonFlags & 0x16) == 0) {
            if (!gWheelZooming) gWheelZoomTarget = gCameraF68;
            gWheelZoomTarget = a < 0 ? gWheelZoomTarget + 10.0f : gWheelZoomTarget - 10.0f;
            gWheelZooming = true;
            gWheelZoomLeft = gCameraF68;
            break;
        }
        // Wheel back (a negative delta) zooms out by 10, forward zooms in.
        if (a < 0) gCameraF68 = gCameraF68 + 10.0f;
        else gCameraF68 = gCameraF68 - 10.0f;
        break;
    case kMsgFrame:
        // With the middle button held the key yaw turns by the pointer's place across the screen: x / width - 0.5 radians
        // a frame (0 in the middle), worked as (2048 x / width - 1024) / 2048 with one fused multiply-add.
        // TPW_PORT_FIX freecam Will_HandleCameraMessages | Mac: the middle button turns the view by the pointer's place across the screen | Port: with gPortFreeCamera on, not here: the run loop's drag turns it by how far the mouse moves (include/PortFreeCamera.h) | Why: the Free camera's middle button turns by the drag, as SPEC asks; with the setting off the Mac's turn
        if ((gCameraModeA & 2) != 0 && !gPortFreeCamera) {
            // TPW_PORT_FIX v5L26 Will_HandleCameraMessages | Mac: the middle of the screen is unit 1024 | Port: the middle of the unit space (1024 on a 4:3 screen) | Why: a widescreen port; on a wider screen the middle-button turn stands still with the pointer in the middle instead of drifting
            const float across = (2048.0f * gPointerScreenXY[0]) / FromInt(width) - static_cast<float>(gUIUnitWidth / 2);
            gCameraF5BF4 = ppc_fmadds(gCameraYawDragScale * PortFrameScale(gCameraDragPace), across, gCameraF5BF4);
        }
        break;
    case kMsgModeOff:
        gCameraModeA &= ~0x78u;
        break;
    case kMsgReset:
        gCameraModeA &= ~0x7fu;
        gFirstPersonFlags |= 0x100u;
        break;
    default:
        break;
    }
}

// The home position is copied as raw words (lwz/stw) over the position, and from there into the row 3 of the camera matrix as
// floats (lfs/stfs). The field of view is 57.2957763671875 (degrees per radian, as a float) times gCameraFov, a single
// precision multiply; the projection gets it with the near plane 0.1 and the far plane 1000.0.
void InitCamera() {
    gCameraF68 = 110.0f;
    gCameraF5BF4 = 0.0f;
    gFirstPersonFlags = 0;
    std::memcpy(gCameraPosition, gCameraStartPosition, sizeof gCameraPosition);
    SetMatrixIdentity(&gCameraMatrix);
    SetMatrixIdentity(&gCameraMatrixB);
    SetMatrixIdentity(&gCameraMatrixA);
    gCameraMatrix.m[3][0] = gCameraPosition[0];
    gCameraMatrix.m[3][1] = gCameraPosition[1];
    gCameraMatrix.m[3][2] = gCameraPosition[2];
    gei_ViewMatrix->Load(gCameraMatrix);
    const float fov = 57.2957763671875f * gCameraFov;
    gei_ProjectionMatrix.Projection(0.1f, 1000.0f, fov);
    gei_Gamut->Init(fov);
    const uint32_t mode = (gCameraModeA & 0x200) | 0x80;
    gCameraModeA = mode;
    gCameraModeB = mode;
    gCameraClockStamp = static_cast<uint32_t>(gClock.ReadFixed());
    std::memset(gCameraF5BB4, 0, sizeof gCameraF5BB4);
    gCameraF5AAC = 1;
    gFirstPersonFlags = 0;
    // TPW_PORT_FIX freecam InitCamera | Mac: (none) | Port: a new park's camera starts in the orbit at the original's tilt (fly mode ends) | Why: the Free camera's state belongs to the park it was in
    gPortFree.pitchTarget = -1.0f;
    gPortFree.fly = gPortFree.flyWanted = false;
}

// The camera looks at a place: the velocity stops; each non-null input is copied. The listing tests the first pointer a second time
// where it reads the second one (so a null z with a non-null x dereferences null, as on the Mac).
void SetCameraPOI(float* x, float* z, float* zoom, float* yaw, float* value) {
    // TPW_PORT_FIX freecam SetCameraPOI | Mac: (none) | Port: with gPortFreeCamera on, the camera sent to a place (the map, an advisor) leaves fly mode for the orbit there | Why: fly mode would otherwise put the place back where the eye looks
    if (gPortFreeCamera && (gPortFree.fly || gPortFree.flyWanted)) {
        gPortFree.fly = gPortFree.flyWanted = false;
        PortFreeLetGoAll();
    }
    gCameraF5BB4[0] = 0.0f;
    gCameraF5BB4[1] = 0.0f;
    gCameraF5BB4[2] = 0.0f;
    if (x != nullptr) gCameraPosition[0] = *x;
    if (x != nullptr) gCameraPosition[2] = *z;
    if (zoom != nullptr) gCameraF68 = *zoom;
    if (yaw != nullptr) gCameraF5BF4 = *yaw;
    if (value != nullptr) gCameraPOIValue = *value;
}

// out = the ride matrix * (1 - w) + the previous one * w with w = (1000 - dt clamped to 1..1000) / 1000 / 2, for the nine rotation
// words; the position (row 3, x y z) is the ride's own.
void ApplyHeadsOnRidesBumpage(sMatrix* ride, sMatrix* previous, float dt, sMatrix* out) {
    float t = dt;
    if (!(t <= 1000.0f)) t = 1000.0f;
    if (!(t >= 1.0f)) t = 1.0f;
    const float fraction = (1000.0f - t) / 1000.0f;
    const float w = 0.5f * fraction;
    const float rest = 1.0f - w;
    for (int32_t row = 0; row < 3; ++row) {
        for (int32_t column = 0; column < 3; ++column) {
            const float scaled = previous->m[row][column] * w;
            out->m[row][column] = ppc_fmadds(ride->m[row][column], rest, scaled);
        }
    }
    out->m[3][0] = ride->m[3][0];
    out->m[3][1] = ride->m[3][1];
    out->m[3][2] = ride->m[3][2];
}

int32_t SetCameraMode(int32_t mode, int32_t toggle, int32_t ride, int32_t force, int32_t* out, int32_t resetTurn) {
    bool enter = false;
    bool leave = false;
    int32_t result = 0;
    gFirstPersonFlags &= ~0x800u;
    const uint32_t previous = gFirstPersonFlags & 0x16;
    if (out != nullptr) *out = 0;
    if (mode == 2) {
        if ((gFirstPersonFlags & 0x84) == 0 || force != 0) {
            gFirstPersonFlags &= 0xffffff43u;
            if (toggle != 0) {
                if ((gFirstPersonFlags & 2) != 0) gFirstPersonFlags &= ~2u;
                else gFirstPersonFlags |= 2;
            } else {
                gFirstPersonFlags |= 2;
            }
            if ((gFirstPersonFlags & 2) != 0) {
                enter = previous == 0;
                result = 1;
            } else if (previous != 0) {
                leave = true;
            }
        }
    } else if (mode == 4) {
        if ((gFirstPersonFlags & 0x92) == 0 || force != 0) {
            gFirstPersonFlags &= 0xffffff45u;
            if (toggle != 0) {
                if ((gFirstPersonFlags & 4) != 0) gFirstPersonFlags &= ~4u;
                else gFirstPersonFlags |= 4;
            } else {
                gFirstPersonFlags |= 4;
            }
            if ((gFirstPersonFlags & 4) != 0) {
                if (previous == 0) {
                    enter = true;
                    if (resetTurn != 0) {
                        gFirstPersonFlags |= 0x800;
                        gFirstPersonTurn = 0.0f;
                        gFirstPersonPitch = 0.0f;
                    }
                } else {
                    gFirstPersonFlags |= 0x400;
                }
                result = 1;
            } else if (previous != 0) {
                if ((gFirstPersonFlags & 0x400) != 0) {
                    gFirstPersonFlags &= ~0x400u;
                    gFirstPersonFlags |= 2;
                    if (out != nullptr) *out = 1;
                } else {
                    leave = true;
                }
            }
        }
    } else if (mode == 0x40) {
        gFirstPersonFlags &= 0xffffff41u;
        leave = previous != 0;
        result = 1;
    }
    if (enter) {
        DisableRideHighlight(1);
        gUIInterface.ShowFirstPersonWindow(1);
        if (IsProceduralTexturingActive() != 0) {
            gFirstPersonFlags |= 0x200;
            DisableProceduralTexturing();
        }
        tag_sRideAnimSet* const set = gCameraHeadsRideSet;
        if (set != nullptr) {
            if ((set->mFlags & 0x4000) != 0) EnableMeshDraw(set->mHeads, set->mFC0, set->mFC4);
            else EnableMeshDraw(set->mHeads);
        }
    } else if (leave) {
        DisableRideHighlight(0);
        gUIInterface.ShowFirstPersonWindow(0);
        if ((gFirstPersonFlags & 0x200) != 0) {
            gFirstPersonFlags &= ~0x200u;
            EnableProceduralTexturing();
        }
    }
    Setup1stPersonRideMeshes(ride);
    gFirstPersonFlags &= ~0x1000u;
    return result;
}

void ToggleRideRideIn1stPerson(int32_t ride, int32_t a, int32_t b, int32_t* out, int32_t node, int32_t c) {
    if (gRideRideOnceGuard == 0) {
        gRideRideOnceValue = 0;
        gRideRideOnceGuard = 1;
    }
    if (out != nullptr) *out = 0;
    if (gFirstPersonRideFlagWord != nullptr) *gFirstPersonRideFlagWord &= ~4u;
    gFirstPersonRideNode = nullptr;
    gFirstPersonRideMatrix = nullptr;
    gFirstPersonRideFlagWord = nullptr;
    if ((gFirstPersonFlags & 4) != 0 && gFirstPersonRideSet != nullptr) gFirstPersonRideSet->mFlags &= ~0x2000u;
    gFirstPersonRideSet = nullptr;
    if (IsCoaster(static_cast<uint32_t>(ride)) != 0) ride = static_cast<int32_t>(GetCoaster1stPersonCar(static_cast<uint32_t>(ride)));
    if (SetupRideRideMatrixAndSuch(ride, node) != 0) {
        if (SetCameraMode(4, 1, ride, b, out, c) != 0) {
            tag_sMesh* const mesh = gRideAnimSets[ride]->mHeads;
            if (mesh->mF28 != nullptr) TPProcessEmbeddedData(mesh);
            gRideAnimSets[ride]->mFlags |= 0x2000;
        }
    }
    if (a == 1 || (gFirstPersonFlags & 2) != 0) ESP_SwitchToFirstPersonSprites();
    else ESP_SwitchToThirdPersonSprites();
}

void ToggleFirstPersonWalkAround() {
    bool allowed = (gFirstPersonFlags & 0x16) != 0;
    if (!allowed) {
        int32_t x = ppc_fctiwz(static_cast<double>(gPointerWorldPosn.x / 10.0f));
        int32_t z = ppc_fctiwz(static_cast<double>(gPointerWorldPosn.z / 10.0f));
        if (x < 0) x = 0;
        if (z < 0) z = 0;
        if (x >= gHeightfieldWidth) x = gHeightfieldWidth - 1;
        if (z >= gHeightfieldHeight) z = gHeightfieldHeight - 1;
        const uint16_t id = static_cast<uint16_t>(x + (z << 7) + 1);
        unsigned char* const base = reinterpret_cast<unsigned char*>(gGameWorldRef) + 0x2d8;
        const CMapCell* const cell = reinterpret_cast<const CMapCell*>(base + (static_cast<int32_t>(id) - 1) * 0x44);
        allowed = cell->IsWalkable() != 0 || cell->IsPath() != 0 || cell->IsQueue() != 0 || cell->IsGrass() != 0;
    }
    if (!allowed) return;
    SetCameraMode(2, 1, 0, 0, nullptr, 0);
    if ((gFirstPersonFlags & 0x16) != 0) {
        std::memcpy(gCameraSavedPosition, gCameraPosition, sizeof gCameraSavedPosition);
        gCameraSavedYaw = gCameraF5BF4;
        gCameraPosition[0] = gPointerWorldPosn.x;
        gCameraPosition[1] = 0.0f;
        gCameraPosition[2] = gPointerWorldPosn.z;
        // TPW_PORT_FIX mods ToggleFirstPersonWalkAround | Mac: (no layers) | Port: TPW_MOD_HOOK tpi_worlds, first person starts on the Arabian tunnel's top wherever the top is over the route (tpw::gTpiFirstPersonRoof) | Why: the walk's layer is the one it starts on, as a guest's is | Off: nothing
        tpw::gTpiFirstPersonRoof = 1;
        ESP_SwitchToFirstPersonSprites();
    } else {
        std::memcpy(gCameraPosition, gCameraSavedPosition, sizeof gCameraPosition);
        gCameraF5BF4 = gCameraSavedYaw;
        ESP_SwitchToThirdPersonSprites();
    }
}

// Only the external-camera path is needed by the lobby. HandleCamera's park branches
// remain visibly pending in the launcher; they are not counted as translated code.

uint32_t gFirstPersonFlags;
sMatrix gExternalCameraMatrix;
sMatrix gInverseCameraMatrix;
sMatrix* gCurrentCameraMatrix;

void SetExternalCamera(int32_t enabled) {
    if (enabled) gFirstPersonFlags |= 0x80;
    else gFirstPersonFlags &= ~0x80u;
}

bool HandleExternalCamera() {
    if ((gFirstPersonFlags & 0x80) == 0) return false;
    gCurrentCameraMatrix = &gExternalCameraMatrix;
    gei_ViewMatrix->Load(gExternalCameraMatrix);
    InvertMatrix(&gInverseCameraMatrix, gCurrentCameraMatrix);
    return true;
}

// Nonzero when the entrance of a ride stands at the point: the camera then rides it in first person. The ride database's answer is
// not used (the Mac passes the type id in the high half of r4).
int32_t RideRideIfRequired(s3DPoint* point) {
    CObject* const object = GetThingAtPosnIfEntrance(point->x, point->z);
    if (object == nullptr) return 0;
    gRideDatabase.GetRideInfo(tag_IDX_TYPE<IDXTYPEUniqueNameObjectId, uint16_t>{object->mObjectType});
    object->GoFirstPerson(1);
    return 1;
}

// Rounds the key yaw (gCameraF5BF4) to a multiple of a quarter turn: the remainder of fmod(yaw, pi / 2) is taken off, or topped up to
// the next multiple when it is past pi / 4 (and mirrored for a negative one).
void RoundRotationToNearest90Degrees() {
    const float rest = static_cast<float>(std::fmod(static_cast<double>(gCameraF5BF4), kHalfPiD));
    if (rest >= 0.0f) {
        if (rest > kQuarterPi) gCameraF5BF4 = gCameraF5BF4 + (kHalfPi - rest);
        else gCameraF5BF4 = gCameraF5BF4 - rest;
    } else if (rest >= -kQuarterPi) {
        gCameraF5BF4 = gCameraF5BF4 - rest;
    } else {
        gCameraF5BF4 = gCameraF5BF4 - (kHalfPi + rest);
    }
}

// 1 when the two matrices are almost the same: the sum of the absolute differences of the 12 words of rows 0 to 3 (x y z each; the w
// column is not read), each difference taken in double and rounded to a single, is below 1e-5. A NaN sum answers 1 as well.
int32_t MatrixDifferenceTiny(sMatrix* a, sMatrix* b) {
    float sum = 0.0f;
    for (int32_t row = 0; row < 4; ++row) {
        for (int32_t column = 0; column < 3; ++column) {
            const double difference = static_cast<double>(a->m[row][column]) - static_cast<double>(b->m[row][column]);
            const float magnitude = static_cast<float>(std::fabs(difference));
            sum = sum + magnitude;
        }
    }
    return !(sum >= gCameraMatrixEpsilon) ? 1 : 0;
}

namespace {
// A point pushed to the edge of square `index` on the side it walks to: 10 * index when it walks down, 10 * index + 9.999 otherwise.
float EdgeOf(float step, uint32_t index) {
    const float first = static_cast<float>(index);
    if (step >= 0.0f) return ppc_fmadds(kCell, first, gGridEdgeOffset);
    return kCell * first;
}

// The time (in steps) an axis takes to the next square edge: the fraction of the square left (1 - fraction when walking up) over the step per
// square, as a positive number; an axis with no step takes 2.0 (more than any square).
float TimeToEdge(float position, float step) {
    if (step == 0.0f) return kNoStep;
    double whole = 0.0;
    const float fraction = static_cast<float>(std::modf(static_cast<double>(position / kCell), &whole));
    const float perSquare = step / kCell;
    if (step >= 0.0f) {
        const float left = 1.0f - fraction;
        return std::fabs(left / perSquare);
    }
    return std::fabs(fraction / perSquare);
}
}  // namespace

// Walks the point `from` by the step `step` to the next grid square edge of 10 units (the squares are 10 by 10). `out` is the point
// reached (y 0); `step` is left with what remains to walk (the whole step when nothing is in the way, less when an edge was reached
// first, 0 on an axis stopped by a wall). The axis that reaches an edge first (tx and tz are the times to the edges, 2.0 for a zero
// step) is moved to the edge; if a wall (MAP_wall_in_way, mode 2) stands on that side the point stops at the edge and that axis' step
// is cleared, else it is pushed 0.001 over the edge. The other axis moves the same fraction and is snapped to its square when that
// leaves it. A step that reaches no edge (both times 1.0 or more) is applied whole. Answers 1 while something remains to walk.
// A tie (tx == tz) with both steps nonzero makes the x step 1.01 times smaller and its time 1.01 times larger, so the axes differ.
// TPW_PORT_FIX mods GetNextGridsquare | Mac: the walls are checked in nav mode 2 | Port: TPW_MOD_HOOK tpi_worlds, mode 2 in first person's layer (tpw::TpiFirstPersonNavMode): with tpw::kTpiTunnelNavBit while it walks the Arabian tunnel's route under the cleared top, or the ground | Why: first person walks in at a mouth and through the tunnel, where the top's sides were walls, and still walks over the top from the plateaus | Off: mode 2
namespace {
NavMode WalkMode(uint32_t ix, uint32_t iz) {
    return static_cast<NavMode>(ix < 128 && iz < 128 ? tpw::TpiFirstPersonNavMode(static_cast<uint16_t>(ix + (iz << 7) + 1)) : 2);
}
}  // namespace

int32_t GetNextGridsquare(s3DPoint* from, s3DPoint* step, s3DPoint* out) {
    uint32_t ix = cw_cvt_fp2unsigned(static_cast<double>(from->x / kCell));
    uint32_t iz = cw_cvt_fp2unsigned(static_cast<double>(from->z / kCell));
    out->y = 0.0f;
    float tx = TimeToEdge(from->x, step->x);
    float tz = TimeToEdge(from->z, step->z);
    if (tx == tz) {
        const float stepX = step->x;
        if (0.0f != stepX) {
            const float stepZ = step->z;
            if (0.0f != stepZ) {
                if (stepX == 0.0f) {
                    step->z = stepZ / gGridStepScale;
                    tz = tz * gGridStepScale;
                } else {
                    step->x = stepX / gGridStepScale;
                    tx = tx * gGridStepScale;
                }
            }
        }
    }
    uint32_t cx = 0;
    uint32_t cz = 0;
    if (tx >= tz) {
        // z reaches its edge first
        if (!(tz >= 1.0f)) {
            const uint8_t direction = step->z >= 0.0f ? 2 : 0;
            if (MAP_wall_in_way(static_cast<uint8_t>(ix), static_cast<uint8_t>(iz), direction, WalkMode(ix, iz)) != 0) {
                out->z = EdgeOf(step->z, iz);
                step->z = 0.0f;
                cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
            } else {
                out->z = ppc_fmadds(step->z, tz, from->z);
                step->z = ppc_fnmsubs(step->z, tz, step->z);
                cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
                if (iz == cz) {
                    if (step->z >= 0.0f) out->z = out->z + gGridNudge;
                    else out->z = out->z - gGridNudge;
                    cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
                }
            }
            out->x = ppc_fmadds(step->x, tz, from->x);
            step->x = ppc_fnmsubs(step->x, tz, step->x);
            cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
            if (ix != cx) {
                out->x = EdgeOf(step->x, ix);
                cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
            }
            return (step->x != 0.0f || step->z != 0.0f) ? 1 : 0;
        }
    } else if (!(tx >= 1.0f)) {
        // x reaches its edge first
        const uint8_t direction = step->x >= 0.0f ? 1 : 3;
        if (MAP_wall_in_way(static_cast<uint8_t>(ix), static_cast<uint8_t>(iz), direction, WalkMode(ix, iz)) != 0) {
            out->x = EdgeOf(step->x, ix);
            step->x = 0.0f;
            cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
        } else {
            out->x = ppc_fmadds(step->x, tx, from->x);
            step->x = ppc_fnmsubs(step->x, tx, step->x);
            cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
            if (ix == cx) {
                if (step->x >= 0.0f) out->x = out->x + gGridNudge;
                else out->x = out->x - gGridNudge;
                cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
            }
        }
        out->z = ppc_fmadds(step->z, tx, from->z);
        step->z = ppc_fnmsubs(step->z, tx, step->z);
        cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
        if (iz != cz) {
            out->z = EdgeOf(step->z, iz);
            cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
        }
        return (step->x != 0.0f || step->z != 0.0f) ? 1 : 0;
    }
    // no edge is reached: the whole step is taken, and a coordinate that left its square is put on the edge it crossed
    out->x = from->x + step->x;
    out->z = from->z + step->z;
    cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
    cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
    if (ix != cx) out->x = EdgeOf(step->x, ix);
    if (iz != cz) out->z = EdgeOf(step->z, iz);
    cx = cw_cvt_fp2unsigned(static_cast<double>(out->x / kCell));
    cz = cw_cvt_fp2unsigned(static_cast<double>(out->z / kCell));
    (void)cx;
    (void)cz;
    return 0;
}

// TPCamera.cpp (main app of SimTheme Park 2.04b3): HandleCamera (0x1003491c, 5,644 bytes), unit w135: the park camera's frame.
//
// Every float is a single and every operation is done in single precision in the listing's order; a fused multiply-add of the listing is
// one of ppc_fmadds / ppc_fmsubs / ppc_fnmsubs below (27 in the listing: 23 fmadds, 1 fmsubs, 3 fnmsubs; the source has the same 27 calls).
// The constants are written as their bit patterns from the listing's constant pool. The
// C library's sin, cos, sqrt and fmod are the host's. The callees GetState, DetermineHFieldHeight, GetNextGridsquare, RideRideIfRequired,
// MatrixDifferenceTiny and ApplyHeadsOnRidesBumpage are not translated (declared in TPCamera.h and keyboard.h).

// Globals (BSS 0x102b59f8..0x102b5bf0 and initialised data 0x1029cc60..0x1029ccb8; names invented).
int8_t gCameraWalkOnce;
float gCameraF59FC;
int8_t gCameraWideZoomMaxOnce;
float gCameraWideZoomMax;
int8_t gCameraWideZoomOnce;
float gCameraWideZoomMin;
float gCameraGroundHeight;
sMatrix* gFirstPersonRideMatrix;
float gCameraTilt[2];
float gCameraPitch;
float gCameraPointerAnchor[2];
float gFirstPersonTurn;
float gFirstPersonPitch;
float gCameraYaw;
float gCameraYawSnap = 5.0000002374872565e-4f;       // 0x3a03126f
float gCameraStopSpeed = 9.99999974737875e-5f;       // 0x38d1b717
float gCameraYawRateIso = 200.0f;
float gCameraYawRate = 140.0f;
float gCameraPitchMin = 0.0f;
float gCameraPitchMax = __builtin_bit_cast(float, 0x3fbc430eu);
float gCameraTiltMinX = 0.0f;
float gCameraTiltMaxX = 0.0f;
float gCameraTiltMinZ = 0.0f;
float gCameraTiltMaxZ = 0.0f;

namespace {

uint64_t gCameraMicros = 0;   // HandleCamera's last frame, UTimer::GetAbsolute

constexpr float kK0012 = Bits(0x3a9d4952u);        // 0.0012
constexpr float kK0002 = Bits(0x3b03126fu);        // 0.002
constexpr float kK005 = Bits(0x3d4ccccdu);         // 0.05
constexpr float kK001 = Bits(0x3c23d70au);         // 0.01
constexpr float kK002 = Bits(0x3ca3d70au);         // 0.02
constexpr float kK0001 = Bits(0x3a83126fu);        // 0.001
constexpr float kOneAndAHalfPitch = Bits(0x3f91361eu);   // 1.134464
constexpr double kTwoPiD = __builtin_bit_cast(double, 0x401921fb60000000ull);   // 0x10264600
inline s3DPoint* AsPoint(float* p) { return reinterpret_cast<s3DPoint*>(p); }

inline bool Key(int16_t id) { return gKeyTableCamera->GetState(id) != 0; }

// The exact conversion of the listing: a 32-bit unsigned value through the 2^52 trick, rounded to single by the fsubs.

// TPW_PORT_FIX smoothzoom WheelZoom | Mac: (none: the wheel set the zoom at once) | Port: this frame's share of the wheel's zoom: the zoom eases to the wheel's target within the zoom limits, most of the way in a fifth of a second, and the view moves toward the ground under the pointer by the share the zoom shrank; the keys, a reset or a load end the easing | Why: smooth wheel zoom toward the pointer, as an opt-in; contributed by samueleagle91 (tpw-port PR #20)
// The wheel's zoom for one frame of dt ms. Nothing unless the wheel is zooming and nothing else moved the zoom since the
// last frame (the keys, a reset, a park loaded or a point of interest take over). The target stays within the zoom limits
// HandleCamera applies; the zoom covers 1 - e^(-dt/60) of the way each frame (nearly all of it in a fifth of a second) and
// stops within 0.01. The view moves toward the pointer's place on the ground by the share the zoom shrank (away from it as
// the zoom grows), so that place stays near the pointer: only when the pointer is over the park and that place is on the
// map and in view, and never off the map.
void WheelZoom(float dt) {
    if (!gWheelZooming) return;
    if (gCameraF68 != gWheelZoomLeft || (gFirstPersonFlags & 0x16) != 0) {
        gWheelZooming = false;
        return;
    }
    if ((gCameraModeA & 0x80) != 0) {
        const bool wide = (gCameraModeA & 0x200) != 0;
        float low = wide ? Bits(0x42200000u) : Bits(0x428c0000u);
        // The target's far limit is HandleCamera's (TPW_PORT_FIX farzoom there), kPortFarZoomOut with "Zoom out further" on, so
        // the smooth wheel zoom reaches the same limit. as the step and the keys
        float high = wide ? Bits(0x43960000u) : gPortFarZoom ? kPortFarZoomOut : Bits(0x43020000u);
        // TPW_PORT_FIX freecam WheelZoom | Mac: (none) | Port: with gPortFreeCamera on, HandleCamera's free zoom limits (25 to 500) | Why: the smooth wheel zoom reaches the free camera's limits
        if (gPortFreeCamera) {
            low = kPortFreeZoomIn;
            high = kPortFreeZoomOut;
        }
        gWheelZoomTarget = gWheelZoomTarget < low ? low : gWheelZoomTarget > high ? high : gWheelZoomTarget;
    }
    const float before = gCameraF68;
    float after = before + (gWheelZoomTarget - before) * (1.0f - std::exp(-dt / 60.0f));
    if (std::fabs(gWheelZoomTarget - after) < 0.01f) {
        after = gWheelZoomTarget;
        gWheelZooming = false;
    }
    gCameraF68 = after;
    gWheelZoomLeft = after;
    // TPW_PORT_FIX linux WheelZoom | Mac: (none) | Port: the height field pointer is read through Ptr32's conversion before the test for NULL | Why: GCC (the Linux build's compiler) refuses a conditional between a Ptr32 and nullptr, which clang converts; the value is the same
    const sHField* field = gHeightfieldHeader != nullptr ? static_cast<const sHField*>(gHeightfieldHeader->mHField) : nullptr;
    if ((gFirstPersonFlags & 0x100) != 0 || field == nullptr || !(before > 0.0f)) return;
    const float width = field->mF08[2] * static_cast<float>(field->mF18[0]);
    const float depth = field->mF08[3] * static_cast<float>(field->mF18[1]);
    const float px = gPointerWorldPosn.x;
    const float pz = gPointerWorldPosn.z;
    const float dx = px - gCameraPosition[0];
    const float dz = pz - gCameraPosition[2];
    if (px < 0.0f || px > width || pz < 0.0f || pz > depth || dx * dx + dz * dz > 9.0f * before * before) return;
    const float share = 1.0f - after / before;
    const float x = gCameraPosition[0] + dx * share;
    const float z = gCameraPosition[2] + dz * share;
    gCameraPosition[0] = std::fmax(std::fmin(x, std::fmax(width, gCameraPosition[0])), std::fmin(0.0f, gCameraPosition[0]));
    gCameraPosition[2] = std::fmax(std::fmin(z, std::fmax(depth, gCameraPosition[2])), std::fmin(0.0f, gCameraPosition[2]));
}

// TPW_PORT_FIX freecam PortFreeOrbitInput | Mac: (none) | Port: with gPortFreeCamera on, one frame of dt ms of the free camera's input in the park view: Z and X move the tilt's target (toward the horizon, toward straight down; Shift faster, Option slower), and what the wheel, the drags and the pinch asked for since the last frame turns the key yaw, tilts, zooms and moves the target along the view's ground directions (kept on the map as the wheel zoom keeps it); with Smoothing off the yaw goes to the key yaw at once; in first person the input is dropped | Why: the Free camera's orbit, as SPEC asks
void PortFreeOrbitInput(float dt) {
    if ((gFirstPersonFlags & kFirstPersonAny) != 0) {
        PortFreeClearPending();
        return;
    }
    if (gPortFree.pitchTarget < 0.0f) {
        gPortFree.pitchTarget = PortFreeFormulaPitch(gCameraF68);
        gCameraPitch = gPortFree.pitchTarget;
    }
    const float tilt = kPortFreeTiltRate * dt * PortFreeSpeedFactor(PortFreeModifiersNow());
    if ((gPortFree.held & (1u << kPortFreeZ)) != 0) gPortFree.pitchTarget -= tilt;
    if ((gPortFree.held & (1u << kPortFreeX)) != 0) gPortFree.pitchTarget += tilt;
    gPortFree.pitchTarget = PortFreeClampPitch(gPortFree.pitchTarget + gPortFree.dPitch);
    gCameraF5BF4 = gCameraF5BF4 + gPortFree.dYaw;
    if (gPortFree.zoomScale != 1.0f || gPortFree.dZoom != 0.0f) gCameraF68 = gCameraF68 * gPortFree.zoomScale + gPortFree.dZoom;
    const sHField* field = gHeightfieldHeader != nullptr ? static_cast<const sHField*>(gHeightfieldHeader->mHField) : nullptr;
    if ((gPortFree.dForward != 0.0f || gPortFree.dRight != 0.0f) && field != nullptr) {
        const float s = std::sin(gCameraYaw);
        const float c = std::cos(gCameraYaw);
        const float f = gPortFree.dForward * gCameraF68;
        const float r = gPortFree.dRight * gCameraF68;
        const float width = field->mF08[2] * static_cast<float>(field->mF18[0]);
        const float depth = field->mF08[3] * static_cast<float>(field->mF18[1]);
        const float x = gCameraPosition[0] + f * s + r * c;
        const float z = gCameraPosition[2] + f * c - r * s;
        gCameraPosition[0] = std::fmax(std::fmin(x, std::fmax(width, gCameraPosition[0])), std::fmin(0.0f, gCameraPosition[0]));
        gCameraPosition[2] = std::fmax(std::fmin(z, std::fmax(depth, gCameraPosition[2])), std::fmin(0.0f, gCameraPosition[2]));
    }
    if (!gPortFreeSmoothing) gCameraYaw = gCameraF5BF4;
    PortFreeClearPending();
}

// The map's size in world units (0 for none).
void PortFreeMapSize(float& width, float& depth) {
    const sHField* field = gHeightfieldHeader != nullptr ? static_cast<const sHField*>(gHeightfieldHeader->mHField) : nullptr;
    width = field != nullptr ? field->mF08[2] * static_cast<float>(field->mF18[0]) : 0.0f;
    depth = field != nullptr ? field->mF08[3] * static_cast<float>(field->mF18[1]) : 0.0f;
}

// The orbit camera that looks where the flying eye looks: the target is where the view meets the ground under the eye
// (within the zoom limits, on the map), the zoom its distance, the tilt the view's (within the orbit's limits), the yaw the
// view's. Ending the flight leaves the orbit there; first person and a save take the target and the yaw from it meanwhile.
void PortFreeOrbitFromEye() {
    const float* eye = gPortFree.eye;
    const float pitch = PortFreeClampPitch(gPortFree.flyPitch);
    const float ground = DetermineHFieldHeight(eye[0], eye[2], 1);
    float distance = kPortFreeZoomOut;
    if (gPortFree.flyPitch > kPortFreePitchLow) distance = (eye[1] - ground) / std::sin(gPortFree.flyPitch);
    distance = std::fmin(std::fmax(distance, kPortFreeZoomIn), kPortFreeZoomOut);
    float width = 0.0f;
    float depth = 0.0f;
    PortFreeMapSize(width, depth);
    const float across = distance * std::cos(pitch);
    gCameraPosition[0] = std::fmin(std::fmax(eye[0] + across * std::sin(gPortFree.flyYaw), 0.0f), width);
    gCameraPosition[2] = std::fmin(std::fmax(eye[2] + across * std::cos(gPortFree.flyYaw), 0.0f), depth);
    std::memcpy(gCameraTarget, gCameraPosition, sizeof gCameraTarget);
    gCameraF68 = distance;
    gCameraF5BF4 = gPortFree.flyYaw;
    gCameraYaw = gPortFree.flyYaw;
    gPortFree.pitchTarget = pitch;
}

// TPW_PORT_FIX freecam PortFreeFlyFrame | Mac: (none) | Port: with gPortFreeCamera on, fly mode (Tab starts and ends it, Home and first person end it): the eye moves along the view with W and S (the up and down arrows, keypad 8 and 2, the wheel, a pinch), sideways with A and D (keypad 4 and 6), up and down with E and Q (Page Up and Page Down); the view turns with the right, middle and Option drags, a swipe, Z and X and the left and right arrows; Shift faster, Option slower; the eye stays above the ground unless "Fly through the ground" is on, near the map and below kPortFreeFlyCeiling; the camera matrix is built from the eye as HandleCamera's end builds it, without the first-person flags (so nothing online moves); true when the frame was fly mode's | Why: the Free camera's fly mode, as SPEC asks
bool PortFreeFlyFrame(float dt) {
    if ((gFirstPersonFlags & kFirstPersonAny) != 0) {
        if (gPortFree.fly || gPortFree.flyWanted) {
            gPortFree.fly = gPortFree.flyWanted = false;
            PortFreeLetGoAll();
        }
        return false;
    }
    if (gPortFree.flyWanted && !gPortFree.fly) {
        gPortFree.fly = true;
        gPortFree.eye[0] = gCameraMatrix.m[3][0];
        gPortFree.eye[1] = gCameraMatrix.m[3][1];
        gPortFree.eye[2] = gCameraMatrix.m[3][2];
        gPortFree.flyPitch = gPortFree.flyPitchTarget = gCameraPitch;
        gPortFree.flyYaw = gPortFree.flyYawTarget = gCameraYaw;
        gPortFree.flyVelocity[0] = gPortFree.flyVelocity[1] = gPortFree.flyVelocity[2] = 0.0f;
        gPortFree.flyAhead = 0.0f;
        gCameraF5BB4[0] = gCameraF5BB4[1] = gCameraF5BB4[2] = 0.0f;
        gCameraTilt[0] = gCameraTilt[1] = 0.0f;
    } else if (!gPortFree.flyWanted && gPortFree.fly) {
        gPortFree.fly = false;
        PortFreeOrbitFromEye();
        gCameraPitch = gPortFree.pitchTarget;
        gCameraGroundHeight = DetermineHFieldHeight(gCameraTarget[0], gCameraTarget[2], 1);
        PortFreeClearPending();
        return false;
    }
    if (!gPortFree.fly) return false;

    const float factor = PortFreeSpeedFactor(PortFreeModifiersNow());
    const uint32_t held = gPortFree.held;
    auto down = [held](int which) { return (held & (1u << which)) != 0; };
    const uint32_t mode = gCameraModeA;
    // The view.
    const float invert = gPortFreeInvertLook ? -1.0f : 1.0f;
    float turn = 0.0f;
    if (mode & 8) turn += 1.0f;
    if (mode & 0x10) turn -= 1.0f;
    gPortFree.flyYawTarget += gPortFree.dYaw + turn * kPortFreeFlyTurnRate * dt * factor;
    float tilt = 0.0f;
    if (down(kPortFreeZ)) tilt -= 1.0f;
    if (down(kPortFreeX)) tilt += 1.0f;
    gPortFree.flyPitchTarget += gPortFree.dPitch + tilt * kPortFreeTiltRate * dt * factor * invert;
    gPortFree.flyPitchTarget = std::fmin(std::fmax(gPortFree.flyPitchTarget, kPortFreeFlyPitchUp), kPortFreePitchHigh);
    gPortFree.flyYaw = PortFreeEase(gPortFree.flyYaw, gPortFree.flyYawTarget, dt);
    gPortFree.flyPitch = PortFreeEase(gPortFree.flyPitch, gPortFree.flyPitchTarget, dt);
    SetLMatrixOrientationHi(&gCameraMatrix, gPortFree.flyPitch, gPortFree.flyYaw);

    // The move: forward along the matrix's third row, sideways along its first, up the world's.
    float forward = 0.0f;
    float right = 0.0f;
    float up = 0.0f;
    if (down(kPortFreeW) || (mode & 0x20) || Key(0xd)) forward += 1.0f;
    if (down(kPortFreeS) || (mode & 0x40) || Key(0xe)) forward -= 1.0f;
    if (down(kPortFreeD) || Key(0x10)) right += 1.0f;
    if (down(kPortFreeA) || Key(0xf)) right -= 1.0f;
    if (down(kPortFreeE) || down(kPortFreePgUp)) up += 1.0f;
    if (down(kPortFreeQ) || down(kPortFreePgDn)) up -= 1.0f;
    // TPW_PORT_FIX gamepad PortFreeFlyFrame | Mac: (none) | Port: the gamepad's left stick and triggers add their shares (PortFreePadFrame, include/PortFreeCamera.h) to the keys', within the keys' full speed | Why: fly mode from a gamepad; with no pad the shares are 0 and the keys' wish is the same
    forward = std::fmin(std::fmax(forward + gPortFreePad.fly[0], -1.0f), 1.0f);
    right = std::fmin(std::fmax(right + gPortFreePad.fly[1], -1.0f), 1.0f);
    up = std::fmin(std::fmax(up + gPortFreePad.fly[2], -1.0f), 1.0f);
    const float ahead[3] = {gCameraMatrix.m[2][0], gCameraMatrix.m[2][1], gCameraMatrix.m[2][2]};
    const float side[3] = {gCameraMatrix.m[0][0], gCameraMatrix.m[0][1], gCameraMatrix.m[0][2]};
    float move[3];
    PortFreeFlyMove(ahead, side, forward, right, up, kPortFreeFlySpeed * gPortFreeFlySpeed * gPortFree.flySpeedLive * factor, dt, move);
    float width = 0.0f;
    float depth = 0.0f;
    PortFreeMapSize(width, depth);
    float* eye = gPortFree.eye;
    eye[0] = std::fmin(std::fmax(eye[0] + move[0], -kPortFreeFlyMapMargin), width + kPortFreeFlyMapMargin);
    eye[1] = std::fmin(eye[1] + move[1], kPortFreeFlyCeiling);
    eye[2] = std::fmin(std::fmax(eye[2] + move[2], -kPortFreeFlyMapMargin), depth + kPortFreeFlyMapMargin);
    if (!gPortFreeThroughGround) eye[1] = std::fmax(eye[1], DetermineHFieldHeight(eye[0], eye[2], 1) + kPortFreeGroundMargin);
    PortFreeClearPending();

    // The matrix, as HandleCamera's end loads it.
    gCameraMatrix.m[3][0] = gCameraViewPoint.x = eye[0];
    gCameraMatrix.m[3][1] = gCameraViewPoint.y = eye[1];
    gCameraMatrix.m[3][2] = gCameraViewPoint.z = eye[2];
    gei_ViewMatrix->Load(gCameraMatrix);
    gCurrentCameraMatrix = &gCameraMatrix;
    std::memcpy(&gCameraMatrixB, &gCameraMatrix, sizeof(sMatrix));
    InvertMatrix(&gInverseCameraMatrix, gCurrentCameraMatrix);
    PortFreeOrbitFromEye();
    return true;
}

// TPW_PORT_FIX freecam PortFreeLowViewFrame | Mac: (none) | Port: with gPortFreeCamera on, outside first person, a view lower than kPortFreeLowEnter (25 degrees, back above kPortFreeLowLeave, 30) is a low view: gPortFreeLowView draws it as first person is drawn, and the visitors switch to their first-person sprites (back to the others above 30 degrees; first person's own switches are left alone); in first person, and with no park, no low view | Why: drawing at low angles, as SPEC asks
void PortFreeLowViewFrame(bool park) {
    const bool firstPerson = (gFirstPersonFlags & kFirstPersonAny) != 0;
    const float pitch = gPortFree.fly ? gPortFree.flyPitch : gCameraPitch;
    const bool low = park && !firstPerson && PortFreeLowViewAt(pitch, gPortFree.lowView);
    if (low != gPortFree.lowView) {
        gPortFree.lowView = low;
        if (!firstPerson) {
            if (low) ESP_SwitchToFirstPersonSprites();
            else ESP_SwitchToThirdPersonSprites();
        }
    }
    gPortFreeLowView = low;
}

// TPW_PORT_FIX mods KeepFromTunnelWalls | Mac: (none: the walk stops on the side of a closed square, where a tunnel's wall stands) | Port: TPW_MOD_HOOK tpi_worlds, on a bridge or tunnel square of the TPI worlds first person's eye keeps tpw::kTpiFirstPersonAside from each closed side, moved there no faster than twice the walk | Why: the view went through the tunnels' walls | Off: nothing
void KeepFromTunnelWalls(float reach) {
    if (!tpw::TpiWorldInPlay()) return;
    const uint16_t id = tpw::TpiCellAt(gCameraPosition[0], gCameraPosition[2]);
    if (id == 0) return;
    const CMapCell* const cell = reinterpret_cast<const CMapCell*>(reinterpret_cast<const uint8_t*>(gWorldMap) + (static_cast<int32_t>(id) - 1) * 0x44);
    const int roof = tpw::TpiWalkerRoof(tpw::gTpiFirstPersonRoof, id);
    if (!tpw::TpiIsFootbridge(tpw::TpiWalkerCell(static_cast<int32_t>(cell->mType), cell->mFlags, id, roof))) return;
    const uint8_t x = static_cast<uint8_t>((id - 1) & 127), z = static_cast<uint8_t>((id - 1) >> 7);
    const auto closed = [&](uint8_t direction) { return MAP_wall_in_way(x, z, direction, WalkMode(x, z)) != 0; };
    gCameraPosition[0] = tpw::TpiFirstPersonAside(gCameraPosition[0], x, closed(3), closed(1), reach);
    gCameraPosition[2] = tpw::TpiFirstPersonAside(gCameraPosition[2], z, closed(0), closed(2), reach);
}

}  // namespace

void HandleCamera() {
    const uint32_t isometric = static_cast<uint8_t>(gPlayerSettings.mCurrent.mIsometricOn);
    // TPW_PORT_FIX freecam HandleCamera | Mac: (none) | Port: with gPortFreeCamera on, no low view outside the park (PortFreeLowViewFrame); gPortExternalView says whether the island screen's camera is the view | Why: the lobby is never drawn as a low view, nor with the Free camera's other drawing changes (gPortExternalView)
    gPortExternalView = HandleExternalCamera();
    if (gPortExternalView) {
        if (gPortFreeCamera) PortFreeLowViewFrame(false);
        return;
    }
    // TPW_PORT_FIX mods HandleCamera | Mac: (none) | Port: TPW_MOD_HOOK guest_inspector (gModGuestInspector): the camera looks at the pinned visitor every frame (FollowPinnedGuest, src/game/ui/GuestInspector.cpp) | Why: tpw-mods guest-inspector, contributed by CornyDonkeh
    if (gModGuestInspector) FollowPinnedGuest();

    const uint32_t now = static_cast<uint32_t>(gClock.ReadFixed());
    bool firstFrame = false;
    if (gCameraF5AAC != 0) {
        firstFrame = true;
        if (isometric != 0) {
            // The first frame in the isometric view: the key yaw is made a multiple of a quarter turn.
            const float y = static_cast<float>(std::fmod(static_cast<double>(gCameraF5BF4), kHalfPiD));
            if (!(y < 0.0f)) {
                if (y > kQuarterPi) gCameraF5BF4 = gCameraF5BF4 + (kHalfPi - y);
                else gCameraF5BF4 = gCameraF5BF4 - y;
            } else if (!(y < -kQuarterPi)) {
                gCameraF5BF4 = gCameraF5BF4 - y;
            } else {
                gCameraF5BF4 = gCameraF5BF4 - (kHalfPi + y);
            }
        }
        gCameraF5AAC = 0;
    }
    // TPW_PORT_FIX framerate HandleCamera | Mac: the frame's time is the fixed clock's milliseconds since the last frame plus 1, at least 1 (so 1 a frame while the game is paused), and the pushed camera's velocity moves half way to the push, and the ground height under the target half way to the new one, once a frame | Port: the frame's time is the microseconds since the last frame, in milliseconds, with nothing added, and 0 on the first frame and while the game is paused; the velocity and the ground height move as far as that many halvings would in that time's steps (kPortFrameStepTime: the rest is kept 0.5 to that power) | Why: the added millisecond made every move of the camera faster the higher the frame rate (by 16% at 165 frames a second), and the halvings came once a frame; the camera keeps one pace at any frame rate, and stays still while the game is paused
    const uint64_t micros = SamsUtilities::UTimer::GetAbsolute();
    const uint64_t lastMicros = gCameraMicros;
    gCameraMicros = micros;
    float dt = 0.0f;
    if (!firstFrame && lastMicros != 0 && micros >= lastMicros && gClock.GetPauseFlag() == 0)
        dt = static_cast<float>(static_cast<double>(micros - lastMicros) / 1000.0);
    if (dt > 200.0f) dt = 100.0f;
    const float frames = dt * 1000.0f / static_cast<float>(kPortFrameStepTime);

    // A button that went down since the last frame remembers where the pointer was.
    if (gCameraModeB != gCameraModeA && (gCameraModeB & 4) == 0 && (gCameraModeA & 4) != 0) {
        std::memcpy(gCameraPointerAnchor, gPointerScreenXY, sizeof gCameraPointerAnchor);
    }
    gCameraModeA &= ~0x78u;
    if (Key(6) || Key(0x12)) gCameraModeA |= 8;
    if (Key(7) || Key(0x13)) gCameraModeA |= 0x10;
    if (Key(0) || Key(0x15)) gCameraModeA |= 0x20;
    if (Key(1) || Key(0x16)) gCameraModeA |= 0x40;

    float f30 = 0.0f;
    float f31 = 0.0f;   // a first-person view's key pitch
    if ((gFirstPersonFlags & 0x16) != 0) {
        f31 = 0.0f;
        if ((gFirstPersonFlags & 0x3c) == 0) {
            const uint32_t mode = gCameraModeA;
            if (mode & 8) gCameraF5BF4 = ppc_fnmsubs(kK0012, dt, gCameraF5BF4);
            if (mode & 0x10) gCameraF5BF4 = ppc_fmadds(kK0012, dt, gCameraF5BF4);
            if (mode & 0x40) f31 = f31 + Bits(0xbdcccccdu);
            if (mode & 0x20) f31 = f31 + Bits(0x3dcccccdu);
        }
    } else {
        if (isometric != 0) {
            const uint32_t mode = gCameraModeA;
            if ((mode & 8) && !(gCameraModeB & 8)) gCameraF5BF4 = gCameraF5BF4 + kHalfPi;
            if ((mode & 0x10) && !(gCameraModeB & 0x10)) gCameraF5BF4 = gCameraF5BF4 - kHalfPi;
        } else {
            const uint32_t mode = gCameraModeA;
            if (mode & 8) gCameraF5BF4 = ppc_fmadds(kK0002, dt, gCameraF5BF4);
            if (mode & 0x10) gCameraF5BF4 = ppc_fnmsubs(kK0002, dt, gCameraF5BF4);
        }
        const uint32_t mode = gCameraModeA;
        if (mode & 0x40) gCameraF68 = ppc_fmadds(kK005, dt, gCameraF68);
        if (mode & 0x20) gCameraF68 = ppc_fnmsubs(kK005, dt, gCameraF68);
    }

    if (gCameraModeA & 0x100) {
        // Reset: the home zoom, no key yaw, the home position.
        gCameraF68 = Bits(0x42dc0000u);
        gCameraF5BF4 = 0.0f;
        std::memcpy(gCameraPosition, gCameraStartPosition, sizeof gCameraPosition);
        gCameraModeA &= ~0x100u;
        gFirstPersonFlags &= ~0x1000u;
        // TPW_PORT_FIX freecam HandleCamera | Mac: (none) | Port: the reset also puts the free camera's tilt back to the original's for the home zoom, and ends fly mode | Why: Home resets the Free camera, and returns from fly mode to the orbit, as SPEC asks
        gPortFree.pitchTarget = -1.0f;
        if (gPortFree.fly || gPortFree.flyWanted) {
            gPortFree.fly = gPortFree.flyWanted = false;
            PortFreeLetGoAll();
            PortFreeClearPending();
        }
    }
    gCameraModeB = gCameraModeA;
    // TPW_PORT_FIX gamepad HandleCamera | Mac: (none) | Port: with gPortFreeCamera on, the gamepad's sticks and triggers are this frame's input first (PortFreePadFrame, include/PortFreeCamera.h), as the deltas the wheel and the drags write | Why: the Free camera from a gamepad; with no pad, or the launcher's Gamepad off, it adds nothing
    if (gPortFreeCamera) PortFreePadFrame(dt);
    // TPW_PORT_FIX freecam HandleCamera | Mac: (none) | Port: with gPortFreeCamera on, fly mode's frame (PortFreeFlyFrame), which builds the camera itself, or else the free camera's input for this frame (PortFreeOrbitInput) | Why: the Free camera's orbit and fly mode, as SPEC asks; with the setting off nothing runs
    if (gPortFreeCamera) {
        if (PortFreeFlyFrame(dt)) {
            gCameraClockStamp = now;
            PortFreeLowViewFrame(true);
            return;
        }
        PortFreeOrbitInput(dt);
    }

    // The pointer's offset from the middle of the game window, in half windows (up is positive).
    float f28 = (gPointerScreenXY[0] - gGameWindowCentreX) / gGameWindowHalfWidth;
    float f27 = (-(gPointerScreenXY[1] - gGameWindowCentreY)) / gGameWindowHalfHeight;
    // TPW_PORT_FIX pointerleave HandleCamera | Mac: (none: the game filled the screen, and its pointer never left it) | Port: while the pointer is out of the game's window (gUIPointerOut) its offset is the middle of the window | Why: the pointer's last place, clamped to the window's edge, still pushed the camera where the edge scroll's bit does not stop it: a camera key (keypad 8 or 2, or W and S with "W A S D move the camera") scrolled diagonally toward that edge, and a first-person view kept turning (reported by slappyhead; contributed by samueleagle91, tpw-port PR #126)
    if (gUIPointerOut) f28 = f27 = 0.0f;
    int32_t edge;       // the pointer is at a window edge with edge scrolling on
    int32_t firstOk;    // a first-person view that is not held back
    int32_t keyScroll = 0;
    // TPW_PORT_FIX androidcamera HandleCamera | Mac: the keys and the pointer push the park's camera | Port: on Android the right stick or the touch screen's camera control pushes it too, in the camera keys' axes (tpw::mobile::CameraAxes, include/mobile_hooks.h), and only while it is pushed; elsewhere the stick reads 0 and nothing changes | Why: a phone or tablet has no camera keys and no pointer at the screen's edge; contributed by mario910 (tpw-port PR #135)
    float stickX, stickY;
    tpw::mobile::CameraAxes(stickX, stickY);
    if ((gFirstPersonFlags & 0x16) != 0) {
        edge = 0;
        firstOk = (gFirstPersonFlags & 0x800) == 0 ? 1 : 0;
    } else {
        if ((gTPWFlags & 8) != 0 && (gFirstPersonFlags & 0x100) == 0 &&
            (f28 < Bits(0xbf6e147bu) || f28 > Bits(0x3f6e147bu) || f27 < Bits(0xbf6e147bu) || f27 > Bits(0x3f6e147bu))) {
            edge = 1;
        } else {
            edge = 0;
        }
        firstOk = 0;
        if (Key(0xd) || Key(0xe) || Key(0xf) || Key(0x10)) keyScroll = 1;
        if (stickX != 0.0f || stickY != 0.0f) keyScroll = 1;   // androidcamera: the stick scrolls as the keys do
    }

    // Which sides of the map the position is outside of: 1 x < 0, 4 z < 0, 2 x past the end, 8 z past the end.
    uint32_t bounds = 0;
    {
        const sHField* field = gHeightfieldHeader->mHField;
        const float width = field->mF08[2] * static_cast<float>(field->mF18[0]);
        const float depth = field->mF08[3] * static_cast<float>(field->mF18[1]);
        const float px = gCameraPosition[0];
        const float pz = gCameraPosition[2];
        if (px < 0.0f) bounds |= 1;
        if (pz < 0.0f) bounds |= 4;
        if (px > width) bounds |= 2;
        if (pz > depth) bounds |= 8;
    }

    float* const vel = gCameraF5BB4;
    if ((gCameraModeA & 4) == 0 && edge == 0 && firstOk == 0 && keyScroll == 0) {
        // Path A: nothing pushes the camera. The velocity dies away and the yaw eases towards the key yaw.
        const float scale = ppc_fmadds(kK001, dt, 1.0f);
        vel[0] = vel[0] / scale;
        vel[1] = vel[1] / scale;
        vel[2] = vel[2] / scale;
        const float target = gCameraF5BF4;
        float f3;
        if (isometric != 0) {
            const float least = gCameraYawRateIso < dt ? gCameraYawRateIso : dt;
            f3 = least / Bits(0x43480000u);
        } else {
            const float least = gCameraYawRate < dt ? gCameraYawRate : dt;
            f3 = least / Bits(0x430c0000u);
        }
        gCameraYaw = ppc_fmadds(gCameraYaw, 1.0f - f3, target * f3);
        if (static_cast<float>(std::fabs(static_cast<double>(gCameraYaw) - static_cast<double>(target))) < gCameraYawSnap) gCameraYaw = target;
    } else {
        // Path B: something pushes the camera: f30 sideways, f31 forward (or up the screen).
        if ((gFirstPersonFlags & 0x16) != 0) {
            f30 = 0.0f;
            if ((gFirstPersonFlags & 0x3c) != 0) {
                if (f28 < Bits(0xbe4ccccdu)) gFirstPersonTurn = Bits(0x40600000u) * (f28 - Bits(0xbe4ccccdu));
                else if (f28 > Bits(0x3e4ccccdu)) gFirstPersonTurn = Bits(0x40600000u) * (f28 - Bits(0x3e4ccccdu));
                else gFirstPersonTurn = f30;
            } else {
                if (f28 < Bits(0xbecccccdu)) gFirstPersonTurn = Bits(0x40000000u) * (f28 - Bits(0xbecccccdu));
                else if (f28 > Bits(0x3ecccccdu)) gFirstPersonTurn = Bits(0x40000000u) * (f28 - Bits(0x3ecccccdu));
                else gFirstPersonTurn = f30;
            }
            if (f27 < Bits(0xbecccccdu)) gFirstPersonPitch = (-f27) - Bits(0x3ecccccdu);
            else if (f27 > Bits(0x3e4ccccdu)) gFirstPersonPitch = Bits(0x3f99999au) * (Bits(0x3e4ccccdu) - f27);
            else gFirstPersonPitch = 0.0f;
            if ((gCameraModeA & 4) != 0 && (gFirstPersonFlags & 0x3c) == 0) f31 = f31 + Bits(0x3dcccccdu);
        } else {
            const bool rmbOff = gPlayerSettings.mCurrent.mRMBScrollOn == 0;
            if ((gCameraModeA & 4) != 0 && !rmbOff) {
                gFirstPersonFlags &= ~0x1000u;
                f30 = f28;
                f31 = f27;
            } else {
                f30 = 0.0f;
                f31 = f30;
                if (!rmbOff) {
                    f28 = f30;
                    f27 = f30;
                }
                if (Key(0xd)) f27 = 1.0f;
                if (Key(0xe)) f27 = -1.0f;
                if (Key(0xf)) f28 = -1.0f;
                if (Key(0x10)) f28 = 1.0f;
                if (f28 < Bits(0xbf6e147bu)) {
                    f30 = f28 - Bits(0xbf6e147bu);
                    gFirstPersonFlags &= ~0x1000u;
                    f30 = Bits(0x41200000u) * f30;
                } else if (f28 > Bits(0x3f6e147bu)) {
                    f30 = f28 - Bits(0x3f6e147bu);
                    gFirstPersonFlags &= ~0x1000u;
                    f30 = Bits(0x41200000u) * f30;
                }
                if (f27 < Bits(0xbf6e147bu)) {
                    f31 = f27 - Bits(0xbf6e147bu);
                    gFirstPersonFlags &= ~0x1000u;
                    f31 = Bits(0x41200000u) * f31;
                } else if (f27 > Bits(0x3f6e147bu)) {
                    f31 = f27 - Bits(0x3f6e147bu);
                    gFirstPersonFlags &= ~0x1000u;
                    f31 = Bits(0x41200000u) * f31;
                }
            }
        }

        if ((gFirstPersonFlags & 0x16) != 0) {
            if ((gFirstPersonFlags & 0x3c) == 0) {
                // Walking: the key yaw turns with the pointer, and the push is turned by it.
                const float turnStep = kK0012 * gFirstPersonTurn;
                gCameraF5BF4 = ppc_fmadds(turnStep, dt, gCameraF5BF4);
                const float s = static_cast<float>(std::sin(static_cast<double>(gCameraF5BF4)));
                const float c = static_cast<float>(std::cos(static_cast<double>(gCameraF5BF4)));
                const float a = f31 * s;
                const float n = ppc_fneg(f30);
                const float b = f31 * c;
                f30 = ppc_fmadds(f30, c, a);
                f31 = ppc_fmadds(n, s, b);
            }
            gCameraYaw = gCameraF5BF4;
        } else {
            // androidcamera: the stick's push, in the camera keys' axes (only when it is pushed, so a stick at rest
            // leaves the keys' push as it is)
            if (stickX != 0.0f || stickY != 0.0f) {
                f30 += stickX * 0.7f;
                f31 -= stickY * 0.7f;
                gFirstPersonFlags &= ~0x1000u;
            }
            const float target = gCameraF5BF4;
            float f3;
            if (isometric != 0) {
                const float least = gCameraYawRateIso < dt ? gCameraYawRateIso : dt;
                f3 = least / Bits(0x43480000u);
            } else {
                const float least = gCameraYawRate < dt ? gCameraYawRate : dt;
                f3 = least / Bits(0x430c0000u);
            }
            gCameraYaw = ppc_fmadds(gCameraYaw, 1.0f - f3, target * f3);
            if (static_cast<float>(std::fabs(static_cast<double>(gCameraYaw) - static_cast<double>(target))) < gCameraYawSnap) gCameraYaw = target;
            const float s = static_cast<float>(std::sin(static_cast<double>(gCameraYaw)));
            const float c = static_cast<float>(std::cos(static_cast<double>(gCameraYaw)));
            const float a = f31 * s;
            const float n = ppc_fneg(f30);
            const float b = f31 * c;
            f30 = ppc_fmadds(f30, c, a);
            f31 = ppc_fmadds(n, s, b);
        }

        // The push changes the velocity, which is halved each frame; against a map edge a velocity that points out decays instead.
        const float root = static_cast<float>(std::sqrt(static_cast<double>(gCameraF68)));
        const float f3 = kK002 * root;
        const float oldX = vel[0];
        const float oldZ = vel[2];
        // TPW_PORT_FIX framerate HandleCamera | Mac: the pushed camera's velocity moves half way to the push once a frame | Port: it moves as far as that many halvings would in the frame's steps (kPortFrameStepTime), as the frame's time above | Why: the halvings came once a frame; the camera keeps one pace at any frame rate
        {   // the halving settles on the push itself (f30 f3, f31 f3); the rest is halved `frames` times
            // ((vel + push * share) * keep is that; at one step share is exactly 1, the Mac's (vel + push) * 0.5)
            const float keep = std::pow(0.5f, frames);
            const float share = (1.0f - keep) / keep;
            vel[0] = ppc_fmadds(f30 * share, f3, vel[0]) * keep;
            vel[2] = ppc_fmadds(f31 * share, f3, vel[2]) * keep;
        }
        vel[1] = 0.0f;
        if ((bounds & 1) != 0 && vel[0] < 0.0f) vel[0] = oldX / ppc_fmadds(kK001, dt, 1.0f);
        if ((bounds & 4) != 0 && vel[2] < 0.0f) vel[2] = oldZ / ppc_fmadds(kK001, dt, 1.0f);
        if ((bounds & 2) != 0 && vel[0] > 0.0f) vel[0] = oldX / ppc_fmadds(kK001, dt, 1.0f);
        if ((bounds & 8) != 0 && vel[2] > 0.0f) vel[2] = oldZ / ppc_fmadds(kK001, dt, 1.0f);
    }

    // A velocity this small in all three axes is nothing.
    if (static_cast<float>(std::fabs(static_cast<double>(vel[0]))) < gCameraStopSpeed &&
        static_cast<float>(std::fabs(static_cast<double>(vel[1]))) < gCameraStopSpeed &&
        static_cast<float>(std::fabs(static_cast<double>(vel[2]))) < gCameraStopSpeed) {
        vel[0] = 0.0f;
        vel[1] = 0.0f;
        vel[2] = 0.0f;
    }

    // The move. Walking on the ground goes grid square by grid square (the ground and the rides can stop it); the rest just adds.
    if ((gFirstPersonFlags & 0x16) != 0 && (gFirstPersonFlags & 0x3c) == 0) {
        s3DPoint step;
        step.x = vel[0] * dt;
        step.y = vel[1] * dt;
        step.z = vel[2] * dt;
        float* const parts[3] = {&step.x, &step.y, &step.z};
        for (float* part : parts) {
            if (*part >= Bits(0xb8d1b717u) && *part <= Bits(0x38d1b717u)) *part = 0.0f;
        }
        if (step.x != 0.0f || step.z != 0.0f) {
            s3DPoint out;
            out.x = out.y = out.z = 0.0f;
            // TPW_PORT_FIX mods HandleCamera | Mac: (none) | Port: TPW_MOD_HOOK tpi_worlds, the length of this frame's walk, for KeepFromTunnelWalls below | Why: the walk below uses the step up | Off: nothing
            const float walked = std::sqrt(step.x * step.x + step.z * step.z);
            int32_t more;
            do {
                more = GetNextGridsquare(AsPoint(gCameraPosition), &step, &out);
                if (RideRideIfRequired(&out) != 0) more = 0;
                // TPW_PORT_FIX mods HandleCamera | Mac: (no layers) | Port: TPW_MOD_HOOK tpi_worlds, each square's step keeps first person's layer on the Arabian tunnel's covered cells (tpw::TpiFirstPersonStep, a guest's rule) | Why: see GetNextGridsquare | Off: nothing
                tpw::TpiFirstPersonStep(gCameraPosition[0], gCameraPosition[2], out.x, out.z);
                std::memcpy(gCameraPosition, &out, sizeof out);
            } while (more != 0);
            // TPW_PORT_FIX mods HandleCamera | Mac: (none) | Port: TPW_MOD_HOOK tpi_worlds, the eye kept from the walls of the TPI worlds' tunnels (KeepFromTunnelWalls) | Why: see there | Off: nothing
            KeepFromTunnelWalls(2.0f * walked);
        }
    } else {
        gCameraPosition[0] = ppc_fmadds(vel[0], dt, gCameraPosition[0]);
        gCameraPosition[2] = ppc_fmadds(vel[2], dt, gCameraPosition[2]);
    }

    // TPW_PORT_FIX smoothzoom HandleCamera | Mac: (none: the wheel set the zoom at once) | Port: the wheel's zoom moves on (WheelZoom), before the zoom limits | Why: smooth wheel zoom toward the pointer, as an opt-in; contributed by samueleagle91 (tpw-port PR #20)
    WheelZoom(dt);
    if ((gCameraModeA & 0x80) != 0) {
        if (gCameraWideZoomOnce == 0) {
            gCameraWideZoomMin = Bits(0x42200000u);
            gCameraWideZoomOnce = 1;
        }
        if (gCameraWideZoomMaxOnce == 0) {
            gCameraWideZoomMax = Bits(0x43960000u);
            gCameraWideZoomMaxOnce = 1;
        }
        // TPW_PORT_FIX freecam HandleCamera | Mac: the park view's zoom is kept within 70 and 130 (40 and 300 with the hidden full zoom out) | Port: with gPortFreeCamera on, within kPortFreeZoomIn (25) and kPortFreeZoomOut (500), whatever the hidden mode | Why: the Free camera zooms further in and out, as SPEC asks
        if (gPortFreeCamera) {
            if (gCameraF68 < kPortFreeZoomIn) gCameraF68 = kPortFreeZoomIn;
            else if (gCameraF68 > kPortFreeZoomOut) gCameraF68 = kPortFreeZoomOut;
        } else
        if ((gCameraModeA & 0x200) != 0) {
            if (gCameraF68 < gCameraWideZoomMin) gCameraF68 = gCameraWideZoomMin;
            else if (gCameraF68 > gCameraWideZoomMax) gCameraF68 = gCameraWideZoomMax;
        } else {
            // TPW_PORT_FIX farzoom HandleCamera | Mac: the park view's zoom is kept within 70 and 130 (40 and 300 with the hidden full zoom out, AllowFullCameraZoomout) | Port: with the launcher's "Zoom out further" on (gPortFarZoom, off by default), within 70 and kPortFarZoomOut (800); the hidden full zoom out as on the Mac | Why: a player can see more of the park at once, as an opt-in that keeps the original's limit by default; the nearest zoom stays the original's
            const float farthest = gPortFarZoom ? kPortFarZoomOut : Bits(0x43020000u);
            if (gCameraF68 < Bits(0x428c0000u)) gCameraF68 = Bits(0x428c0000u);
            else if (gCameraF68 > farthest) gCameraF68 = farthest;
        }
    }
    std::memcpy(gCameraTarget, gCameraPosition, sizeof gCameraTarget);

    // The view point: where the camera is relative to the target (x +0, y +4, z +8 of gCameraViewPoint).
    if ((gFirstPersonFlags & 0x16) != 0) {
        if (gCameraWalkOnce == 0) {
            gCameraF59FC = 0.0f;
            gCameraWalkOnce = 1;
        }
        gCameraViewPoint.x = 0.0f;
        gCameraViewPoint.z = 0.0f;
        float f26 = 0.0f;   // not set in the original when there is no height field (a stale register); 0 here
        float f25 = 0.0f;
        const tag_sM3D2Header* header = gHeightfieldHeader;
        if (header != nullptr && header->mHField != nullptr && header->mHField->mHeights != nullptr &&
            header->mHField->mQuads != nullptr && (gFirstPersonFlags & 0x3c) == 0) {
            f26 = gCameraTarget[0] + gCameraViewPoint.x;
            f25 = gCameraTarget[2] + gCameraViewPoint.z;
        }
        if ((gFirstPersonFlags & 0x3c) == 0) {
            // TPW_PORT_FIX mods HandleCamera | Mac: the eye 5 over the ground | Port: TPW_MOD_HOOK tpi_worlds, 5 over the tunnel floor (TpiTunnelFloorHeightQuick) while first person walks the Arabian tunnel's route under the cleared top | Why: the top's ground is over the route there, twenty units higher | Off: the ground
            if (tpw::TpiFirstPersonUnderTop(f26, f25))
                gCameraViewPoint.y = Bits(0x40a00000u) + TpiTunnelFloorHeightQuick(f26, f25);
            else
            gCameraViewPoint.y = Bits(0x40a00000u) + DetermineHFieldHeight(f26, f25, 1);
        }
    } else {
        gCameraViewPoint.x = 0.0f;
        gCameraViewPoint.y = 0.0f;
        gCameraViewPoint.z = -gCameraF68;
        const float f4 = gCameraF68 - Bits(0x428c0000u);
        const float t = f4 / Bits(0x42700000u);
        // TPW_PORT_FIX freecam HandleCamera | Mac: the tilt comes from the zoom (a quarter turn's half at 70, 1.134464 at 130) | Port: with gPortFreeCamera on, the tilt eases to its own target (PortFreeOrbitInput) as the yaw eases | Why: the Free camera's tilt is free and no longer tied to the zoom, as SPEC asks
        if (gPortFreeCamera) {
            gCameraPitch = PortFreeEase(gCameraPitch, gPortFree.pitchTarget, dt);
        } else {
        gCameraPitch = ppc_fmadds(kQuarterPi, 1.0f - t, kOneAndAHalfPitch * t);
        gCameraPitch = gCameraPitch >= gCameraPitchMin ? gCameraPitch : gCameraPitchMin;
        gCameraPitch = gCameraPitchMax >= gCameraPitch ? gCameraPitch : gCameraPitchMax;
        }
        const float s = static_cast<float>(std::sin(static_cast<double>(gCameraPitch)));
        const float c = static_cast<float>(std::cos(static_cast<double>(gCameraPitch)));
        const float y = gCameraViewPoint.y;
        const float z = gCameraViewPoint.z;
        gCameraViewPoint.y = ppc_fmsubs(y, c, z * s);
        gCameraViewPoint.z = ppc_fmadds(y, s, z * c);
        // The ground under the target, averaged with the last frame's, lifts the view point.
        {   // as the velocity above: the rest of the way is halved `frames` times
            const float ground = DetermineHFieldHeight(gCameraTarget[0], gCameraTarget[2], 1);
            const float keep = std::pow(0.5f, frames);
            gCameraGroundHeight = (gCameraGroundHeight + ground * ((1.0f - keep) / keep)) * keep;
        }
        gCameraViewPoint.y = gCameraViewPoint.y + gCameraGroundHeight;
        // TPW_PORT_FIX freecam HandleCamera | Mac: (none: its tilts never bring the eye near the ground) | Port: with gPortFreeCamera on, the tilt rises as far as it must to keep the eye kPortFreeGroundMargin above the ground under it (PortFreeFloorPitch), and the view point is worked again with it | Why: the Free camera never goes below the ground, as SPEC asks
        if (gPortFreeCamera) {
            const float floor = PortFreeFloorPitch(gCameraPitch, gCameraYaw, gCameraF68, gCameraTarget[0], gCameraGroundHeight + gCameraTarget[1],
                                                   gCameraTarget[2], [](float gx, float gz) { return DetermineHFieldHeight(gx, gz, 1); });
            if (floor > gCameraPitch) {
                gCameraPitch = floor;
                gCameraViewPoint.y = gCameraF68 * std::sin(floor) + gCameraGroundHeight;
                gCameraViewPoint.z = -(gCameraF68 * std::cos(floor));
            }
        }
        // The tilt from the velocity: the square root of its size, scaled.
        if (vel[0] < 0.0f) {
            const float root = static_cast<float>(std::sqrt(100.0 * static_cast<double>(-vel[0])));
            gCameraTilt[0] = ppc_fneg(root / Bits(0x43480000u) - kK0001);
            gCameraTilt[0] = gCameraTilt[0] < gCameraTiltMinX ? gCameraTilt[0] : gCameraTiltMinX;
        } else {
            const float root = static_cast<float>(std::sqrt(100.0 * static_cast<double>(vel[0])));
            gCameraTilt[0] = root / Bits(0x43480000u) - kK0001;
            gCameraTilt[0] = gCameraTiltMaxX < gCameraTilt[0] ? gCameraTilt[0] : gCameraTiltMaxX;
        }
        if (vel[2] < 0.0f) {
            const float root = static_cast<float>(std::sqrt(100.0 * static_cast<double>(-vel[2])));
            gCameraTilt[1] = ppc_fneg(root / Bits(0xc3480000u) - kK0001);
            gCameraTilt[1] = gCameraTilt[1] < gCameraTiltMinZ ? gCameraTilt[1] : gCameraTiltMinZ;
        } else {
            const float root = static_cast<float>(std::sqrt(100.0 * static_cast<double>(vel[2])));
            gCameraTilt[1] = root / Bits(0xc3480000u) - kK0001;
            gCameraTilt[1] = gCameraTiltMaxZ < gCameraTilt[1] ? gCameraTilt[1] : gCameraTiltMaxZ;
        }
    }

    // The view point turned by the yaw and moved to the target.
    {
        const float s = static_cast<float>(std::sin(static_cast<double>(gCameraYaw)));
        const float c = static_cast<float>(std::cos(static_cast<double>(gCameraYaw)));
        const float x = gCameraViewPoint.x;
        const float n = ppc_fneg(x);
        gCameraViewPoint.x = ppc_fmadds(x, c, gCameraViewPoint.z * s);
        gCameraViewPoint.z = ppc_fmadds(n, s, gCameraViewPoint.z * c);
        gCameraViewPoint.x = gCameraViewPoint.x + gCameraTarget[0];
        gCameraViewPoint.y = gCameraViewPoint.y + gCameraTarget[1];
        gCameraViewPoint.z = gCameraViewPoint.z + gCameraTarget[2];
    }

    // The camera matrix.
    if ((gFirstPersonFlags & 0x16) != 0) {
        if ((gFirstPersonFlags & 0x3c) != 0) {
            // Riding: the ride's matrix, bumped by the ride, then turned by the pointer.
            std::memcpy(&gCameraMatrix, gFirstPersonRideMatrix, sizeof(sMatrix));
            ApplyHeadsOnRidesBumpage(gFirstPersonRideMatrix, &gCameraMatrixA, dt, &gCameraMatrix);
            std::memcpy(&gCameraMatrixA, gFirstPersonRideMatrix, sizeof(sMatrix));
            sMatrix local;
            SetMatrixIdentity(&local);
            float angles[2] = {gFirstPersonPitch, gFirstPersonTurn};
            RotateLMatrixXYZNoTrans(&local, kRotateXY, angles);
            CombineMatricesNoWDest2nd(&local, &gCameraMatrix);
        } else {
            SetLMatrixOrientationHi(&gCameraMatrix, gFirstPersonPitch, gCameraYaw);
        }
    } else {
        SetLMatrixOrientationHi(&gCameraMatrix, gCameraPitch, gCameraYaw);
        RotateLMatrixXYZNoTransHi(&gCameraMatrix, kRotateZX, gCameraTilt);
    }
    if ((gFirstPersonFlags & 0x3c) != 0) {
        gCameraMatrix.m[3][0] = gFirstPersonRideMatrix->m[3][0];
        gCameraMatrix.m[3][1] = gFirstPersonRideMatrix->m[3][1];
        gCameraMatrix.m[3][2] = gFirstPersonRideMatrix->m[3][2];
    } else {
        gCameraMatrix.m[3][0] = gCameraViewPoint.x;
        gCameraMatrix.m[3][1] = gCameraViewPoint.y;
        gCameraMatrix.m[3][2] = gCameraViewPoint.z;
    }
    if (MatrixDifferenceTiny(&gCameraMatrix, &gCameraMatrixB) == 0) {
        gei_ViewMatrix->Load(gCameraMatrix);
    } else {
        gCameraF5BF4 = static_cast<float>(std::fmod(static_cast<double>(gCameraF5BF4), kTwoPiD));
        gCameraYaw = static_cast<float>(std::fmod(static_cast<double>(gCameraYaw), kTwoPiD));
    }
    gCurrentCameraMatrix = &gCameraMatrix;
    std::memcpy(&gCameraMatrixB, &gCameraMatrix, sizeof(sMatrix));
    gCameraClockStamp = now;
    InvertMatrix(&gInverseCameraMatrix, gCurrentCameraMatrix);
    // TPW_PORT_FIX freecam HandleCamera | Mac: (none) | Port: with gPortFreeCamera on, the low view for this frame (PortFreeLowViewFrame) | Why: drawing at low angles, as SPEC asks
    if (gPortFreeCamera) PortFreeLowViewFrame(true);
}

int32_t SaveCamera(void* file) {
    uint32_t count = 0;
    // TPW_PORT_FIX freecam SaveCamera | Mac: the zoom and the key yaw are written as they are | Port: with gPortFreeCamera on, the zoom is written within the original's 70 to 130 and, with Isometric on, the key yaw at its nearest quarter turn (PortFreeSaveZoom, PortFreeIsoYaw); both are put back after | Why: a save made with the Free camera loads in the original unchanged, as SPEC asks
    struct PutBack {
        bool on;
        float zoom;
        float yaw;
        ~PutBack() {
            if (!on) return;
            gCameraF68 = zoom;
            gCameraF5BF4 = yaw;
        }
    } putBack{gPortFreeCamera, gCameraF68, gCameraF5BF4};
    if (gPortFreeCamera) {
        gCameraF68 = PortFreeSaveZoom(gCameraF68);
        if (gPlayerSettings.mCurrent.mIsometricOn) gCameraF5BF4 = PortFreeIsoYaw(gCameraF5BF4);
    }
    SwapWords(&gCameraF68, 1);
    LbFile_Write(file, &gCameraF68, 4, &count);
    SwapWords(&gCameraF68, 1);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    SwapWords(&gCameraF5BF4, 1);
    LbFile_Write(file, &gCameraF5BF4, 4, &count);
    SwapWords(&gCameraF5BF4, 1);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    SwapWords(&gFirstPersonFlags, 1);
    LbFile_Write(file, &gFirstPersonFlags, 4, &count);
    SwapWords(&gFirstPersonFlags, 1);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    SwapWords(gCameraPosition, 3);
    LbFile_Write(file, gCameraPosition, 12, &count);
    SwapWords(gCameraPosition, 3);
    if (count / 12 != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    SwapWords(gCameraSavedPosition, 3);
    LbFile_Write(file, gCameraSavedPosition, 12, &count);
    SwapWords(gCameraSavedPosition, 3);
    if (count / 12 != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    SwapWords(&gCameraSavedYaw, 1);
    LbFile_Write(file, &gCameraSavedYaw, 4, &count);
    SwapWords(&gCameraSavedYaw, 1);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    return 1;
}

int32_t LoadCamera(void* file) {
    uint32_t count = 0;
    LbFile_Read(file, &gCameraF68, 4, &count);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    SwapWords(&gCameraF68, 1);
    LbFile_Read(file, &gCameraF5BF4, 4, &count);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    SwapWords(&gCameraF5BF4, 1);
    LbFile_Read(file, &gFirstPersonFlags, 4, &count);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    SwapWords(&gFirstPersonFlags, 1);
    LbFile_Read(file, gCameraPosition, 12, &count);
    SwapWords(gCameraPosition, 3);
    if (count / 12 != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    LbFile_Read(file, gCameraSavedPosition, 12, &count);
    SwapWords(gCameraSavedPosition, 3);
    if (count / 12 != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    LbFile_Read(file, &gCameraSavedYaw, 4, &count);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    SwapWords(&gCameraSavedYaw, 1);
    gFirstPersonFlags = 0;
    // TPW_PORT_FIX freecam LoadCamera | Mac: (none) | Port: a loaded park starts in the orbit at the original's tilt for its zoom (with gPortFreeCamera on: fly mode ends) | Why: the Free camera's state belongs to the park it was in
    if (gPortFreeCamera) {
        gPortFree.pitchTarget = -1.0f;
        gPortFree.fly = gPortFree.flyWanted = false;
        PortFreeClearPending();
    }
    gCameraYaw = gCameraF5BF4;
    if (gPlayerSettings.mCurrent.mIsometricOn) {
        const float f = static_cast<float>(std::fmod(static_cast<double>(gCameraF5BF4), kHalfPiD_2));
        if (!(f < 0.0f)) {
            if (!(f > kQuarterPi_2)) gCameraF5BF4 = gCameraF5BF4 - f;
            else gCameraF5BF4 = gCameraF5BF4 + (kHalfPi_2 - f);
        } else {
            if (!(f < -kQuarterPi_2)) gCameraF5BF4 = gCameraF5BF4 - f;
            else gCameraF5BF4 = gCameraF5BF4 - (kHalfPi_2 + f);
        }
    }
    return 1;
}

// 0x10032358. The original inlines the destruction of the embedded CLight (its virtual base CMapLinkBase
// vtable stores, which only rewrite vptrs and offsets) and then deletes the object when the hidden
// "delete storage" flag is positive. Both are what the compiler generates for the member destruction
// and for a delete expression, so the body is empty. The destructor is defined inline in
// include/TPAdvisor.h so every library that uses sAdvisorStore links.
