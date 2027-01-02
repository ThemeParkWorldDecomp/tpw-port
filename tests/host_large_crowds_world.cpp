// The large-crowds mod (include/LargeCrowds.h) in a whole park, without game data or a window: tests/headless_park.h's made-up
// park, the game's own turns, arrivals, saves, sprite lists and primitives. One part a run, by the argument:
//   count    exactly 10,000 visitors come and no more; one goes home and one comes; a load stops when the park fills up under
//            it; at the table's reserve nobody comes; with the mod off the park stops at the original's 1,500, and the online
//            game at 500 with the mod on
//   save     a park with things past the original's table is saved and loaded, the same park; it is marked, and a game without
//            the mod and an online game refuse it and leave the file alone; a park that stayed inside the original's table
//            carries no mark and loads without the mod; a published park carries no mark
//   sprites  10,000 people in one sixteenth of the map are all listed, sorted and drawn; without the mod the original's 2,048
//   speed    how long a game turn and a picture's lists take with 10,000 visitors, printed, with a generous bound
#include "headless_park.h"

#include <array>
#include <chrono>
#include <cmath>
#include <random>
#include <set>
#include <vector>

#include "HLSprite.h"
#include "LargeCrowdSprites.h"
#include "MapWho.h"
#include "SaveLoad.h"
#include "TPEngine.h"
#include "bfl_ZLib.h"
#include "m3d2.h"
#include "platform/d3d_types.h"
#include "platform/missing_rides.h"
#include "sprite_engine.h"
#include "tb_ddraw.h"
#include "tb_drawprimitive.h"
#include "tb_init_dependencies.h"
#include "tb_matrix.h"
#include "tb_printf_opengl.h"
#include "tb_rendermemory.h"
#include "tb_resource_display.h"
#include "tb_resource_system.h"

namespace {

using headless::Count;
using headless::Counts;

void Mode(bool mod, GameType type) {
    gModLargeCrowds = mod;
    TheGameType().mType = type;
}

std::string Number(int64_t value) { return std::to_string(value); }

void Crowd(int32_t visitors) {
    for (int32_t i = 0; i < visitors; ++i) headless::AddVisitor(4 + i % 120, 4 + i / 120 % 120);
}

// A bus with `people` on board, its doors open: the game's own arrivals let them out, one a turn.
void Load(int32_t people) {
    CArrival& arrival = gGameWorld->mArrival;
    arrival.mOffloading = 1;
    arrival.mPeopleOnBus = people;
}

// The most visitors the park had over `turns` turns.
int32_t MostOver(int32_t turns) {
    int32_t most = 0;
    for (int32_t i = 0; i < turns; ++i) {
        headless::Turn();
        most = std::max(most, Count().visitors);
    }
    return most;
}

void SendHome() {
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* const thing = static_cast<CThing*>(entry->mThing);
        if (thing->mKind != 1 || thing->mDead != 0) continue;
        thing->KillMe();
        return;
    }
}

// ---- count

void CountPart() {
    // The game's own arrivals bring the last visitors, in loads of 20 or more as the park has room for.
    Mode(true, kGameTypeNormal);
    headless::Park();
    headless::MakeBus();
    Check(gThingTableLimit == kThingArrayLarge, "the mod on, offline: the large table");
    Crowd(tpw::kLargeCrowdsVisitors - 50);
    Check(Count().visitors == 9950, "9,950 visitors made");
    int32_t turns = 0;
    int32_t most = 0;
    while (most < tpw::kLargeCrowdsVisitors && turns < 400) {
        most = std::max(most, MostOver(1));
        ++turns;
    }
    std::printf("10,000 visitors after %d turns\n", turns);
    Check(Count().visitors == 10000, "exactly 10,000 visitors came, there are " + Number(Count().visitors));
    most = MostOver(120);
    Check(most == 10000, "the 10,001st visitor does not come, the most was " + Number(most));
    Check(Count().visitors == 10000, "the 10,000 stay");

    SendHome();
    Check(Count().visitors == 9999, "one goes home");
    Check(gGameWorld->mArrival.HowManyPeople() == 1, "there is room for one at once, before the game has taken the one who went off its table");
    most = MostOver(60);
    Check(Count().visitors == 10000, "and one comes, there are " + Number(Count().visitors));
    Check(most == 10000, "and only one, the most was " + Number(most));

    // A load bigger than the room there is, as when the player hires or the count was taken before others came.
    for (int i = 0; i < 7; ++i) SendHome();
    headless::Turn();
    Load(500);
    most = MostOver(60);
    Check(Count().visitors == 10000 && most == 10000, "a load of 500 with room for 7 ends at 10,000, the most was " + Number(most));
    Check(Count().highest < kThingArrayOriginal, "10,000 visitors alone are inside the original's table");

    // The reserve: the table nearly full of other things.
    headless::Park();
    headless::MakeBus();
    while (Count().things < tpw::ThingsBeforeReserve() - 5) {
        const int32_t room = tpw::ThingsBeforeReserve() - 5 - Count().things;
        for (int32_t i = 0; i < room; ++i) headless::MakeSingle<CUIMsgReceiver>(0xc);
    }
    Load(100);
    MostOver(30);
    Check(Count().visitors == 5, "five things before the reserve five visitors come, there are " + Number(Count().visitors));
    Check(Count().things == tpw::ThingsBeforeReserve(), "and the reserve is whole");
    MostOver(30);
    Check(Count().visitors == 5, "then nobody");

    // The mod off: the original's table and its 1,500. (The original counts the visitors every 20 seconds, so the loads are 30
    // seconds apart here.)
    Mode(false, kGameTypeNormal);
    headless::Park();
    headless::MakeBus();
    headless::Slot(179, 30);
    Check(gThingTableLimit == kThingArraySize, "the mod off: the original's table");
    Crowd(1470);
    most = MostOver(700);
    Check(Count().visitors == 1500 && most == 1500, "the mod off: the original's 1,500, the most was " + Number(most));

    Mode(true, kGameTypeOnline);
    headless::Park();
    headless::MakeBus();
    headless::Slot(179, 30);
    Check(gThingTableLimit == kThingArraySize, "the mod on, online: the original's table");
    Crowd(470);
    most = MostOver(700);
    Check(Count().visitors == 500 && most == 500, "the mod on, online: 500, the most was " + Number(most));
}

// ---- save

using Bytes = std::vector<uint8_t>;

Bytes ReadFile(const std::string& path) {
    Bytes bytes;
    std::FILE* const file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return bytes;
    std::fseek(file, 0, SEEK_END);
    bytes.resize(static_cast<size_t>(std::ftell(file)));
    std::fseek(file, 0, SEEK_SET);
    if (std::fread(bytes.data(), 1, bytes.size(), file) != bytes.size()) bytes.clear();
    std::fclose(file);
    return bytes;
}

// The file's ride record: after the version word, the language byte and the 0x500 bytes of the legal text.
constexpr size_t kRideRecord = 4 + 1 + 0x500;
bool Marked(const Bytes& file) {
    return file.size() > kRideRecord + 0x20 && (file[kRideRecord + tpw::kLargeCrowdsMarkByte] & tpw::kLargeCrowdsMarkBit) != 0;
}

using headless::Modules;

void CheckSame(const Bytes& a, const Bytes& b, const std::string& what) {
    size_t differ = 0;
    size_t first = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        if (a[i] != b[i] && differ++ == 0) first = i;
    Check(!a.empty() && a.size() == b.size() && differ == 0,
          what + ": " + Number(static_cast<int64_t>(a.size())) + " and " + Number(static_cast<int64_t>(b.size())) + " bytes, " +
              Number(static_cast<int64_t>(differ)) + " differ, the first at " + Number(static_cast<int64_t>(first)));
}

// The things in the order of the world's list: its row in the table, its kind, and the number it gives itself.
std::vector<std::array<int32_t, 3>> Things() {
    std::vector<std::array<int32_t, 3>> things;
    for (const CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* const thing = static_cast<CThing*>(entry->mThing);
        things.push_back({static_cast<int32_t>(entry->mF04[0]), thing->mKind, thing->GetThingId().mIndex});
    }
    return things;
}

int32_t SavePark(const std::string& path, CSaveLoad::LoadType type = CSaveLoad::kLoadPark) {
    const headless::RouteWords putAway;
    return gSaveLoad.Save(path.c_str(), nullptr, type);
}
int32_t LoadPark(const std::string& path) { return gSaveLoad.Load(path.c_str(), nullptr, CSaveLoad::kLoadPark); }

void Staff(int32_t count) {
    for (int32_t i = 0; i < count; ++i) new (tpw::ArenaAlloc(0x218)) CHandyman(headless::Cell(4 + i % 120, 100 + i / 120));
}

void SavePart() {
    const std::string made = "large_crowds_made.park", big = "large_crowds_big.park", again = "large_crowds_again.park", small = "large_crowds_small.park",
                      without = "large_crowds_without.park", published = "large_crowds_published.park";
    for (const std::string& path : {made, big, again, small, without, published}) std::remove(path.c_str());

    Mode(true, kGameTypeNormal);
    headless::Park();
    Crowd(tpw::kLargeCrowdsVisitors);
    Staff(400);
    for (int i = 0; i < 3; ++i) headless::Turn();
    const Counts before = Count();
    std::printf("the park: %d visitors, %d things, the highest number %d\n", before.visitors, before.things, before.highest);
    Check(before.visitors == 10000 && before.highest >= kThingArrayOriginal, "a full park goes past the original's table");
    // The park as made is saved and opened once first: opening a park plans every walker's route anew and clears what the
    // made-up park left in parts of records nobody uses.
    Check(SavePark(made) == 1 && LoadPark(made) == 1, "the park as made is saved and opened");
    Check(Count().visitors == 10000 && Count().things == before.things && Count().highest == before.highest, "all of it");
    Check(SavePark(big) == 1, "it is saved");
    const Bytes file = ReadFile(big);
    std::printf("the file: %zu bytes, %zu unpacked\n", file.size(), Modules(file).size());
    Check(Marked(file), "its file is marked");

    const std::vector<std::array<int32_t, 3>> things = Things();
    Check(LoadPark(big) == 1, "it loads with the mod on, error " + Number(gSaveLoad.mError));
    Check(gThingTableLimit == kThingArrayLarge, "into the large table");
    Check(Count().visitors == 10000 && Things() == things, "the same things with the same numbers in the same order");
    int32_t free = 0;
    for (const CThingArrayEntry* entry = gFreeThingHead; entry != nullptr; entry = entry->mNextFree) ++free;
    Check(free == gThingTableLimit - 1 - Count().things, "every entry without a thing is free again, there are " + Number(free));
    Check((gParkRequiredRides[tpw::kLargeCrowdsMarkByte] & tpw::kLargeCrowdsMarkBit) == 0, "the mark is not a ride the park needs");
    Check(SavePark(again) == 1, "it is saved again");
    CheckSame(Modules(file), Modules(ReadFile(again)), "the same park, byte for byte");
    Check(Marked(ReadFile(again)), "and marked again");
    for (int i = 0; i < 3; ++i) headless::Turn();
    Check(Count().visitors == 10000, "the loaded park runs");

    Check(SavePark(published, CSaveLoad::kLoadOnline) == 1, "the park is published");
    Check(!Marked(ReadFile(published)), "a published park has no mark");

    // Without the mod, as every port since 0.4.0 without it: a ride is missing, so the park is refused and kept.
    for (const bool online : {false, true}) {
        const std::string how = online ? "the mod on, in the online game: " : "the mod off: ";
        Mode(online, online ? kGameTypeOnline : kGameTypeNormal);
        headless::Park();
        Crowd(3);
        Check(LoadPark(big) == 0, how + "the marked park is refused");
        Check(PortMissingRides(), how + "as a park with a ride that is not there, which the game keeps");
        Check(Count().visitors == 3, how + "the park in play is untouched");
        CheckSame(file, ReadFile(big), how + "the file is as it was");
    }

    // A park inside the original's table is an ordinary park.
    Mode(true, kGameTypeNormal);
    headless::Park();
    Crowd(2000);
    Staff(20);
    for (int i = 0; i < 3; ++i) headless::Turn();
    Check(SavePark(made) == 1 && LoadPark(made) == 1, "a small park as made is saved and opened");
    Check(SavePark(small) == 1 && !Marked(ReadFile(small)), "a park of 2,000 visitors is saved without a mark");
    const std::vector<std::array<int32_t, 3>> few = Things();
    Mode(false, kGameTypeNormal);
    Check(LoadPark(small) == 1, "it loads with the mod off, error " + Number(gSaveLoad.mError));
    Check(gThingTableLimit == kThingArraySize && Things() == few, "into the original's table, the same things");
    Check(SavePark(without) == 1, "the game without the mod saves it");
    CheckSame(Modules(ReadFile(small)), Modules(ReadFile(without)), "the same park as with the mod");
    if (gFailures == 0)
        for (const std::string& path : {made, big, again, small, without, published}) std::remove(path.c_str());
}

// ---- sprites

// A renderer that only counts what it is given.
class CountingPrimitives : public CDrawPrimitive {
public:
    int32_t Init() override { return 1; }
    int32_t SetBlendingMode(int32_t) override { return 1; }
    int32_t SetTexture(int32_t, void*) override { return 1; }
    int32_t Execute(SPrimitive* primitive) override {
        ++mPrimitives;
        mCorners += primitive->mVertexCount;
        mIndices += primitive->mIndexCount;
        mMost = std::max(mMost, primitive->mVertexCount);
        const uint16_t* const indices = reinterpret_cast<const uint16_t*>(primitive->mIndexData);
        const SFVF_TLCTEX* const corners = reinterpret_cast<const SFVF_TLCTEX*>(primitive->mVertexData);
        // Every sprite has its own colour: the six corners its two triangles name must be that sprite's four.
        for (int32_t i = 0; i + 6 <= primitive->mIndexCount; i += 6) {
            const uint32_t colour = corners[indices[i]].colour;
            bool own = mSeen.insert(colour).second;
            for (int k = 0; k < 6; ++k) own = own && indices[i + k] < primitive->mVertexCount && corners[indices[i + k]].colour == colour;
            if (!own) ++mWrong;
        }
        return 1;
    }
    int32_t ExecuteShadow(SPrimitive*) override { return 1; }
    int32_t SetFogParameters(float, float, uint32_t) override { return 1; }
    int32_t BeginDraw() override { return 1; }
    int32_t EndDraw() override { return 1; }
    int32_t DrawTestPoly() override { return 1; }
    int32_t DrawFilledBox(float, float, float, float, int32_t, CTextureBase*) override { return 1; }

    int64_t mCorners = 0, mIndices = 0;
    int32_t mPrimitives = 0, mMost = 0, mWrong = 0;
    std::set<uint32_t> mSeen;
};

void SpriteFile() {
    static CSpriteFileIO file;
    static SSpriteEngineData* const record = static_cast<SSpriteEngineData*>(std::calloc(1, sizeof(SSpriteEngineData)));
    file.mCount = 1;
    file.mRecords = record;
    for (int set = 0; set < kESPGroups; ++set) gESPSprites[set]->mFile = &file;
}

// What ESP_InitialiseAndLoadSprites does for the lists.
void SpriteLists() {
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column) {
            CSpriteList& list = gHLSpriteLists[row * 4 + column];
            list.Close();
            gESPListInstances[row][column] = list.Init(gModLargeCrowds ? tpw::kSpriteStorage : tpw::kOriginalSprites);
        }
    gESPGlobalList.Close();
    gESPGlobalInstances = gESPGlobalList.Init(0x20);
    gESPCellsWide = gESPCellsHigh = headless::kLevelSide / 4 + 1;
    gESPDrawEnabled = 1;
}

int32_t Listed() {
    int32_t listed = gESPGlobalCount;
    for (const auto& row : gESPCellCounts)
        for (const int32_t count : row) listed += count;
    return listed;
}

void Lists(bool mod, int32_t visitors, int32_t expected) {
    const std::string how = mod ? "the mod on: " : "the mod off: ";
    Mode(mod, kGameTypeNormal);
    headless::Park();
    SpriteFile();
    SpriteLists();
    for (int32_t i = 0; i < visitors; ++i) headless::AddVisitor(1 + i % 30, 1 + i / 30 % 30);   // one sixteenth of the map
    headless::Turn();
    SCR_ScriptTick();
    gGameWorld->UpdateThingsInEngine(0.5f);
    SCR_BuildScriptSpriteList();
    std::printf("%s%d visitors, %d sprites listed, %d in the first sixteenth\n", how.c_str(), visitors, Listed(), gESPCellCounts[0][0]);
    Check(Count().visitors == visitors, how + "the visitors are made");
    Check(gESPCellCounts[0][0] == expected, how + Number(expected) + " of " + Number(visitors) + " people are listed");
    Check(gHLSpriteLists[0].mCount == gESPCellCounts[0][0], how + "the engine's list has them");
    std::set<const SSpriteGameData*> different(gESPListInstances[0][0], gESPListInstances[0][0] + gESPCellCounts[0][0]);
    Check(static_cast<int32_t>(different.size()) == gESPCellCounts[0][0], how + "each once");

    // The sprite manager takes them for the picture.
    static std::unique_ptr<CSpriteManager> manager = std::make_unique<CSpriteManager>();
    manager->mF2404 = manager->mF2408 = 0;
    SSpriteGameData* const any = gESPListInstances[0][0][0];
    int32_t taken = 0, partial = 0;
    const int32_t offered = tpw::kSpriteStorage + 10;
    for (int32_t i = 0; i < offered; ++i) {
        taken += manager->AddSprite(any);
        partial += manager->AddPartialSprite(any);
    }
    const int32_t room = mod ? tpw::kSpriteStorage : tpw::kOriginalSprites;
    Check(taken == room && manager->mF2404 == room, how + "a picture takes " + Number(room) + " sprites, it took " + Number(taken));
    Check(partial == room && manager->mF2408 == room, how + "and as many partial ones, it took " + Number(partial));
    manager->mF2404 = manager->mF2408 = 0;
}

// The list of sprites on the screen itself has room for 0x20; the large table's bound holds for it too.
void ScreenList() {
    Mode(true, kGameTypeNormal);
    headless::Park();
    SpriteFile();
    SpriteLists();
    for (int i = 0; i < 100; ++i) headless::AddVisitor(1 + i % 30, 1);
    headless::Turn();
    SCR_ScriptTick();
    for (int32_t handle = 1; handle < gScriptTableSize; ++handle) {
        tagSCRIPT* const script = static_cast<Ptr32<tagSCRIPT>*>(gScriptTable)[handle];
        if (script != nullptr) reinterpret_cast<uint32_t*>(script)[0xc4 / 4] |= 0x40000;
    }
    SCR_BuildScriptSpriteList();
    Check(gESPGlobalCount == 0x20, "a full list of sprites on the screen takes no more, it has " + Number(gESPGlobalCount));
}

void Sorting() {
    std::mt19937 random(7);
    std::vector<SSpriteGameData*> work;
    int32_t wrong = 0;
    for (int round = 0; round < 400; ++round) {
        const int count = static_cast<int>(random() % 300);
        std::vector<SSpriteGameData> one(static_cast<size_t>(count)), two(static_cast<size_t>(count));
        SSpriteGroup walked, sorted;
        walked.mFirst = sorted.mFirst = nullptr;
        for (int i = 0; i < count; ++i) {
            const uint32_t pick = random() % 100;
            float depth = static_cast<float>(random() % (round % 2 == 0 ? 20 : 100000)) / 16.0f;
            if (round % 5 == 0 && pick < 3) depth = std::nanf("");
            if (pick == 50) depth = INFINITY;
            if (pick == 51) depth = -0.0f;
            one[static_cast<size_t>(i)].mDepth = two[static_cast<size_t>(i)].mDepth = depth;
            tpw::InsertByDepth(walked, &one[static_cast<size_t>(i)]);
            two[static_cast<size_t>(i)].mNext = sorted.mFirst;
            sorted.mFirst = &two[static_cast<size_t>(i)];
        }
        tpw::SortByDepth(sorted, work);
        const SSpriteGameData* a = walked.mFirst;
        const SSpriteGameData* b = sorted.mFirst;
        for (; a != nullptr && b != nullptr; a = a->mNext, b = b->mNext)
            if (a - one.data() != b - two.data()) break;
        if (a != nullptr || b != nullptr) ++wrong;
    }
    Check(wrong == 0, "sorted at once the sprites are in the order the original's walk gives, " + Number(wrong) + " of 400 lists differ");
}

// One kind of sprite, more of them than the corners' 16-bit numbers reach.
void Primitives() {
    Mode(true, kGameTypeNormal);
    headless::Park();
    Check(RenderMemory_Init() != 0, "the memory of the picture is made");
    gei_System.mRenderer = 1;
    gei_Display.mFlags = 0;
    gei_LightManager->mF04 = 0xffffffffu;
    if (gei_DDraw == nullptr) gei_DDraw = new CDirectDraw;   // no device: what a primitive asks of it is its maker's number
    CountingPrimitives primitives;
    gei_DrawPrimitive = &primitives;
    primitives.mFields[2] = 0xffffffffu;   // every primitive is executed at once
    constexpr int32_t kSprites = 40000;
    int32_t refused = 0;
    primitives.mCurrent = nullptr;
    for (int32_t i = 0; i < kSprites; ++i) {
        // Every seventh crosses the edge of the picture, so that it is clipped and has other corners.
        const float x = i % 7 == 0 ? 0.95f : static_cast<float>(i % 100) / 200.0f;
        float corners[4][4] = {{x, 0.1f, 0.5f, 1.0f}, {x + 0.1f, 0.1f, 0.5f, 1.0f}, {x + 0.1f, 0.2f, 0.5f, 1.0f}, {x, 0.2f, 0.5f, 1.0f}};
        SSpriteDrawParameters sprite{};
        sprite.mVertices = corners;
        sprite.mF08 = i + 1;
        sprite.mBlendingMode = 1;
        sprite.mU1 = sprite.mV1 = 1.0f;
        refused += primitives.AddSprite(&sprite, -1) != 1;
    }
    Check(primitives.ExecuteCurrentPrimitive(-1.0f) == 1, "the last primitive is drawn");
    std::printf("%d sprites: %d primitives, %lld corners, at most %d in one\n", kSprites, primitives.mPrimitives,
                static_cast<long long>(primitives.mCorners), primitives.mMost);
    Check(refused == 0, "no sprite is refused");
    Check(static_cast<int32_t>(primitives.mSeen.size()) == kSprites, "every sprite is drawn, " + Number(static_cast<int64_t>(primitives.mSeen.size())));
    Check(primitives.mWrong == 0, "from its own corners, " + Number(primitives.mWrong) + " are not");
    Check(primitives.mPrimitives > 1 && primitives.mMost <= 0x10000, "no primitive has more corners than 16 bits number");
    gei_DrawPrimitive = nullptr;
}

void SpritesPart() {
    Lists(false, 3000, tpw::kOriginalSprites);
    Lists(true, 10000, 10000);
    ScreenList();
    Sorting();
    Primitives();
}

// ---- speed

using Clock = std::chrono::steady_clock;
double Milliseconds(Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); }

// Paths of one cell with two cells of grass between them in a square of the map, each joined to its neighbours. 51 cells a side
// are about 1,400 cells of path (10,000 visitors are seven to a cell), 15 a side are 125 (eighty to a cell, one packed crowd).
void PathGrid(int from, int to) {
    const auto path = [&](int x, int y) { return x >= from && x < to && y >= from && y < to && (x % 3 == 0 || y % 3 == 0); };
    for (int y = 0; y < headless::kLevelSide; ++y)
        for (int x = 0; x < headless::kLevelSide; ++x) {
            CMapCell& cell = gGameWorld->mMapCells[x + y * headless::kLevelSide];
            cell.mType = static_cast<CELL_MODES>(path(x, y) ? headless::kPathCell : 0);
            cell.mNeighbours = path(x, y) ? static_cast<uint8_t>((path(x, y - 1) ? 1 : 0) | (path(x + 1, y) ? 4 : 0) |
                                                                 (path(x, y + 1) ? 0x10 : 0) | (path(x - 1, y) ? 0x40 : 0))
                                          : 0;
        }
}

struct Times {
    double turn = 0, first = 0, longest = 0, frame = 0, lists = 0;
};
// The visitors are made all at once (aTurn 0), and then walk, think and stop in step, or aTurn of them before each of the turns
// that fill the park, as a played park's come one by one.
Times Measure(bool mod, int32_t visitors, int32_t turns, int side, int32_t aTurn = 0) {
    Mode(mod, kGameTypeNormal);
    headless::Park();
    SpriteFile();
    SpriteLists();
    const int kFrom = 36, kTo = kFrom + side;
    PathGrid(kFrom, kTo);
    const Clock::time_point filling = Clock::now();
    for (int32_t i = 0, at = 0; i < visitors; ++at) {
        const int x = kFrom + at % (kTo - kFrom), y = kFrom + at / (kTo - kFrom) % (kTo - kFrom);
        if (x % 3 != 0 && y % 3 != 0) continue;
        headless::AddVisitor(x, y);
        ++i;
        if (aTurn != 0 && i % aTurn == 0) headless::Turn();
    }
    const double filled = Milliseconds(filling);
    Times times;
    for (int32_t i = 0; i < turns; ++i) {
        const Clock::time_point turn = Clock::now();
        headless::Turn();
        const double took = Milliseconds(turn);
        times.turn += took / turns;
        if (i == 0) times.first = took;   // made all at once they all think in this one
        else times.longest = std::max(times.longest, took);
        const Clock::time_point frame = Clock::now();
        gGameWorld->UpdateThingsInEngine(0.5f);
        SCR_ScriptTick();
        times.frame += Milliseconds(frame) / turns;
        const Clock::time_point lists = Clock::now();
        SCR_BuildScriptSpriteList();
        times.lists += Milliseconds(lists) / turns;
    }
    std::printf("%5d visitors, the mod %s, %d cells a side, %s: a game turn %.2f ms (the first %.2f, the longest after it %.2f), "
                "a picture's moves and scripts %.2f ms, its lists %.2f ms, %d sprites listed; made in %.0f ms\n",
                visitors, mod ? "on" : "off", side, aTurn != 0 ? "come one after another" : "made all at once", times.turn,
                times.first, times.longest, times.frame, times.lists, Listed(), filled);
    Check(Count().visitors >= visitors, "the visitors stay while the time is taken, there are " + Number(Count().visitors));
    return times;
}

void SpeedPart(int32_t turns) {
    Measure(false, 1500, turns, 51);
    const struct {
        int side;
        int32_t aTurn;
    } parks[] = {{51, 0}, {15, 0}, {15, 20}};
    for (const auto& park : parks) {
        const Times full = Measure(true, 10000, turns, park.side, park.aTurn);
        Check(Listed() == 10000, "every visitor is in the picture's lists, there are " + Number(Listed()));
        // A game turn is due every 248 ms. The bound is far above what any machine the tests run on needs, so that a slow or busy
        // one does not fail it; the printed times are the measurement.
        Check(full.turn < 2000.0, "a game turn with 10,000 visitors takes less than two seconds");
        Check(full.frame + full.lists < 1000.0, "a picture's work for 10,000 visitors takes less than one second");
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    headless::FixedClock();
    const std::string part = argc > 1 ? argv[1] : "";
    if (part == "count") CountPart();
    else if (part == "save") SavePart();
    else if (part == "sprites") SpritesPart();
    else if (part == "speed") SpeedPart(argc > 2 ? std::atoi(argv[2]) : 100);
    else Check(false, "the argument is count, save, sprites or speed");
    std::printf("large crowds, %s: %d checks, %d failures, %d stand-in calls\n", part.c_str(), gChecks, gFailures, gStandIns);
    return gFailures != 0;
}
