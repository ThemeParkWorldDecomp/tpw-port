// SavedMods.h: the mods a player's saved park was made with (the port's fix savedmods; no Mac code). A park file's header
// has a ride record of 0x100 bytes, of which the game reads the first 0x20 (gParkRequiredRides) and writes the others as
// zeros. With a mod on, a player's own park keeps a small record in those others: each mod's id, version and save level
// (platform/mods.h's SaveLevel), and whether this park needs it to open. CSaveLoad::LoadHeader reads it and refuses a park
// that needs a mod that is not on, as it refuses one whose rides are missing (fix heldpark), and the message and the
// launcher name the mods. With no mod on nothing is written and the file is the original's byte for byte; a published park
// never has one (the server takes only zeros there). The Mac original, the port before 0.9.0 and the PC game never look at
// these bytes.
//
// The record, from byte 0x20 of the ride record (byte 0x525 of the file):
//   0x00  4  "TPWM"
//   0x04  1  the format's number, 1
//   0x05  1  the number of entries
//   0x06  1  how many mods were left out because they did not fit: the record is complete when it is 0
//   0x07  1  the record's length, these 12 bytes with it
//   0x08  4  the FNV-1a of those bytes with these four as zeros, little endian
//   then each entry: flags (bits 0 and 1 the save level, bit 2 "this park needs it", the others 0), the version's three
//   numbers, the FNV-1a of the id (little endian), the length of a name, and the name (ASCII; only of a mod the park needs,
//   so that a game without that mod can still say what it is called)
// and zeros to the end. The mods a park needs come first, then the permanent ones, the values ones and the others, so what
// does not fit is what matters least. A record with another format number, or one that does not check out, is as none: the
// park is judged by its rides, as a park of an earlier version is. Header only and pure, so the tests see what the game does.
#pragma once

// TPW_PORT_FIX savedmods Write | Mac: bytes 0x20 to 0xff of a park's ride record are zeros | Port: with a mod on, a player's own park keeps there which mods it was made with | Why: a park refused for a missing mod can name it, and the launcher can offer to turn it on

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace savedmods {

inline constexpr size_t kStart = 0x20;         // in the ride record
inline constexpr size_t kRoom = 0x100 - kStart;
inline constexpr size_t kHead = 12;
inline constexpr size_t kEntry = 9;            // an entry without its name
inline constexpr size_t kLongestName = 48;
inline constexpr uint8_t kFormat = 1;
inline constexpr uint8_t kMagic[4] = {'T', 'P', 'W', 'M'};

// The save levels, as platform/mods.h's SaveLevel numbers them.
enum Level : uint8_t { kNone, kValues, kNeedsMod, kPermanent };

struct Entry {
    uint32_t id = 0;                  // Hash of the mod's id
    uint8_t version[3] = {0, 0, 0};
    uint8_t level = kNone;
    bool needed = false;              // this park does not open without the mod, whatever the mod's level
    std::string name;                 // empty unless needed
};

struct Record {
    std::vector<Entry> mods;
    uint32_t left = 0;                // mods that were on and did not fit
};

enum class Found { kNothing, kDamaged, kNewer, kRecord };

inline uint32_t Hash(const void* bytes, size_t size) {
    uint32_t hash = 0x811c9dc5u;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ static_cast<const uint8_t*>(bytes)[i]) * 0x01000193u;
    return hash;
}
inline uint32_t Hash(const std::string& id) { return Hash(id.data(), id.size()); }

// "0.1.11" into its three numbers, each at most 255; what is not there is 0.
inline void Version(const std::string& text, uint8_t (&version)[3]) {
    size_t at = 0;
    for (uint8_t& part : version) {
        uint32_t number = 0;
        for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at)
            number = std::min<uint32_t>(number * 10 + static_cast<uint32_t>(text[at] - '0'), 255);
        part = static_cast<uint8_t>(number);
        if (at < text.size() && text[at] == '.') ++at;
    }
}

inline void PutWord(uint8_t* to, uint32_t word) {
    for (int i = 0; i < 4; ++i) to[i] = static_cast<uint8_t>(word >> (8 * i));
}
inline uint32_t GetWord(const uint8_t* from) {
    uint32_t word = 0;
    for (int i = 0; i < 4; ++i) word |= static_cast<uint32_t>(from[i]) << (8 * i);
    return word;
}

inline uint32_t Check(const uint8_t* record, size_t length) {
    uint8_t copy[kRoom];
    std::memcpy(copy, record, length);
    std::memset(copy + 8, 0, 4);
    return Hash(copy, length);
}

// Puts the record of `mods` in the ride record `rides` (0x100 bytes); with none, leaves it as it is.
inline void Write(uint8_t* rides, std::vector<Entry> mods) {
    if (mods.empty()) return;
    const auto rank = [](const Entry& mod) { return mod.needed ? 0 : mod.level == kPermanent ? 1 : mod.level == kNone ? 3 : 2; };
    std::stable_sort(mods.begin(), mods.end(), [&](const Entry& a, const Entry& b) { return rank(a) < rank(b); });
    uint8_t* const record = rides + kStart;
    std::memset(record, 0, kRoom);
    size_t length = kHead, count = 0;
    for (const Entry& mod : mods) {
        const std::string name = mod.needed ? mod.name.substr(0, kLongestName) : std::string();
        if (length + kEntry + name.size() > kRoom) break;
        uint8_t* const entry = record + length;
        entry[0] = static_cast<uint8_t>((mod.level & 3) | (mod.needed ? 4 : 0));
        std::memcpy(entry + 1, mod.version, 3);
        PutWord(entry + 4, mod.id);
        entry[8] = static_cast<uint8_t>(name.size());
        std::memcpy(entry + kEntry, name.data(), name.size());
        length += kEntry + name.size();
        ++count;
    }
    std::memcpy(record, kMagic, 4);
    record[4] = kFormat;
    record[5] = static_cast<uint8_t>(count);
    record[6] = static_cast<uint8_t>(std::min<size_t>(mods.size() - count, 255));
    record[7] = static_cast<uint8_t>(length);
    PutWord(record + 8, Check(record, length));
}

// Reads the record of the ride record `rides` (0x100 bytes). `out` is filled only when the answer is kRecord.
inline Found Read(const uint8_t* rides, Record& out) {
    const uint8_t* const record = rides + kStart;
    if (std::all_of(record, record + kRoom, [](uint8_t byte) { return byte == 0; })) return Found::kNothing;
    if (std::memcmp(record, kMagic, 4) != 0) return Found::kDamaged;
    if (record[4] > kFormat) return Found::kNewer;
    const size_t length = record[7];
    if (record[4] != kFormat || length < kHead || length > kRoom || GetWord(record + 8) != Check(record, length)) return Found::kDamaged;
    Record read;
    read.left = record[6];
    size_t at = kHead;
    for (size_t i = 0; i < record[5]; ++i) {
        if (at + kEntry > length) return Found::kDamaged;
        const uint8_t* const entry = record + at;
        const size_t name = entry[8];
        if ((entry[0] & ~7) != 0 || name > kLongestName || at + kEntry + name > length) return Found::kDamaged;
        Entry mod;
        mod.level = entry[0] & 3;
        mod.needed = (entry[0] & 4) != 0;
        std::memcpy(mod.version, entry + 1, 3);
        mod.id = GetWord(entry + 4);
        mod.name.assign(reinterpret_cast<const char*>(entry + kEntry), name);
        // a needed mod has a name that can be shown, the others none
        if (mod.needed == mod.name.empty()) return Found::kDamaged;
        for (char c : mod.name)
            if (c < 0x20 || c > 0x7e) return Found::kDamaged;
        for (const Entry& other : read.mods)
            if (other.id == mod.id) return Found::kDamaged;
        read.mods.push_back(mod);
        at += kEntry + name;
    }
    if (at != length || read.mods.empty()) return Found::kDamaged;
    out = read;
    return Found::kRecord;
}

// ---- the mods of this game, which the launcher tells it before it starts (launcher/main.cpp)

enum class State : uint8_t {
    kOn,
    kOff,         // it can be turned on in the launcher
    kNoFiles,     // its content has not been added in the launcher
    kNotHere      // this game does not have it
};

struct Numbers {
    bool type = false;            // ride types (a .sam's Info.Id); otherwise ride numbers (a bit of the ride record)
    uint32_t first = 0, last = 0;
};

struct Mod {
    std::string id, name, version;
    uint8_t level = kNone;
    State state = State::kOff;
    std::vector<Numbers> numbers;   // the numbers a park keeps of its things (tpw-mods's NUMBERS.md)
    bool (*inPark)() = nullptr;     // besides those, whether the park in play needs it (a world of the mod's own)

    bool Owns(bool type, uint32_t number) const {
        return std::any_of(numbers.begin(), numbers.end(),
                           [&](const Numbers& own) { return own.type == type && number >= own.first && number <= own.last; });
    }
};

// A mod a refused park needs.
struct Missing {
    std::string id;       // empty when this game does not have it
    std::string name;
    State state = State::kNotHere;
};

inline std::vector<Mod> gMods;
inline bool gModsKnown = false;            // the launcher has told them (a game started without it holds no park for a mod)
inline std::vector<Missing> gMissing;      // what the last park CSaveLoad::Load refused needs; empty when its record named none
// What a refused park lacks.
struct Refused {
    std::vector<Missing> mods;
    uint32_t goldRides = 0;       // Gold Edition rides
    bool others = false;          // something no mod here has and turning a mod on cannot give
};
// Told of each refused park: the launcher's note for its offer (launcher/main.cpp).
inline void (*gTellRefused)(const Refused& refused) = nullptr;

inline bool RideBit(const uint8_t* rides, uint32_t number) {
    return number >= 1 && number <= 256 && (rides[(number - 1) >> 3] & (1 << ((number - 1) & 7))) != 0;
}

// The entries of a park that is being saved: every mod that is on. `rides` is the ride record as it goes out; `hasType`
// answers whether the park has a thing whose type is in first to last. A park needs a mod when it has one of the mod's
// numbers or types in it, whatever the mod's level, and when the mod says so itself; a needs-mod mod without any of these
// cannot tell, so every park saved with it on needs it.
template <class HasType>
std::vector<Entry> Entries(const std::vector<Mod>& mods, const uint8_t* rides, HasType hasType) {
    std::vector<Entry> entries;
    for (const Mod& mod : mods) {
        if (mod.state != State::kOn) continue;
        Entry entry;
        entry.id = Hash(mod.id);
        Version(mod.version, entry.version);
        entry.level = mod.level;
        entry.needed = mod.inPark != nullptr && mod.inPark();
        for (const Numbers& own : mod.numbers) {
            if (own.type) entry.needed = entry.needed || hasType(own.first, own.last);
            else
                for (uint32_t number = own.first; number <= own.last && !entry.needed; ++number)
                    entry.needed = RideBit(rides, number);
        }
        if (mod.level == kNeedsMod && mod.numbers.empty() && mod.inPark == nullptr) entry.needed = true;
        if (entry.needed) entry.name = mod.name;
        entries.push_back(entry);
    }
    return entries;
}

// The mods of `record` a park needs and `mods` has not got on.
inline std::vector<Missing> NotOn(const Record& record, const std::vector<Mod>& mods) {
    std::vector<Missing> missing;
    for (const Entry& entry : record.mods) {
        if (!entry.needed) continue;
        const auto here = std::find_if(mods.begin(), mods.end(), [&](const Mod& mod) { return Hash(mod.id) == entry.id; });
        if (here == mods.end()) missing.push_back({"", entry.name, State::kNotHere});
        else if (here->state != State::kOn) missing.push_back({here->id, here->name, here->state});
    }
    return missing;
}

// The log's lines about the record of a park that is being loaded: a mod that changed values in it and is not on (the park
// opens all the same), and mods the record had no room for.
inline std::vector<std::string> Lines(const Record& record, const std::vector<Mod>& mods) {
    std::vector<std::string> lines;
    for (const Entry& entry : record.mods) {
        if (entry.needed || entry.level == kNone) continue;
        const auto here = std::find_if(mods.begin(), mods.end(), [&](const Mod& mod) { return Hash(mod.id) == entry.id; });
        if (here == mods.end()) lines.push_back("the park was saved with a mod this game does not have; it opens without it");
        else if (here->state != State::kOn) lines.push_back("the park was saved with " + here->id + " on, which is off now; it opens without it");
    }
    if (record.left != 0) lines.push_back("the park's list of mods had no room for " + std::to_string(record.left) + " more");
    return lines;
}

// What a refused park lacks: the mods its record named, and for the rides `rides` (the bits the game has not got) and the
// ride type `type` (0: none) the mods that own them, which is all a park without a record tells.
inline Refused WhatIsMissing(const std::vector<Missing>& named, const std::vector<Mod>& mods, const uint8_t* rides, uint32_t type) {
    Refused refused;
    refused.mods = named;
    const auto owner = [&](bool ofType, uint32_t number) {
        for (const Mod& mod : mods) {
            if (!mod.Owns(ofType, number)) continue;
            // on, and its thing is missing all the same (a Bonus Disk ride the import lacks): turning it on gives nothing
            if (mod.state == State::kOn) return false;
            if (std::none_of(refused.mods.begin(), refused.mods.end(), [&](const Missing& m) { return m.id == mod.id; }))
                refused.mods.push_back({mod.id, mod.name, mod.state});
            return true;
        }
        // a mod this game does not have, which the record has named
        return std::any_of(named.begin(), named.end(), [](const Missing& m) { return m.state == State::kNotHere; });
    };
    for (uint32_t number = 1; number <= 256; ++number) {
        if (!RideBit(rides, number)) continue;
        if (number <= 200) ++refused.goldRides;
        else if (!owner(false, number)) refused.others = true;
    }
    if (type != 0 && !owner(true, type)) refused.others = true;
    return refused;
}

}  // namespace savedmods

