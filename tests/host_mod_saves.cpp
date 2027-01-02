// What each mod does to saved parks, against the level its mod.json gives ("saves", platform/mods.h's SaveLevel): the game's
// own save and load on a park made up here (no game data, no player's save, no window).
//
// For each mod of the build, from the same starting park:
// - the starting park, saved with every mod off, opens with the mod on;
// - the mod's own code is made to act on the park with the mod on, and the same is done with it off; each is saved;
// - level "none": the two files are the same, byte for byte, but for the record of mods (below);
// - level "values": they differ (so the mod did act), and the one made with the mod on opens and plays with every mod off,
//   and saved again before a turn is played it is the file that opening it with the mod on gives: nothing is lost by opening
//   it without the mod;
// - level "needs-mod": the file is refused with the mod off, before anything of it is read into the game; the message names
//   the mod, as it does for the same file without its record of mods; the file is left as it was;
// - level "permanent": as "values", and the park saved again with every mod off is still not the park without the mod.
// After all of them, with every mod off, the starting park is saved as it was before any mod was switched on.
//
// And of the record of the mods a park was saved with (include/SavedMods.h), in the files those steps make:
// - the one saved with the mod on names it, with its level, and says that the park needs it only where the park does not
//   open without it; the one saved with every mod off has zeros there, as has one made to be published with the mod on;
// - a park whose record is taken out, damaged or of a later version opens, or is refused, as its rides say.
//
// A new mod is one row of kRows below: its id, what the row does, and the function that makes the mod act (one of those here,
// or a new one). A mod of the build without a row fails the test. The level is not written here: it is the mod.json's.
//
// It also checks that the numbers the two converters write (assets/ps1_convert.h, assets/tpi_convert.h) are the ones their
// mods claim in tpw-mods's NUMBERS.md.
//
// Arguments: a folder for its files, then optionally the id of the only mod to try.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "ActionRecorder.h"
#include "AdvisorScoring.h"
#include "bfl_ZLib.h"
#include "ESP_sprites.h"
#include "GameSys.h"
#include "HFieldTextures.h"
#include "LLCellSystem.h"
#include "LevelSystems.h"
#include "MainBalance.h"
#include "MapCell.h"
#include "RideDB.h"
#include "rsse.h"
#include "SaveLoad.h"
#include "TbITable.h"
#include "TPConfig.h"
#include "TPEngine.h"
#include "Text.h"
#include "ThingReceivers.h"
#include "TrackCell.h"
#include "UI_pump.h"
#include "Wavelet.h"
#include "ThingTable.h"
#include "World.h"
#include "WorldSavvy.h"
#include "analyser.h"
#include "keyboard.h"
#include "m3d2.h"
#include "platform/arena.h"
#include "tb_init_dependencies.h"
#include "tb_loaders.h"
#include "tb_printf_opengl.h"
#include "tb_sky.h"
#ifdef TPW_PORT_FIX
// TPW_PORT_FIX mods host_mod_saves | Mac: no such headers | Port: the mods of the build, the text of a held park and the converters' numbers, which this test checks | Why: tpw-mods, what each mod does to saved parks
#include "EntertainerSecondActs.h"
#include "CheatMenu.h"
#include "content_overlay.h"
#include "mods.h"
#include "platform/missing_rides.h"
#include "ps1_convert.h"
#include "SavedMods.h"
#include "tpi_convert.h"
#endif

void tpw_stub_called(const char* name, bool, bool first) {
    if (first) std::printf("     stand-in: %s\n", name);
}

namespace {

namespace fs = std::filesystem;
using tpw::mods::SaveLevel;
using MapId = tag_IDX_TYPE<IDXTYPEUniqueNameMapId, uint16_t>;

int gChecks = 0, gFailures = 0;

bool Check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) ++gFailures;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    return ok;
}

// ---- the made-up park

constexpr int kSide = 128;                    // the map's cells each way
constexpr int kGround = 80;                   // the level's ground, in cells each way
constexpr int kPathX = 40, kPathY = 40;       // a path cell on its own, with a footbridge beside it
constexpr int kStage = 45;                    // where the entertainers stand
constexpr int kMapCellCost = 369;             // the balance slot of a cell of land's price
constexpr int kMediumHappiness = 5;           // the balance slot of a middling change of a visitor's happiness
constexpr int kVisitor = 1;                   // a visitor's kind of thing
constexpr size_t kHappiness = 0x19c;          // a visitor's happiness (Person.cpp)
constexpr int kEntertaining = 0xe;            // the entertainer's state that starts an act (Entertainer.cpp)

uint16_t IdOf(int x, int y) { return static_cast<uint16_t>(1 + x + y * kSide); }
CMapCell& Map(int x, int y) { return gGameWorld->mMapCells[x + y * kSide]; }
CTrackCell& Track(int x, int y) { return gGameWorld->mTrackCells[x + y * kSide]; }
template <typename T> T* Zeroed(size_t count) { return static_cast<T*>(tpw::ArenaAllocZeroed(count * sizeof(T))); }

// Flat ground without meshes: what the level's file would give.
constexpr int kVisitorTypes = (0x194 - 8) / 4;   // how many kinds of visitor there are (CPerson::CPerson)
constexpr int kExitLevelSpread = (0x10 - 8) / 4;  // ExitLevelVar: how far visitors differ in the mood they leave at (the same)
constexpr int kBusStopX = 345, kBusStopY = 346;   // BusStopAPosX and Y: where the visitors wait for the bus (CMap::GetBusStopPos)

void MakeGround() {
    const size_t points = size_t(kGround + 1) * (kGround + 1), cells = size_t(kGround) * kGround;
    auto* field = Zeroed<sHField>(1);
    auto* copy = Zeroed<sHField>(1);
    for (sHField* f : {field, copy}) {
        f->mF18[0] = f->mF18[1] = kGround;
        f->mF08[2] = f->mF08[3] = 10;
        f->mHeights = Zeroed<float>(points);
        f->mQuads = Zeroed<sHFieldQuad>(cells);
    }
    auto* root = Zeroed<tag_sNode>(1);
    root->mFlags = 0x200;
    auto* header = Zeroed<tag_sM3D2Header>(1);
    header->mHField = field;
    header->mFlags = 2;
    header->mF78 = root;
    gHeightfieldHeader = header;
    gHeightfieldCopy = copy;
    gHeightfieldWidth = kGround;
    gHeightfieldHeight = kGround;
}

// The park's land is (22, 22) to (61, 61) and the gate's cells between the posts, with the fence round it.
bool Owned(int x, int y) { return (x >= 22 && x <= 61 && y >= 22 && y <= 61) || (y == 21 && x >= 33 && x <= 38); }

void MakeLand() {
    for (int y = 0; y < kSide; ++y) {
        for (int x = 0; x < kSide; ++x) {
            CMapCell& map = Map(x, y);
            CTrackCell& track = Track(x, y);
            map.mCellId = track.mCellId = IdOf(x, y);
            map.mKind = 1;
            track.mKind = 2;
            map.mType = static_cast<CELL_MODES>(0);
            map.mFlags = Owned(x, y) ? 0 : 0x40;
        }
    }
    for (int y = 1; y + 1 < kSide; y += 2) {
        for (int x = 1; x + 1 < kSide; x += 2) {
            const int owned = Owned(x, y) + Owned(x + 1, y) + Owned(x, y + 1) + Owned(x + 1, y + 1);
            if (owned == 0 || owned == 4) continue;
            Track(x, y).mType = static_cast<CELL_MODES>(0x19);
            for (CTrackCell* part : {&Track(x + 1, y), &Track(x, y + 1), &Track(x + 1, y + 1)}) {
                part->mType = static_cast<CELL_MODES>(0xc);
                part->mParentID = IdOf(x, y);
            }
        }
    }
    for (int y = 1; y + 1 < kSide; y += 2) {   // each piece's links to the pieces beside it
        for (int x = 1; x + 1 < kSide; x += 2) {
            if (static_cast<int>(Track(x, y).mType) != 0x19) continue;
            const auto piece = [](int px, int py) {
                return px > 0 && py > 0 && px < kSide && py < kSide && static_cast<int>(Track(px, py).mType) == 0x19;
            };
            Track(x, y).mHoardingNeighbours = static_cast<uint8_t>((piece(x + 2, y) ? 4 : 0) | (piece(x - 2, y) ? 0x40 : 0) |
                                                                   (piece(x, y + 2) ? 0x10 : 0) | (piece(x, y - 2) ? 1 : 0));
        }
    }
    gLLCCWidth = gLLCCHeight = kSide;
    gHoardingLeft = 31;
    gHoardingTop = 21;
    gHoardingRight = 39;
    gHoardingBottom = 21;
    gLLCC4818 = 0;
    gActionRecorder.mRecording = 0;
    Map(kPathX, kPathY).mType = static_cast<CELL_MODES>(1);
    Map(kPathX + 1, kPathY).mType = static_cast<CELL_MODES>(0x1e);   // a footbridge: walkable, and no pavement
    Map(kStage, kStage).mType = static_cast<CELL_MODES>(1);
}

// A person of the size the game makes them; it enters the world's lists by itself.
template <class T, class... Args> void Hire(size_t size, Args... args) { new (tpw::ArenaAlloc(size)) T(args...); }

template <class T> T* Thing(uint16_t id) { return id == 0 ? nullptr : static_cast<T*>(gThingArray[id].mThing); }

// ---- saving and loading

fs::path gFolder;

std::string File(const std::string& name) { return (gFolder / (name + ".sav")).string(); }

std::string Bytes(const std::string& name) {
    std::ifstream in(File(name), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The park of a file: its unpacked modules after the first, the recording of the player's actions, which grows by 129 bytes
// each time a park is loaded, whatever mods are on.
std::string Park(const std::string& name) {
    const std::string file = Bytes(name);
    const size_t block = file.find("BILZ");   // the tag of the packed modules, behind the header
    if (block == std::string::npos) return {};
    std::string packed = file.substr(block);
    std::string park(LbZLib_MemDecompressedSize(packed.data()), 0);
    LbZLib_MemDecompress(packed.data(), park.data(), nullptr);
    uint32_t recording = 0;   // the second word, after mLoadedPublishedPark
    for (int i = 0; i < 4; ++i) recording |= static_cast<uint32_t>(static_cast<uint8_t>(park[4 + i])) << (8 * i);
    if (recording > park.size() - 8) return {};
    return park.substr(8 + recording);
}

// Two words of a walker's route are not the park's: when the route was planned, by a count that goes on for as long as the
// game runs (each load plans every route again), and the end of a route it has not got, which is whatever its memory held.
// They are put away while the file is written, so that two files differ only where the parks do.
class RouteWords {
public:
    RouteWords() {
        for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
            const int kind = static_cast<CThing*>(entry->mThing)->mKind;
            if (kind != 1 && (kind < 4 || kind > 8)) continue;
            auto* walker = reinterpret_cast<Vehicle*>(static_cast<uint8_t*>(entry->mThing) + 0xd4);
            if (walker->mNumWaypoints == 0) walker->mDestination = {};
            stamps_.emplace_back(walker, walker->mPathStamp);
            walker->mPathStamp = 0;
        }
    }
    ~RouteWords() {
        for (auto& [walker, stamp] : stamps_) walker->mPathStamp = stamp;
    }
    RouteWords(const RouteWords&) = delete;
    RouteWords& operator=(const RouteWords&) = delete;

private:
    std::vector<std::pair<Vehicle*, uint32_t>> stamps_;
};

bool Save(const std::string& name, CSaveLoadHeader* published = nullptr) {
    std::error_code ignored;
    const RouteWords putAway;
    fs::remove(File(name), ignored);
    gSaveLoad.mError = 0;
    std::string path = name + ".sav";   // the game's name of it, in the player's folder (main)
    gSaveLoad.Save(path.c_str(), published, published == nullptr ? CSaveLoad::kLoadPark : static_cast<CSaveLoad::LoadType>(1));
    const bool ok = gSaveLoad.mError == 0 && fs::exists(File(name)) && fs::file_size(File(name)) > 0;
    if (!ok) std::printf("     saving %s: error %d\n", name.c_str(), static_cast<int>(gSaveLoad.mError));
    return ok;
}

bool Load(const std::string& name) {
    gSaveLoad.mError = 0;
    std::string path = name + ".sav";   // the game's name of it, in the player's folder (main)
    gSaveLoad.Load(path.c_str(), nullptr, CSaveLoad::kLoadPark);
    if (gSaveLoad.mError != 0) std::printf("     loading %s: error %d\n", name.c_str(), static_cast<int>(gSaveLoad.mError));
    return gSaveLoad.mError == 0;
}

void Turns(int count) {
    for (int i = 0; i < count; ++i) gGameWorld->DoGameTurn();
}

void Mods(const tpw::mods::Mod* mod) {   // that one on and every other off; none: every mod off
    tpw::mods::Hooks hooks;
    if (mod != nullptr) mod->switchOn(hooks);
    tpw::mods::Apply(hooks);
    // and what the launcher tells the game of them for a park's record (launcher/main.cpp, TellSavedMods)
    savedmods::gMods.clear();
    for (const tpw::mods::Mod& one : tpw::mods::Catalog()) {
        savedmods::Mod known;
        known.id = one.id;
        known.name = one.name;
        known.version = one.version;
        known.level = static_cast<uint8_t>(one.saves);
        known.state = &one == mod ? savedmods::State::kOn : savedmods::State::kOff;
        for (const tpw::mods::NumberClaim& claim : tpw::mods::Numbers())
            if (claim.owner == one.id) known.numbers.push_back({claim.kind == tpw::mods::NumberKind::kType, claim.first, claim.last});
        savedmods::gMods.push_back(known);
    }
    savedmods::gModsKnown = true;
}

// ---- the record of mods in a file: behind the version word, the language byte and the legal text

constexpr size_t kRideRecord = 4 + 1 + 0x500;
constexpr size_t kModRecord = kRideRecord + savedmods::kStart;

savedmods::Found RecordOf(const std::string& file, savedmods::Record& record) {
    if (file.size() < kRideRecord + 0x100) return savedmods::Found::kDamaged;
    return savedmods::Read(reinterpret_cast<const uint8_t*>(file.data()) + kRideRecord, record);
}

std::string WithoutRecord(std::string file) {   // the file the port before the record, and the original, would write
    if (file.size() >= kModRecord + savedmods::kRoom) std::memset(&file[kModRecord], 0, savedmods::kRoom);
    return file;
}

void Put(const std::string& name, const std::string& bytes) {
    std::ofstream(File(name), std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

// ---- a ride of a mod: a loaded type and one instance of it, with the least a park file keeps of them

tag_sM3D2Header gRideHeader;
tag_sMesh gRideMesh;
tag_sRideAnimSet gRideType, gRide;
RideInfo* gRideInfo;

void AddRide(int type, int number) {
    static const bool made = [] {
        gRideInfo = new (tpw::ArenaAllocZeroed(sizeof(RideInfo))) RideInfo;
        return true;
    }();
    static_cast<void>(made);
    gRideMesh.mHeader = &gRideHeader;
    gRideType.mFF8 = gRide.mFF8 = static_cast<uint32_t>(type);
    gRide.mHeads = gRideType.mHeads = &gRideMesh;
    gRideTypes[++gRideTypeCount] = &gRideType;
    gRideAnimSets[1] = &gRide;
    gRideCountB = 1;
    gRideCountA = 0;
    gRideFirstFree = 1;
    gRideInfo->mId = static_cast<uint16_t>(type);
    gRideInfo->Value(kRideSlot_DownloadedRideNumber).mInteger = number;
    gRideDatabase.mRides[gRideDatabase.mRideCount++] = gRideInfo;
    if (number != 0) gParkRequiredRides[(number - 1) >> 3] |= static_cast<uint8_t>(1 << ((number - 1) & 7));
}

// The mod off: neither its ride's type nor its record is there.
void RemoveRide() {
    gRideTypes[gRideTypeCount--] = nullptr;
    gRideAnimSets[1] = nullptr;
    gRideCountB = gRideCountA = gRideFirstFree = 0;
    gRideDatabase.mRides[--gRideDatabase.mRideCount] = nullptr;
    gRideDatabase.mCachedId = 0;
    gRideDatabase.mCachedRide = nullptr;
}

// ---- what the rows do. Each acts the same with the mod on and off: the mod's own hook in the game's code is the only
// difference between the two files.

// Some turns of the park, for a mod that only draws or only adds a panel.
void PlayOn() { Turns(8); }

// The staff room's check at the end of a month, with a visitor in the open park.
void EndOfMonth() { gGameWorld->GetStaffHQ()->UpdateMonthly(); }

// The count of the staff of each job, with as many cleaners as the balance allows.
void CountStaff() {
    gMainBalance.mValues[kMainBalanceStaffMaxInPark].mInteger = 1;
    gGameWorld->mStaffDB.CountStaffTypes();
}

// The cleaner on the path chooses where to walk next.
void WalkAtRandom() { reinterpret_cast<CPeep*>(Thing<CHandyman>(gGameWorld->mF1DA73C))->SetRandomDestination(); }

// An entertainer with a second act starts an act, on a draw that picks it.
void Entertain() {
    uint32_t seed = 1;
    for (;; ++seed) {
        gGameWorld->SeedRand(seed);
        if (EntertainerPlaysSecondAct(gGameWorld->GetRand())) break;
    }
    gGameWorld->SeedRand(seed);
    Thing<CEntertainer>(gGameWorld->mF1DA740)->SetState(static_cast<CStaff::StaffState>(kEntertaining));
}

// The player buys a strip of land one fence square wide, if the tool allows it.
void BuyThinStrip() {
    gMainBalance.mValues[kMapCellCost].mInteger = 0;
    LLCC_CreateCurrentHoardingImage();
    gLLCCC204 = 0;
    if (LLCC_IsHoardingEditLegal(61, 31, 63, 51, true) != 0) LLCC_ReviseHoarding(61, 31, 63, 51);
}

// The key table's entry the menu's money button runs. With the mod off nothing runs it.
void CheatMoney() {
    if (!gModCheatMenu) return;
    for (const CKeyTableEntry& entry : gKeyEntriesCheat)
        if (entry.mId == 28 && entry.mUpAction != nullptr) reinterpret_cast<int32_t (*)(int32_t)>(entry.mUpAction)(0);
}

// The record of a made-up shop or sideshow, in the database until RemoveRecord.
constexpr uint16_t kMadeUpType = 900;
constexpr int kShop = 1, kSideshow = 2;      // the record's mUIType
RideInfo* gMadeUpRecord;

RideInfo& AddRecord(int uiType) {
    if (gMadeUpRecord == nullptr) {
        gMadeUpRecord = new (tpw::ArenaAllocZeroed(sizeof(RideInfo))) RideInfo;
        gRideDatabase.mRides[gRideDatabase.mRideCount++] = gMadeUpRecord;
        gRideDatabase.mCachedId = 0;
        gRideDatabase.mCachedRide = nullptr;
    }
    gMadeUpRecord->mId = kMadeUpType;
    gMadeUpRecord->mUIType = uiType;
    return *gMadeUpRecord;
}

void RemoveRecord() {
    gRideDatabase.mRides[--gRideDatabase.mRideCount] = nullptr;
    gRideDatabase.mCachedId = 0;
    gRideDatabase.mCachedRide = nullptr;
    gMadeUpRecord = nullptr;
}

// The visitor loses a game at a sideshow. The sideshow itself is not put in the park.
void LoseAGame() {
    AddRecord(kSideshow);
    static CObject* sideshow = static_cast<CObject*>(tpw::ArenaAllocZeroed(sizeof(CObject)));
    sideshow->mObjectType = kMadeUpType;
    gMainBalance.mValues[kMediumHappiness].mInteger = 15;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        if (static_cast<CThing*>(entry->mThing)->mKind != kVisitor) continue;
        auto* visitor = static_cast<CPerson*>(entry->mThing);
        const float happy = 50.0f;
        std::memcpy(static_cast<unsigned char*>(entry->mThing) + kHappiness, &happy, sizeof happy);
        visitor->LosingMods(sideshow);
    }
    RemoveRecord();   // a park loaded with one more record in the database has one more set of controls
}

// Visitors come, over the whole of the park's land, until one of them has a number past the original's table of things.
void OutgrowTable() {
    for (int32_t i = 0; i <= kThingArrayOriginal; ++i) Hire<CPerson>(0x22c, MapId{IdOf(23 + i % 38, 23 + i / 38 % 38)});
}

// The park has a shop saved with room for 5 customers, whose record has given a new one 20 since, and is opened.
void OpenOldShop() {
    RideInfo& record = AddRecord(kShop);
    static char name[] = "Old shop";
    record.Value(kRideSlot_Name).mString = name;
    record.mSignA = record.mSignB = u"";
    record.Value(kRideSlot_Upgrades_InitCapacity).mInteger = 5;
    gGameWorld->GetControlManager()->CheckAllControlsInitialised();   // the type gets its controls
    new (tpw::ArenaAlloc(sizeof(CObject))) CObject(MapId{IdOf(50, 50)}, {kMadeUpType}, 0, 0);
    record.Value(kRideSlot_Upgrades_InitCapacity).mInteger = 20;
    Check(Save("old-shop") && Load("old-shop"), "the park with the old shop is saved and opens");
}

struct Row {
    const char* id;
    const char* what;            // what the row makes the mod do, for the log
    void (*act)();               // nullptr: a mod's ride is put in the park (type, number)
    int type = 0, number = 0;    // that ride's type (Info.Id) and number (Info.DownloadedRideNumber, 0: none)
};

const Row kRows[] = {
    {"admission-guide", "eight turns of the park", PlayOn},
    {"better-land-buying", "a strip of land one fence square wide is bought", BuyThinStrip},
    {"cheat-menu", "the menu's money cheat", CheatMoney},
    {"enable-strikes", "the end of a month with a visitor in the park", EndOfMonth},
    {"entertainer-second-acts", "an entertainer starts an act", Entertain},
    {"friendlier-sideshows", "the visitor loses a game at a sideshow", LoseAGame},
    {"guest-inspector", "eight turns of the park", PlayOn},
    {"large-crowds", "the park outgrows the original's table of things", OutgrowTable},
    {"live-service-counter", "eight turns of the park", PlayOn},
    {"patrol-manager", "eight turns of the park", PlayOn},
    {"ps1-rides", "a PlayStation ride is in the park", nullptr, 2134, 201},
    {"ps2-characters", "eight turns of the park", PlayOn},
    {"quick-fire-staff", "eight turns of the park", PlayOn},
    {"refresh-saved-capacities", "a park with a shop of an older, smaller capacity is opened", OpenOldShop},
    {"staff-cross-bridges", "a cleaner beside a footbridge chooses where to walk", WalkAtRandom},
    {"tpi-worlds", "a Theme Park Inc ride is in the park", nullptr, 5010, 0},
    {"unlimited-staff", "the staff are counted with a job at its limit", CountStaff},
};

const char* Name(SaveLevel level) {
    switch (level) {
        case SaveLevel::kNone: return "none";
        case SaveLevel::kValues: return "values";
        case SaveLevel::kNeedsMod: return "needs-mod";
        case SaveLevel::kPermanent: return "permanent";
    }
    return "?";
}

void Try(const tpw::mods::Mod& mod, const Row& row) {
    const std::string id = mod.id;
    std::printf("---- %s (%s): %s\n", id.c_str(), Name(mod.saves), row.what);
    Mods(&mod);
    if (!Check(Load("start"), id + ": a park saved without it opens with it on")) return;
    if (row.act == nullptr) AddRide(row.type, row.number);
    else row.act();
    const bool saved = Check(Save(id + "-on"), id + ": the park is saved with it on");
    if (row.act == nullptr) RemoveRide();
    Mods(nullptr);
    if (row.act != nullptr && mod.saves == SaveLevel::kNeedsMod)
        Check(Load("start"), id + ": without it the starting park opens again");
    if (!saved) return;
    const std::string on = Bytes(id + "-on");
    savedmods::Record record;
    const bool needed = mod.saves == SaveLevel::kNeedsMod;
    if (Check(RecordOf(on, record) == savedmods::Found::kRecord && record.mods.size() == 1 && record.left == 0, id + ": the park's record names one mod")) {
        const savedmods::Entry& entry = record.mods[0];
        uint8_t version[3];
        savedmods::Version(mod.version, version);
        Check(entry.id == savedmods::Hash(id) && entry.level == static_cast<uint8_t>(mod.saves) && std::memcmp(entry.version, version, 3) == 0,
              id + ": the one that was on, with its level and version");
        Check(entry.needed == needed && entry.name == (needed ? mod.name : ""), id + (needed ? ": which the park needs" : ": which the park does not need"));
    }

    if (mod.saves == SaveLevel::kNeedsMod) {
        const bool before = Save(id + "-before");   // the park being played now, without the mod's things
        Check(!Load(id + "-on") && PortMissingRides(), id + ": without it the park is refused");
        const std::string told = tpw::MissingModsText(savedmods::WhatIsMissing(savedmods::gMissing, savedmods::gMods, gPortMissingRides, gPortMissingRideType),
                                                      tpw::MissingRidesPlace::kOwnPark);
        std::printf("     %s\n", told.c_str());
        Check(savedmods::gMissing.size() == 1 && savedmods::gMissing[0].id == id, id + ": the record names the mod");
        Check(told == "This park needs the mod " + std::string(mod.name) + ", which is off. It has been kept as it was. Turn it on in the launcher, then play it again.",
              id + ": and the message says what to do");
        // The same park as the port before the record saved it, and with a record that cannot be read: its rides tell.
        std::string broken = on, later = on, text;
        broken[kModRecord + savedmods::kHead] ^= 1;
        later[kModRecord + 4] = 2;
        for (const auto& [file, what] : {std::pair<std::string, const char*>{WithoutRecord(on), "without a record"}, {broken, "with a damaged record"}, {later, "with a later version's record"}}) {
            Put(id + "-bare", file);
            Check(!Load(id + "-bare") && PortMissingRides() && savedmods::gMissing.empty(), id + ": " + what + " it is refused for what it lacks");
            const std::string guess = tpw::MissingRidesText(gPortMissingRides, tpw::MissingRidesPlace::kLoadedPark, gPortMissingRideType);
            if (text.empty()) {
                text = guess;
                std::printf("     %s\n", text.c_str());
                Check(text.find(mod.name) != std::string::npos, id + ": the message names the mod the ride is from");
            }
            Check(guess == text, id + ": " + what + " the message is the one by its rides");
        }
        Check(Bytes(id + "-on") == on, id + ": the refused park is left as it was");
        Check(before && Save(id + "-after") && Bytes(id + "-after") == Bytes(id + "-before"), id + ": the park being played is not touched by the refused one");
        return;
    }

    if (!Check(Load("start"), id + ": the starting park opens again")) return;
    if (row.act != nullptr) row.act();
    if (!Check(Save(id + "-off"), id + ": the same is done and saved with it off")) return;
    const std::string off = Bytes(id + "-off");
    Check(RecordOf(off, record) == savedmods::Found::kNothing && WithoutRecord(off) == off, id + ": saved with every mod off the park has no record");
    if (mod.saves == SaveLevel::kNone) {
        Check(WithoutRecord(on) == off, id + ": the park is the same file with it on, but for the record of mods");
        return;
    }
    Check(WithoutRecord(on) != off, id + ": the park is another file with it on (the mod did act)");
    // A load by itself changes a park a little (a walker's route is planned again from where it stands), so the park opened
    // without the mod is held against the same park opened with it.
    Mods(&mod);
    if (!Check(Load(id + "-on") && Save(id + "-kept"), id + ": with it on the park opens again and is saved")) return;
    Mods(nullptr);
    if (mod.saves == SaveLevel::kPermanent)
        Check(Load(id + "-off") && Save(id + "-plain"), id + ": the park it did not change opens and is saved");
    if (!Check(Load(id + "-on"), id + ": without it the park opens")) return;
    Check(Save(id + "-again") && Park(id + "-again") == Park(id + "-kept"), id + ": opened without it and saved again, nothing of the park is lost");
    if (mod.saves == SaveLevel::kPermanent)
        Check(Park(id + "-again") != Park(id + "-plain"), id + ": saved again without it, the park stays changed");
    Turns(8);
    Check(Save(id + "-played"), id + ": without it the park plays on and is saved");
}

// What the record does that no one mod shows: a published park, a park that needs a mod whose rides it does not lack, a
// record that cannot be read in a park that opens, and a game that was not told of its mods.
void Records(const tpw::mods::Mod& mod) {
    std::printf("---- the record of mods, with %s\n", mod.id.c_str());
    savedmods::Record record;
    CSaveLoadHeader header{};
    Mods(nullptr);
    if (!Check(Load("start") && Save("record-off") && Save("record-off-published", &header), "records: the park is saved with every mod off, also to be published")) return;
    const std::string off = Bytes("record-off"), published = Bytes("record-off-published");
    Mods(&mod);
    Check(Save("record-on-published", &header) && Bytes("record-on-published") == published && WithoutRecord(published) == published,
          "records: made to be published, the park is the same file with the mod on, with no record");
    if (!Check(Save("record-on"), "records: the park is saved with the mod on")) return;
    std::string on = Bytes("record-on");
    Check(on != off && WithoutRecord(on) == off && RecordOf(on, record) == savedmods::Found::kRecord, "records: its own file has the record and is otherwise the same");

    Mods(nullptr);
    Check(Load("record-on") && savedmods::gMissing.empty(), "records: a park that does not need the mod opens with it off");
    Check(Save("record-again") && WithoutRecord(Bytes("record-again")) == Bytes("record-again"), "records: saved again with every mod off it has no record");
    // A park that needs a mod and lacks no ride (one past what the original holds, a world of a mod's own).
    uint8_t* const rides = reinterpret_cast<uint8_t*>(on.data()) + kRideRecord;
    for (savedmods::Entry& entry : record.mods) entry.needed = true, entry.name = mod.name;
    savedmods::Write(rides, record.mods);
    Put("record-needed", on);
    Check(!Load("record-needed") && PortMissingRides() && savedmods::gMissing.size() == 1 && savedmods::gMissing[0].id == mod.id, "records: a park that needs a mod that is off is refused, whatever the mod's level");
    Check(Bytes("record-needed") == on, "records: and left as it was");
    Check(Load("record-off") && savedmods::gMissing.empty() && !PortMissingRides(), "records: the next park opens, and nothing is left of the refusal");
    savedmods::gModsKnown = false;
    Check(Load("record-needed"), "records: a game that was not told of its mods refuses no park for one");
    Mods(&mod);
    Check(Load("record-needed"), "records: with the mod on it opens");
    Mods(nullptr);
    Check(!Load("record-needed"), "records: with it off again it is refused again");
    savedmods::gModsKnown = false;
    Check(Load("record-off") && !PortMissingRides(), "records: what a refused park needed is not held against the next one");
    Mods(nullptr);
    std::string spoiled = on;
    spoiled[kModRecord + savedmods::kHead + 9] ^= 1;   // a letter of the mod's name
    Put("record-spoiled", spoiled);
    Check(Load("record-spoiled") && savedmods::gMissing.empty(), "records: a list that needs a mod but has one letter changed refuses nothing");

    // What the player is told of a refused park, in the game's own error dialog, and what the launcher is.
    static std::string told;
    savedmods::gTellRefused = [](const savedmods::Refused& refused) { for (const auto& missing : refused.mods) told += missing.name + ";"; };
    const auto dialog = [](int32_t place, bool hold) {
        gUIErrorQueue.clear();
        gPortHeldPark = 0;
        told.clear();
        PortTellMissingRides(place, hold);
        const bool one = gUIErrorQueue.size() == 1 && gUIErrorQueue.front().mId == 0;
        const std::string text = one ? reinterpret_cast<const char*>(gUIErrorQueue.front().mTable->GetConstString(0)) : "";
        gUIErrorQueue.clear();
        return text;
    };
    const auto byRecord = [&](tpw::MissingRidesPlace place) {
        return tpw::MissingModsText(savedmods::WhatIsMissing(savedmods::gMissing, savedmods::gMods, gPortMissingRides, gPortMissingRideType), place);
    };
    Check(!Load("record-needed"), "records: the park that needs the mod is refused");
    Check(dialog(0, true) == byRecord(tpw::MissingRidesPlace::kOwnPark) && gPortHeldPark == 1 && told == std::string(mod.name) + ";",
          "records: the dialog names the mod by the record, the park is held and the launcher is told");
    Check(dialog(2, false) == byRecord(tpw::MissingRidesPlace::kLoadedPark) && gPortHeldPark == 0, "records: a park picked in the load window is told the same way and not held");
    // A park of the same kind without a record, which lacks a ride no mod here has: its rides tell, as before the record.
    std::string bare = WithoutRecord(on);
    bare[kRideRecord + 31] |= char(0x80);
    Put("record-none", bare);
    Check(!Load("record-none") && PortMissingRides() && savedmods::gMissing.empty(), "records: a park without one is refused for the ride it lacks");
    Check(dialog(0, true) == tpw::MissingRidesText(gPortMissingRides, tpw::MissingRidesPlace::kOwnPark, gPortMissingRideType) && told.empty(),
          "records: the dialog tells of its rides, and no mod is named to the launcher");
    savedmods::gTellRefused = nullptr;
    gPortHeldPark = 0;

    record.mods = {savedmods::Entry{}};
    record.mods[0].id = savedmods::Hash("no-such-mod");
    record.mods[0].needed = true;
    record.mods[0].name = "A mod of another copy";
    savedmods::Write(rides, record.mods);
    Put("record-unknown", on);
    Check(!Load("record-unknown") && savedmods::gMissing.size() == 1 && savedmods::gMissing[0].id.empty() && savedmods::gMissing[0].name == "A mod of another copy",
          "records: a mod this game does not have is named as the record has it");

    // The same park with its record spoiled: it opens, as it would without one.
    const auto opens = [&](const char* what, auto change) {
        std::string file = on;
        change(reinterpret_cast<uint8_t*>(file.data()) + kModRecord);
        Put("record-spoiled", file);
        Check(Load("record-spoiled") && savedmods::gMissing.empty(), std::string("records: opens with a record ") + what);
    };
    opens("cut off", [](uint8_t* r) { std::memset(r + savedmods::kHead + 2, 0, savedmods::kRoom - savedmods::kHead - 2); });
    opens("of a wrong length", [](uint8_t* r) { r[7] = 255; });
    opens("with another mod's id", [](uint8_t* r) { r[savedmods::kHead + 4] ^= 0xff; });
    opens("of a later version", [](uint8_t* r) { r[4] = 2; });
    opens("of nothing but 255s", [](uint8_t* r) { std::memset(r, 0xff, savedmods::kRoom); });
    opens("taken out", [](uint8_t* r) { std::memset(r, 0, savedmods::kRoom); });
}

void Numbers() {
    std::printf("---- the numbers the converters write\n");
    const auto owner = [](tpw::mods::NumberKind kind, uint32_t number) {
        std::string of;
        uint32_t width = UINT32_MAX;   // a mod's own row lies inside the original's block: the narrowest row says
        for (const tpw::mods::NumberClaim& claim : tpw::mods::Numbers())
            if (claim.kind == kind && number >= claim.first && number <= claim.last && claim.last - claim.first < width)
                of = claim.owner, width = claim.last - claim.first;
        return of;
    };
    const auto ps1 = tpw::assets::Ps1RideNumbersWritten();
    Check(!ps1.empty(), "the PlayStation converter names its rides' numbers");
    for (const auto& ride : ps1) {
        Check(owner(tpw::mods::NumberKind::kRide, ride.number) == "ps1-rides", "ride number " + std::to_string(ride.number) + " is ps1-rides's");
        Check(owner(tpw::mods::NumberKind::kType, ride.id) == "ps1-rides", "type " + std::to_string(ride.id) + " is ps1-rides's");
    }
    const auto tpi = tpw::assets::TpiFirstIds();
    Check(!tpi.empty(), "the Theme Park Inc converter names its worlds' first types");
    for (const int first : tpi)
        for (const int type : {first, first + 990})
            Check(owner(tpw::mods::NumberKind::kType, type) == "tpi-worlds", "type " + std::to_string(type) + " is tpi-worlds's");
}

// The names of a held park's message, as the launcher gives them (launcher/main.cpp).
void KnowOwners() {
    std::vector<tpw::RideNumberOwner> owners;
    for (const tpw::mods::NumberClaim& claim : tpw::mods::Numbers()) {
        if (claim.owner == "original") continue;
        tpw::RideNumberOwner owner{claim.kind == tpw::mods::NumberKind::kType, claim.first, claim.last, claim.name, false};
        for (const tpw::mods::Mod& mod : tpw::mods::Catalog())
            if (mod.id == claim.owner) owner.name = mod.name, owner.here = true;
        owners.push_back(owner);
    }
    tpw::KnowRideNumberOwners(owners);
}

}  // namespace

// The engine's parts, made as its own start makes them (EngineAdd_Init) but for those that need a screen.
void MakeEngine() {
    CreateSineTable();
    const bool made = Gamut_Init() && Matrix_Init() && LightManager_Init() && HField_Init() && MapWho_Init() && Switch_Init() &&
                      Clipping_Init() && SpriteManager_Init() && Particle_Init() && TextureLoadManager_Init() && Rain_Init() && gei_Sky.Init();
    if (!made) std::puts("     the engine's parts: not all made");
    RSSE_Init();   // the ride scripts, as InitGame starts them
}

// The engine's question where a file of the game is: this test has none.
char* NoFile(const char*, int32_t) { return nullptr; }

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef _WIN32
    _putenv_s("TPW_FIXED_CLOCK", "1000");
#else
    setenv("TPW_FIXED_CLOCK", "1000", 1);
#endif
    gFolder = argc > 1 ? argv[1] : "mod-saves";
    const std::string only = argc > 2 ? argv[2] : "";
    fs::create_directories(gFolder);
    gFolder = fs::absolute(gFolder);
    tpw::config().userDir = gFolder;
    tpw::config().gameDir = gFolder / "no-game";   // never made: the test reads no file of the game
    Numbers();
    KnowOwners();

    std::printf("---- the starting park, with every mod off\n");
    gText.SetLanguageId(0x409);
    // The engine's calls into the game, as the game's own start gives them (EngineStartup_Final): no file of the game is there.
    static std::string nowhere = gFolder.string();
    static char* paths[1] = {nowhere.data()};   // what the game's start reads from its settings: where its files would be
    gPaths = paths;
    SetFileCallbacks(MacOpen, MacClose, MacRead, MacSeek, MacSize, NoFile);
    SetEngineCallbacks(MacIsFirstPerson, UseSmallTextures, MacReadClock, MacUpdateMouse, MacMalloc, MacFree);
    MakeEngine();
    // The key tables, empty: InitialiseKeytables names their keys from the game's text.
    for (CKeyTable** table : {&gKeyTable, &gKeyTableGame, &gKeyTableCamera, &gKeyTableCheat, &gKeyTableCoaster, &gKeyTableShortcuts, &gKeyTableDebug})
        *table = Zeroed<CKeyTable>(1);
    MakeGround();
    // The fence's pieces are models of the game's, which are not here: each is asked for as type 0, one with no model.
    gRideTypes[0] = Zeroed<tag_sRideAnimSet>(1);
    gGameWorld = new (tpw::ArenaAllocZeroed(sizeof(CWorld))) CWorld;
    gGameWorld->Allocate();
    // The adviser's messages come with the game's files too: none here has anything to say.
    for (AdvisorMessageRecord& record : gAdvisorMessageBlock) record.mScorer = &CAdvisorScoring::_ADVISOR_NO_SCORE;
    char folder[] = "data:levels:made-up";
    gGameWorld->SetupNewLevel(folder);   // its balance files are not there: the zeros stay
    gMainBalance.mValues[kVisitorTypes].mInteger = 1;
    gMainBalance.mValues[kExitLevelSpread].mInteger = 1;   // a visitor is made with a division by each: x86 stops at a 0
    gMainBalance.mValues[kBusStopX].mInteger = 34;   // in front of the gate: the game reads the cells two rows up too, and a stop
    gMainBalance.mValues[kBusStopY].mInteger = 16;   // at (0, 0) would have them off the map, in memory that Windows does not give
    std::puts("     level");
    MakeLand();
    std::puts("     land");
    Hire<CHandyman>(0x218, MapId{IdOf(kPathX, kPathY)});
    std::puts("     cleaner");
    SCR_InitScriptSystem();
    static ESP_CSprite* costume = new ESP_CSprite;
    std::strcpy(costume->mName, "spr_dr");
    costume->mCustomCount = 1;
    costume->mCustom[0] = 5;
    costume->mCustom[1] = 5;
    costume->mActions[0].mFrames = costume->mActions[4].mFrames = 4;
    costume->mActions[10].mFrames = 6;
    // Every set of sprites has the made-up one, three times.
    for (int set = 0; set < kESPGroups; ++set) {
        gESPGroups[set].mFirst = set * 3;
        gESPGroups[set].mCount = 3;
        for (int i = 0; i < 3; ++i) gESPSprites[set * 3 + i] = costume;
    }
    Hire<CEntertainer>(0x214, MapId{IdOf(kStage, kStage)});
    std::puts("     entertainer");
    Hire<CPerson>(0x22c, MapId{IdOf(kStage, kStage)});
    std::puts("     visitor");
    gGameWorld->mF1DA710 = 0;   // the park is open (CWorld::SetParkOpenOrClosed, without the gates, which are a file of the game)
    Turns(2);
    std::puts("     turns");
    // The park as made is saved and opened once first: opening a park plans every walker's route anew.
    if (Check(Save("made"), "the park is saved") && Check(Load("made"), "and opens") && Check(Save("start"), "the starting park is saved") &&
        Check(Load("start"), "and opens too")) {
        const std::string start = Park("start");
        Check(!start.empty() && Save("start-again") && Park("start-again") == start, "saved again it is the same park");
        for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) {
            if (!only.empty() && mod.id != only) continue;
            const Row* found = nullptr;
            for (const Row& row : kRows)
                if (mod.id == row.id) found = &row;
            if (found == nullptr) Check(false, mod.id + ": has no row in tests/host_mod_saves.cpp");
            else Try(mod, *found);
            if (gMadeUpRecord != nullptr) {   // its shop is still in the park: that park is left first
                Mods(nullptr);
                Load("start");
                RemoveRecord();
            }
        }
        for (const tpw::mods::Mod& mod : tpw::mods::Catalog())
            if (mod.saves == SaveLevel::kValues && (only.empty() || mod.id == only)) {   // the first will do: the record is the same for each
                Records(mod);
                break;
            }
        std::printf("---- every mod off again\n");
        Mods(nullptr);
        Check(Load("start") && Save("end") && Park("end") == start, "the starting park is saved as it was before any mod was on");
    }
    std::printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
