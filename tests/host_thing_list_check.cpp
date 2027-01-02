// A saved park whose list of things names one past the table (the port's fix thinglist: CWorld::Load, src/game/World.cpp, and
// CSaveLoad::Load, src/game/save/SaveLoad.cpp). The original followed the saved numbers wherever they pointed. This program
// saves tests/headless_park.h's made-up park with the game's own CSaveLoad::Save, changes one number of the list in the file,
// and loads it: a number past the table in use is refused, as a park the game keeps (PortMissingRides), the file is not
// touched, the world is left with no things in it, and the good park still loads afterwards. The last number of the table is a
// good one. Run by ctest ("thing_list_check") in a build with the port's fixes; no game data, no window.
#include "headless_park.h"

#include <cstring>
#include <string>
#include <vector>

#include "SaveLoad.h"
#include "bfl_ZLib.h"
#include "platform/missing_rides.h"

namespace {

using Bytes = std::vector<uint8_t>;

uint32_t Word(const Bytes& bytes, size_t at) {
    uint32_t word = 0;
    std::memcpy(&word, &bytes[at], 4);
    return word;
}

Bytes ReadFile(const char* path) {
    Bytes bytes;
    std::FILE* const file = std::fopen(path, "rb");
    if (file == nullptr) return bytes;
    uint8_t part[65536];
    for (size_t n; (n = std::fread(part, 1, sizeof part, file)) > 0;) bytes.insert(bytes.end(), part, part + n);
    std::fclose(file);
    return bytes;
}

void WriteFile(const char* path, const Bytes& bytes) {
    std::FILE* const file = std::fopen(path, "wb");
    const bool written = file != nullptr && std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    if (file != nullptr) std::fclose(file);
    Check(written, "the changed park is written");
}

const char* const kGood = "thing_list_good.park";
const char* const kBad = "thing_list_bad.park";

// The park file in two parts: what comes before the packed block, and the modules the block holds.
Bytes gBefore, gModules;

void Split(const Bytes& file) {
    for (size_t at = 0; at + 0x1c < file.size(); ++at) {
        if (Word(file, at) != kZLibTag || Word(file, at + 8) != file.size() - at) continue;
        gBefore.assign(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(at));
        Bytes block(file.begin() + static_cast<std::ptrdiff_t>(at), file.end());
        gModules.resize(Word(file, at + 4));
        const uint32_t size = static_cast<uint32_t>(gModules.size());
        if (LbZLib_PortMemDecompressChecked(block.data(), static_cast<uint32_t>(block.size()), gModules.data(), size) != size) gModules.clear();
        return;
    }
}

// The good park with the word at `at` of its modules changed.
Bytes Changed(size_t at, uint32_t value) {
    Bytes modules = gModules;
    std::memcpy(&modules[at], &value, 4);
    Bytes block(modules.size());
    block.resize(LbZLib_MemCompress(modules.data(), block.data(), static_cast<uint32_t>(modules.size()), nullptr));
    Bytes file = gBefore;
    file.insert(file.end(), block.begin(), block.end());
    return file;
}

int32_t Load(const char* path) { return gSaveLoad.Load(path, nullptr, CSaveLoad::kLoadPark); }

int32_t gGoodThings = 0;

void Case(size_t at, uint32_t value, bool good, const std::string& what) {
    const Bytes file = Changed(at, value);
    WriteFile(kBad, file);
    const int32_t loaded = Load(kBad);
    if (good) {
        Check(loaded == 1 && !gPortBadThingList, what + " is loaded");
        Check(headless::Count().things == gGoodThings, what + ": all its things are there");
        return;
    }
    Check(loaded == 0, what + " is refused");
    Check(gPortBadThingList && PortMissingRides(), what + ": the game is told to keep it");
    Check(gUsedThingHead == nullptr, what + ": the world has no things in it");
    int32_t subscribed = 0;
    for (const CSubscriptionHeader& header : gMessageCentre->mSubscriptions) subscribed += static_cast<int32_t>(header.mTree.mCount);
    Check(subscribed == 0, what + ": nobody is subscribed to messages");
    Check(ReadFile(kBad) == file, what + ": the file is as it was");
    Check(Load(kGood) == 1 && !PortMissingRides() && headless::Count().things == gGoodThings, what + ": the good park loads afterwards");
}

void Run(bool mod) {
    gModLargeCrowds = mod;
    TheGameType().mType = kGameTypeNormal;
    const uint32_t limit = mod ? kThingArrayLarge : kThingArrayOriginal;
    const std::string how = mod ? "the mod on, " : "the mod off, ";
    headless::Park();
    for (int i = 0; i < 40; ++i) headless::AddVisitor(20 + i % 8, 20 + i / 8);
    headless::Turn();
    gGoodThings = headless::Count().things;
    Check(gSaveLoad.Save(kGood, nullptr, CSaveLoad::kLoadPark) == 1, how + "the good park is saved");
    gBefore.clear();
    gModules.clear();
    Split(ReadFile(kGood));
    Check(!gModules.empty(), how + "its modules are unpacked");

    // The head's number and the first next one, side by side; then the third thing's next, by its number and the kind after it.
    const uint32_t head = gUsedThingHead->mF04[0], next = gUsedThingHead->mNextUsed->mF04[0];
    const uint32_t later = gUsedThingHead->mNextUsed->mNextUsed->mNextUsed->mF04[0];
    std::vector<size_t> heads;
    for (size_t at = 0; at + 12 <= gModules.size(); ++at)
        if (Word(gModules, at) == head && Word(gModules, at + 4) == next) heads.push_back(at);
    Check(heads.size() == 1, how + "the list is found once in the file, " + std::to_string(heads.size()));
    if (heads.size() != 1) return;
    const size_t atHead = heads[0], atNext = atHead + 4;
    size_t atLater = atNext + 4;
    while (atLater + 8 <= gModules.size() && (Word(gModules, atLater) != later || Word(gModules, atLater + 4) != Word(gModules, atNext + 4))) ++atLater;
    Check(atLater + 8 <= gModules.size(), how + "and the third thing's next");
    if (atLater + 8 > gModules.size()) return;

    Case(atHead, head, true, how + "the park packed again");
    for (const auto& [at, name] : {std::pair<size_t, const char*>{atHead, "the head"}, {atNext, "the first next"}, {atLater, "a later next"}}) {
        Case(at, limit - 1, true, how + name + " at the table's last number");
        for (const uint32_t value : {limit, limit + 1, 0x10000u, 0x7fffffffu, 0xffffffffu})
            Case(at, value, false, how + name + " at " + std::to_string(value));
    }
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    headless::FixedClock();
    Run(false);
    Run(true);
    if (gFailures == 0) {
        std::remove(kGood);
        std::remove(kBad);
    }
    std::printf("thing list check: %d checks, %d failures, %d stand-in calls\n", gChecks, gFailures, gStandIns);
    return gFailures != 0;
}
