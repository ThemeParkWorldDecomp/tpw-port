// headless_park.h: a made-up park for a test program linked with the whole library: no game data, no window, no sound. The world
// is set up as CWorld::SetupNewLevel does it, with a made-up balance table and one made-up visitor sprite set, and without what
// the original reads from the disc (the gates, the lights, the level's shapes). Every cell of the 128 x 128 level is path, so a
// visitor let off the bus is in the park at once and walks about. Park() makes it; MakeBus() gives it a bus that always stands
// at its stop with open doors, so that the game's own arrivals (CArrival::CreatePeople) let the visitors in.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <filesystem>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "ActionRecorder.h"
#include "AdvisorQueue.h"
#include "AdvisorScoring.h"
#include "CMessageCentre.h"
#include "CMsgEvent.h"
#include "ESP_sprites.h"
#include "FS_MasterSave.h"
#include "FS_Online.h"
#include "GameSys.h"
#include "HFieldTextures.h"
#include "LLCellSystem.h"
#include "LargeCrowds.h"
#include "LevelSystems.h"
#include "MainBalance.h"
#include "MapCell.h"
#include "RideDB.h"
#include "SaveLoad.h"
#include "TPConfig.h"
#include "TPEngine.h"
#include "Text.h"
#include "ThingReceivers.h"
#include "TrackCell.h"
#include "Wavelet.h"
#include "World.h"
#include "WorldSavvy.h"
#include "analyser.h"
#include "bfl_ZLib.h"
#include "keyboard.h"
#include "m3d2.h"
#include "platform/arena.h"
#include "platform.h"
#include "rsse.h"
#include "tb_init_dependencies.h"
#include "tb_loaders.h"
#include "tb_printf_opengl.h"
#include "tb_sky.h"
#include "tb_starfield.h"

static int gFailures = 0, gStandIns = 0, gChecks = 0;
void tpw_stub_called(const char* name, bool, bool first) {
    if (first) std::printf("stand-in: %s\n", name);
    ++gStandIns;
}

static void Check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        ++gFailures;
    }
}

namespace headless {

using MapId = tag_IDX_TYPE<IDXTYPEUniqueNameMapId, uint16_t>;

constexpr int kLevelSide = 128;
constexpr int kPathCell = 1;
// The made-up bus: a row of the table that no thing reaches, outside the lists, so that it is neither counted nor run.
constexpr uint16_t kBusRow = kThingArrayLarge - 1;
constexpr int32_t kBusScript = 0x7001;

inline MapId Cell(int x, int y) { return MapId{static_cast<uint16_t>(x + (y << 7) + 1)}; }

inline void Slot(int slot, int32_t value) { gMainBalance.mValues[slot].mInteger = value; }

inline void FillBalance() {
    std::memset(&gMainBalance.mValues, 0, sizeof gMainBalance.mValues);
    Slot((0xc - 8) / 4, 50);      // a visitor's patience, and its spread
    Slot((0x10 - 8) / 4, 10);
    Slot((0x14 - 8) / 4, 10);
    Slot((0x9c - 8) / 4, 50);
    Slot((0x194 - 8) / 4, 1);     // one type of visitor
    for (int which = 0; which < 8; ++which) Slot((0xa8 + which * 12 - 8) / 4, 1000);   // its cash
    Slot(100, 100000);            // the park's cash
    Slot(178, 20);                // the least visitors of a load
    Slot(179, 0);                 // the seconds between loads
    Slot(182, 1);                 // points for a visitor
    // The weather divides by these: x86 stops at a division by 0, which Arm answers with 0.
    Slot(kMainBalanceSpeedOfChange, 1);
    Slot(kMainBalanceLightningCountdownFrom, 1);
    Slot(kMainBalanceThunderRandomiser, 1);
    Slot(kMainBalanceMaxRaindrops, 100);
    Slot(345, 64); Slot(346, 100);   // the bus stops
    Slot(347, 66); Slot(348, 64);
    Slot(349, 63); Slot(350, 96);    // the entrances
    Slot(351, 65); Slot(352, 96);
    for (int slot = 466; slot <= 477; ++slot) Slot(slot, 2000000000);   // golden tickets nobody wins
}

inline void FillSprites(int frames = 1) {
    static ESP_CSprite* sprite = nullptr;
    if (sprite == nullptr) {
        sprite = static_cast<ESP_CSprite*>(std::calloc(1, sizeof(ESP_CSprite)));
        for (ESP_CSprite::Action& action : sprite->mActions) action = ESP_CSprite::Action{0, static_cast<uint8_t>(frames), 0};
    }
    for (int set = 0; set < kESPGroups; ++set) {
        gESPSprites[set] = sprite;
        gESPGroups[set].mFirst = set;
        gESPGroups[set].mCount = 1;
    }
}

template <class T> T* Zeroed(size_t count) { return static_cast<T*>(tpw::ArenaAllocZeroed(count * sizeof(T))); }

// Flat ground without meshes over the whole level: what the level's file would give.
inline void MakeGround() {
    const size_t points = size_t(kLevelSide + 1) * (kLevelSide + 1), cells = size_t(kLevelSide) * kLevelSide;
    sHField* fields[2];
    for (sHField*& field : fields) {
        field = Zeroed<sHField>(1);
        field->mF18[0] = field->mF18[1] = kLevelSide;
        field->mF08[2] = field->mF08[3] = 10;
        field->mHeights = Zeroed<float>(points);
        field->mQuads = Zeroed<sHFieldQuad>(cells);
    }
    tag_sNode* const root = Zeroed<tag_sNode>(1);
    root->mFlags = 0x200;
    gHeightfieldHeader = Zeroed<tag_sM3D2Header>(1);
    gHeightfieldHeader->mHField = fields[0];
    gHeightfieldHeader->mFlags = 2;
    gHeightfieldHeader->mF78 = root;
    gHeightfieldCopy = fields[1];
    gHeightfieldWidth = gHeightfieldHeight = kLevelSide;
}

// What the game's start gives every park (EngineStartup_Final, EngineAdd_Init and InitGame), once a program: the engine's calls
// into the game, its parts but for those that need a screen, empty key tables and the ground. There is no file of the game.
inline void Engine() {
    static bool made = false;
    if (made) return;
    made = true;
    tpw::config().userDir = std::filesystem::current_path();      // where the tests' parks are written
    tpw::config().gameDir = tpw::config().userDir / "no-game";   // never made: no test reads a file of the game
    gText.SetLanguageId(0x409);
    static std::string nowhere = ".";
    static char* paths[1] = {nowhere.data()};
    gPaths = paths;
    SetFileCallbacks(MacOpen, MacClose, MacRead, MacSeek, MacSize, [](const char*, int32_t) -> char* { return nullptr; });
    SetEngineCallbacks(MacIsFirstPerson, UseSmallTextures, MacReadClock, MacUpdateMouse, MacMalloc, MacFree);
    CreateSineTable();
    Check(Gamut_Init() && Matrix_Init() && LightManager_Init() && HField_Init() && MapWho_Init() && Switch_Init() && Clipping_Init() &&
              SpriteManager_Init() && Particle_Init() && TextureLoadManager_Init() && Rain_Init() && gei_Sky.Init(),
          "the engine's parts are made");
    RSSE_Init();
    for (CKeyTable** table : {&gKeyTable, &gKeyTableGame, &gKeyTableCamera, &gKeyTableCheat, &gKeyTableCoaster, &gKeyTableShortcuts, &gKeyTableDebug})
        *table = Zeroed<CKeyTable>(1);
    MakeGround();
    gRideTypes[0] = Zeroed<tag_sRideAnimSet>(1);   // a fence's piece without its model
    // The adviser's messages come with the game's files: none here has anything to say.
    for (AdvisorMessageRecord& record : gAdvisorMessageBlock) record.mScorer = &CAdvisorScoring::_ADVISOR_NO_SCORE;
    gMasterSave = new CFSGlobalMasterSave;
    gMasterSave->mCurrent = new CFSGlobalParkData(TbDynamicStringTemplate<char>("headless"));
}

template <class T> uint16_t MakeSingle(uint32_t size) {
    void* const block = tpw::ArenaAlloc(size);
    std::memset(block, 0, size);
    return reinterpret_cast<CThing*>(new (block) T)->GetThingId().mIndex;
}

// The program's one world. CWorld::InitThingHeap picks the table's size from the mod's switch and the game's type, so the
// caller sets those first.
inline void Park() {
    Engine();
    if (gGameWorld != nullptr) {   // the park before ends: its people, their scripts and what they listen for
        gGameWorld->DeleteAllThings();
        for (CSubscriptionHeader& header : gMessageCentre->mSubscriptions) header.mTree.clear();
    }
    static std::unique_ptr<unsigned char[]> bytes = std::make_unique<unsigned char[]>(sizeof(CWorld));
    std::memset(bytes.get(), 0, sizeof(CWorld));
    CWorld* const world = reinterpret_cast<CWorld*>(bytes.get());
    gGameWorld = world;
    CCellBase::RegisterMapGrid(world->mMapCells, sizeof(CMapCell));
    CCellBase::RegisterTrackGrid(world->mTrackCells, sizeof(CTrackCell));
    world->AllocateThingHeap();
    gLLCCDB4C = &world->mMapCells[0];
    gTrackCostFree = 1;
    gLLCCWidth = gLLCCHeight = kLevelSide;
    world->mF1DA738 = 1;
    world->GetControlManager()->SetupInitialControls();
    gActionRecorder.ResetActionRecording();
    std::memset(gParkRequiredRides, 0, sizeof gParkRequiredRides);
    FillBalance();
    FillSprites();
    SCR_InitScriptSystem();
    world->mTurn = 0;
    world->mStartTime = 12345;
    world->GetMap()->Init();
    for (CMapCell& cell : world->mMapCells) cell.mType = static_cast<CELL_MODES>(kPathCell);
    reinterpret_cast<CMacroAI*>(world)->Init();
    world->mPersonCount = 0;
    world->mStaffHQThing = MakeSingle<CStaffHQ>(0x68);
    world->mMechanicHQThing = MakeSingle<CMechanicHQ>(0xe);
    world->mAdvisorThing = MakeSingle<CAdvisor>(0x16f0);
    world->mTagSystemThing = MakeSingle<CTagSystem>(0x80e);
    world->mParkAnalyserThing = MakeSingle<CParkAnalyser>(0x21c48);
    world->mResearchLabThing = MakeSingle<CResearchLab>(0x146c);
    world->mWeatherThing = MakeSingle<CWeather>(0x68);
    world->mBankAccountThing = MakeSingle<CBankAccount>(0x128);
    world->mUIMsgReceiverThing = MakeSingle<CUIMsgReceiver>(0xc);
    world->mChallengeHQThing = MakeSingle<CChallengeHQ>(0x3e4);
    world->GetResearchLab()->Init();
    BMP_InitSystem();
    Pilot::init_behaviours();
    if (gMessageCentre == nullptr) gMessageCentre = new CMessageCentre;
    world->mF1DA710 = 0;   // open
    world->mF1DA738 = 0;
}

inline void MakeBus() {
    CObject* const bus = static_cast<CObject*>(tpw::ArenaAlloc(0x448));
    std::memset(static_cast<void*>(bus), 0, 0x448);
    bus->mF20 = kBusScript;
    RSSE_SCRIPT* const script = static_cast<RSSE_SCRIPT*>(tpw::ArenaAlloc(sizeof(RSSE_SCRIPT)));
    std::memset(static_cast<void*>(script), 0, sizeof(RSSE_SCRIPT));
    int32_t* const vars = static_cast<int32_t*>(tpw::ArenaAlloc(16 * sizeof(int32_t)));
    std::memset(vars, 0, 16 * sizeof(int32_t));
    vars[1] = 2;   // at the stop, the doors open
    script->mHandle = kBusScript;
    script->mVars = vars;
    script->mVarCount = 16;
    gRSSEState.mInitialised = 1;
    gRSSEState.mScripts = script;
    gRSSEState.mScriptCount = 1;
    gThingArray[kBusRow].mThing = bus;
    gGameWorld->mArrivalVehicleThing = kBusRow;
}

inline uint16_t AddVisitor(int x, int y) {
    return reinterpret_cast<CThing*>(new (tpw::ArenaAlloc(0x22c)) CPerson(Cell(x, y)))->GetThingId().mIndex;
}

struct Counts {
    int32_t things = 0, visitors = 0, highest = 0;
};
inline Counts Count() {
    Counts counts;
    for (const CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        ++counts.things;
        if (static_cast<int32_t>(entry->mF04[0]) > counts.highest) counts.highest = static_cast<int32_t>(entry->mF04[0]);
        const CThing* const thing = static_cast<const CThing*>(entry->mThing);
        if (thing->mKind == 1 && thing->mDead == 0) ++counts.visitors;
    }
    return counts;
}

// The scripts' table in a park's modules (after the tag 'SCPT', a record's size and the table's) holds where each script was in
// memory; a load only asks whether there is one. So does this: 1 for one.
inline void ScriptsInUse(std::vector<uint8_t>& modules) {
    const std::vector<uint8_t> tag = {0x54, 0x50, 0x43, 0x53, 0x18, 0x01, 0, 0};
    const auto found = std::search(modules.begin(), modules.end(), tag.begin(), tag.end());
    if (modules.end() - found < 12) return;
    uint32_t count = 0;
    std::memcpy(&count, &found[8], 4);
    if (static_cast<size_t>(modules.end() - found) < 12 + static_cast<size_t>(count) * 4) return;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t word = 0;
        std::memcpy(&word, &found[12 + static_cast<std::ptrdiff_t>(i) * 4], 4);
        word = word != 0 ? 1 : 0;
        std::memcpy(&found[12 + static_cast<std::ptrdiff_t>(i) * 4], &word, 4);
    }
}

// The modules of a park file, unpacked, without the first: the recording of the player's actions, which grows each time a park is
// loaded. The block's tag is followed by its unpacked size and its packed size (include/bfl_ZLib.h).
inline std::vector<uint8_t> Modules(const std::vector<uint8_t>& file) {
    const auto word = [](const std::vector<uint8_t>& bytes, size_t at) {
        uint32_t value = 0;
        std::memcpy(&value, &bytes[at], 4);
        return value;
    };
    for (size_t at = 0; at + 0x1c < file.size(); ++at) {
        if (word(file, at) != kZLibTag || word(file, at + 8) != file.size() - at) continue;
        std::vector<uint8_t> packed(file.begin() + static_cast<std::ptrdiff_t>(at), file.end()), out(word(file, at + 4));
        const uint32_t size = static_cast<uint32_t>(out.size());
        if (size < 8 || LbZLib_PortMemDecompressChecked(packed.data(), static_cast<uint32_t>(packed.size()), out.data(), size) != size) break;
        const uint32_t recording = word(out, 4);   // after mLoadedPublishedPark
        if (recording > size - 8) break;
        out.erase(out.begin(), out.begin() + 8 + static_cast<std::ptrdiff_t>(recording));
        ScriptsInUse(out);
        return out;
    }
    return {};
}

// Two words of a walker's route are not the park's: when the route was planned, by a count that goes on for as long as the
// game runs (each load plans every route again), and the end of a route it has not got, whatever its memory held. They are put
// away while this is alive, so that two files written under it differ only where the parks do.
class RouteWords {
public:
    RouteWords() {
        for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
            const int kind = static_cast<CThing*>(entry->mThing)->mKind;
            if (kind != 1 && (kind < 4 || kind > 8)) continue;
            Vehicle* const walker = reinterpret_cast<Vehicle*>(static_cast<uint8_t*>(entry->mThing) + 0xd4);
            if (walker->mNumWaypoints == 0) walker->mDestination = {};
            mStamps.emplace_back(walker, walker->mPathStamp);
            walker->mPathStamp = 0;
        }
    }
    ~RouteWords() {
        for (const auto& [walker, stamp] : mStamps) walker->mPathStamp = stamp;
    }
    RouteWords(const RouteWords&) = delete;
    RouteWords& operator=(const RouteWords&) = delete;

private:
    std::vector<std::pair<Vehicle*, uint32_t>> mStamps;
};

// One pass of the game: the clock a game turn on, and the turn.
constexpr int kTurnMilliseconds = 248;
inline void Turn() {
    for (int i = 0; i < kTurnMilliseconds; ++i) tpw::FixedClockYield();
    gGameWorld->DoGameTurn();
}

inline void FixedClock() {
#ifdef _WIN32
    _putenv_s("TPW_FIXED_CLOCK", "1000");
#else
    setenv("TPW_FIXED_CLOCK", "1000", 1);
#endif
}

}  // namespace headless
