// The record of mods in a saved park (fix savedmods, include/SavedMods.h) and the launcher's note of a refused park
// (launcher/ui/held_park.h), on made-up mods: no game data, no file, no window. What the game's own save and load do with the
// record is tests/host_mod_saves.cpp's.
#include "SavedMods.h"
#include "held_park.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

int gChecks = 0, gFailures = 0;

void Check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) ++gFailures;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

using namespace savedmods;

struct Rides {
    uint8_t bytes[0x100] = {};
    void Need(uint32_t number) { bytes[(number - 1) >> 3] |= static_cast<uint8_t>(1 << ((number - 1) & 7)); }
    void Seal() { PutWord(bytes + kStart + 8, savedmods::Check(bytes + kStart, bytes[kStart + 7])); }   // after a change to the record
    bool Empty() const {
        for (size_t i = kStart; i < 0x100; ++i)
            if (bytes[i] != 0) return false;
        return true;
    }
};

Mod Made(const std::string& id, const std::string& name, uint8_t level, State state, std::vector<Numbers> numbers = {}) {
    Mod mod;
    mod.id = id;
    mod.name = name;
    mod.version = "1.2.3";
    mod.level = level;
    mod.state = state;
    mod.numbers = std::move(numbers);
    return mod;
}

Entry Needed(const std::string& id, const std::string& name) {
    Entry entry;
    entry.id = Hash(id);
    entry.level = kNeedsMod;
    entry.needed = true;
    entry.name = name;
    return entry;
}

bool NoType(uint32_t, uint32_t) { return false; }

void WrittenAndRead() {
    Rides none;
    none.Need(201);
    const Rides before = none;
    Write(none.bytes, {});
    Check(std::memcmp(none.bytes, before.bytes, 0x100) == 0, "with no mod on the ride record is as it was, byte for byte");
    Record record;
    Check(Read(none.bytes, record) == Found::kNothing, "and reads as no record");

    for (uint8_t level = kNone; level <= kPermanent; ++level) {
        for (const bool needed : {false, true}) {
            Entry entry;
            entry.id = Hash("a-mod");
            entry.level = level;
            entry.needed = needed;
            entry.name = "A mod";   // kept only when the park needs it
            Version("0.1.11", entry.version);
            Rides rides;
            rides.Need(201);
            Write(rides.bytes, {entry});
            Record read;
            const std::string what = "level " + std::to_string(level) + (needed ? ", needed" : "");
            Check(Read(rides.bytes, read) == Found::kRecord && read.mods.size() == 1 && read.left == 0, what + ": written and read back");
            if (read.mods.size() != 1) continue;
            const Entry& back = read.mods[0];
            Check(back.id == entry.id && back.level == level && back.needed == needed && back.name == (needed ? "A mod" : ""), what + ": its id, level, need and name");
            Check(back.version[0] == 0 && back.version[1] == 1 && back.version[2] == 11, what + ": its version");
            Check(RideBit(rides.bytes, 201) && !RideBit(rides.bytes, 202) && rides.bytes[0] == 0, what + ": the ride bits are left alone");
        }
    }

    // The bytes themselves: another reader (or a later version of this one) counts on them.
    Entry entry = Needed("ps1-rides", "Hi");
    Version("0.1.4", entry.version);
    Rides rides;
    Write(rides.bytes, {entry});
    const uint8_t head[8] = {'T', 'P', 'W', 'M', 1, 1, 0, 23};
    const uint8_t body[11] = {2 | 4, 0, 1, 4, 0, 0, 0, 0, 2, 'H', 'i'};
    const uint8_t* at = rides.bytes + 0x20;
    Check(std::memcmp(at, head, 8) == 0 && std::memcmp(at + 12, body, 4) == 0 && std::memcmp(at + 20, body + 8, 3) == 0, "the layout is the one written down in SavedMods.h");
    Check(Hash("") == 0x811c9dc5u && Hash("a") == 0xe40c292cu && Hash("foobar") == 0xbf9cf968u, "the ids' hash is FNV-1a");
    Check(GetWord(at + 16) == Hash("ps1-rides") && at[16] == static_cast<uint8_t>(Hash("ps1-rides")), "the id is its hash, little endian");

    uint8_t version[3];
    Version("2", version);
    Check(version[0] == 2 && version[1] == 0 && version[2] == 0, "a version of one number");
    Version("1.999.x", version);
    Check(version[0] == 1 && version[1] == 255 && version[2] == 0, "a version's number over 255, and one that is none");
}

void TooMany() {
    std::vector<Entry> mods;
    const auto add = [&](const std::string& id, uint8_t level, bool needed) {
        Entry entry;
        entry.id = Hash(id);
        entry.level = level;
        entry.needed = needed;
        if (needed) entry.name = id;
        mods.push_back(entry);
    };
    for (int i = 0; i < 12; ++i) add("none-" + std::to_string(i), kNone, false);
    for (int i = 0; i < 12; ++i) add("values-" + std::to_string(i), kValues, false);
    add("permanent", kPermanent, false);
    add("a-world", kNeedsMod, true);
    Rides rides;
    Write(rides.bytes, mods);
    Record record;
    Check(Read(rides.bytes, record) == Found::kRecord, "more mods than fit: what fits is a record");
    Check(record.mods.size() + record.left == mods.size() && record.left > 0, "and says how many were left out");
    Check(!record.mods.empty() && record.mods[0].needed && record.mods[0].name == "a-world", "a mod the park needs comes first");
    Check(record.mods.size() > 1 && record.mods[1].level == kPermanent, "then a permanent one");
    bool values = true;
    for (int i = 0; i < 12; ++i) values = values && record.mods.size() > size_t(2 + i) && record.mods[2 + i].id == Hash("values-" + std::to_string(i));
    Check(values, "then the values ones, in their order");
    Check(record.mods.back().level == kNone, "and last the ones that change nothing, of which some are left out");

    // The longest: every mod needed, with names longer than the record keeps.
    mods.clear();
    for (int i = 0; i < 300; ++i) mods.push_back(Needed(std::to_string(i), std::string(60, 'x')));
    Rides full;
    Write(full.bytes, mods);
    Record read;
    Check(Read(full.bytes, read) == Found::kRecord && !read.mods.empty() && read.mods[0].name == std::string(kLongestName, 'x'), "a long name is cut");
    Check(read.left == 255, "more than 255 left out says 255");
    bool outside = false;
    for (size_t i = 0; i < kStart; ++i) outside = outside || full.bytes[i] != 0;
    Check(!outside, "nothing is written before the record's place");

    // Exactly full: a record that ends at the last byte of the room.
    mods = {Needed("a", std::string(48, 'a')), Needed("b", std::string(48, 'b')), Needed("c", std::string(48, 'c')), Needed("d", std::string(32, 'd'))};
    Rides brim;
    Write(brim.bytes, mods);
    Check(brim.bytes[kStart + 7] == kRoom && Read(brim.bytes, read) == Found::kRecord && read.mods.size() == 4 && read.left == 0, "a record that fills its room to the last byte");
    Rides one = brim;   // its last mod ends with the room, and it says there is one more after it
    ++one.bytes[kStart + 5];
    one.Seal();
    Record none;
    Check(Read(one.bytes, none) == Found::kDamaged, "a mod after the last byte of the room is not looked for");
    one = brim;
    one.bytes[kStart + kRoom - 32 - 1] = kLongestName;
    one.Seal();
    Check(Read(one.bytes, none) == Found::kDamaged, "nor a name that would end after it");
    Rides used;
    std::memset(used.bytes + kStart, 0xa5, kRoom);
    Write(used.bytes, {Needed("a", "A")});
    bool rest = true;
    for (size_t i = kStart + kHead + kEntry + 1; i < 0x100; ++i) rest = rest && used.bytes[i] == 0;
    Check(rest && Read(used.bytes, read) == Found::kRecord, "what is after the record is zeros, whatever was there");
    mods[3].name += 'd';
    Rides over;
    Write(over.bytes, mods);
    Check(Read(over.bytes, read) == Found::kRecord && read.mods.size() == 3 && read.left == 1, "one byte more, and its last mod is left out");
}

void Damaged() {
    Entry values;
    values.id = Hash("b");
    values.level = kValues;
    Rides good;
    Write(good.bytes, {Needed("a", "Name"), values});
    const size_t length = good.bytes[kStart + 7];
    const auto is = [&](const Rides& rides, Found wanted, const std::string& what) {
        Record record;
        record.left = 77;
        Check(Read(rides.bytes, record) == wanted && record.mods.empty() && record.left == 77, what);
    };
    // Each of these is sealed again, so that the check under test is the one that finds it, not the sum.
    const auto sealed = [&](const std::string& what, auto change, Found wanted = Found::kDamaged) {
        Rides rides = good;
        change(rides.bytes + kStart);
        rides.Seal();
        is(rides, wanted, what);
    };
    Record record;
    Check(Read(good.bytes, record) == Found::kRecord && record.mods.size() == 2, "the undamaged record reads");
    Rides same = good;
    same.Seal();
    Check(std::memcmp(same.bytes, good.bytes, 0x100) == 0, "(sealing it again changes nothing)");

    bool each = true;
    for (size_t i = 0; i < length; ++i)
        for (int bit = 0; bit < 8; ++bit) {
            Rides rides = good;
            rides.bytes[kStart + i] ^= static_cast<uint8_t>(1 << bit);
            Record read;
            const Found found = Read(rides.bytes, read);
            each = each && found != Found::kRecord && found != Found::kNothing && read.mods.empty();
        }
    Check(each, "a record with any one bit changed is not taken");
    bool cut = true;
    for (size_t kept = 1; kept < length; ++kept) {
        if (good.bytes[kStart + kept] == 0) continue;   // what is cut off is zeros already up to the next byte that is not
        Rides rides = good;
        std::memset(rides.bytes + kStart + kept, 0, kRoom - kept);
        Record read;
        cut = cut && Read(rides.bytes, read) == Found::kDamaged && read.mods.empty();
    }
    Check(cut, "a record cut off anywhere is not taken");

    sealed("a length shorter than its mods", [&](uint8_t* r) { r[7] = static_cast<uint8_t>(length - 1); });
    sealed("a length longer than its mods", [&](uint8_t* r) { r[7] = static_cast<uint8_t>(length + 1); });
    for (const int wrong : {0, 11, 225, 255}) {
        Rides rides = good;
        rides.bytes[kStart + 7] = static_cast<uint8_t>(wrong);
        is(rides, Found::kDamaged, "a length of " + std::to_string(wrong));
    }
    sealed("more mods than it has", [](uint8_t* r) { r[5] = 3; });
    sealed("fewer mods than it has", [](uint8_t* r) { r[5] = 1; });
    sealed("no mods", [](uint8_t* r) { r[5] = 0; r[7] = kHead; });
    sealed("a flag this version does not know", [](uint8_t* r) { r[kHead] |= 8; });
    sealed("a name longer than the record", [](uint8_t* r) { r[kHead + 8] = 40; });
    sealed("a name longer than any is", [](uint8_t* r) { r[kHead + 8] = 200; });
    sealed("a name one longer than any is, with all its characters", [](uint8_t* r) {
        std::memset(r + kHead + kEntry, 'x', kLongestName + 1);
        r[kHead + 8] = kLongestName + 1;
        r[5] = 1;
        r[7] = kHead + kEntry + kLongestName + 1;
    });
    sealed("a name with a character that cannot be shown", [](uint8_t* r) { r[kHead + 9] = 7; });
    sealed("a name with a byte that is no ASCII", [](uint8_t* r) { r[kHead + 9] = 0xe9; });
    sealed("a name of a mod the park does not need", [](uint8_t* r) { r[kHead] &= 3; });
    sealed("a needed mod without a name", [](uint8_t* r) { r[kHead + kEntry + 4] |= 4; });
    sealed("the same mod twice", [](uint8_t* r) { std::memcpy(r + kHead + kEntry + 4 + 4, r + kHead + 4, 4); });
    sealed("a format number of 0", [](uint8_t* r) { r[4] = 0; });
    sealed("a later version's record", [](uint8_t* r) { r[4] = 2; }, Found::kNewer);
    Rides later;
    std::memset(later.bytes + kStart, 0xa5, kRoom);
    std::memcpy(later.bytes + kStart, kMagic, 4);
    later.bytes[kStart + 4] = 9;
    is(later, Found::kNewer, "a later version's record laid out in another way");
    Rides other;
    std::memset(other.bytes + kStart, 0xff, kRoom);
    is(other, Found::kDamaged, "bytes that are no record at all");

    // Anything at all: never a crash, and what is taken can be shown. The same numbers each run.
    uint32_t seed = 1;
    const auto draw = [&] { return static_cast<uint8_t>((seed = seed * 1664525u + 1013904223u) >> 24); };
    bool sane = true;
    int taken = 0;
    for (int round = 0; round < 200000; ++round) {
        Rides rides = good;
        const int changes = 1 + draw() % 6;
        for (int i = 0; i < changes; ++i) rides.bytes[kStart + (round % 2 != 0 ? kHead + draw() % (length - kHead) : draw() % kRoom)] = draw();
        if (rides.bytes[kStart + 7] <= kRoom) rides.Seal();
        Record read;
        if (Read(rides.bytes, read) != Found::kRecord) continue;
        ++taken;
        for (const Entry& mod : read.mods) {
            sane = sane && mod.level <= kPermanent && mod.needed == !mod.name.empty() && mod.name.size() <= kLongestName;
            for (char c : mod.name) sane = sane && c >= 0x20 && c <= 0x7e;
        }
    }
    Check(sane && taken > 0, "200,000 records changed at random: none is taken that could not be shown");
}

void WhatAParkNeeds() {
    std::vector<Mod> mods = {Made("plain", "Plain", kNone, State::kOn),
                             Made("prices", "Prices", kValues, State::kOn),
                             Made("rides", "Rides", kNeedsMod, State::kOn, {{false, 201, 208}, {true, 1130, 1130}}),
                             Made("worlds", "Worlds", kNeedsMod, State::kOn, {{true, 5000, 7999}}),
                             Made("crowds", "Crowds", kValues, State::kOn, {{false, 209, 209}}),
                             Made("old", "Old", kPermanent, State::kOn),
                             Made("quiet", "Quiet", kNeedsMod, State::kOn),
                             Made("off", "Off", kNeedsMod, State::kOff, {{false, 210, 210}})};
    const auto needs = [&](const std::vector<Entry>& entries, const std::string& id) {
        for (const Entry& entry : entries)
            if (entry.id == Hash(id)) return entry.needed;
        return false;
    };
    Rides rides;
    rides.Need(210);
    std::vector<Entry> entries = Entries(mods, rides.bytes, NoType);
    Check(entries.size() == 7, "every mod that is on is in the record, and no other");
    Check(!needs(entries, "rides") && !needs(entries, "worlds"), "a park with none of a mod's things does not need it");
    Check(!needs(entries, "plain") && !needs(entries, "prices") && !needs(entries, "old"), "nor one a mod changed values in, for good or not");
    Check(needs(entries, "quiet"), "a needs-mod mod with no numbers to tell by is needed by every park saved with it on");
    for (const uint32_t number : {201u, 208u}) {
        Rides one;
        one.Need(number);
        Check(needs(Entries(mods, one.bytes, NoType), "rides"), "ride number " + std::to_string(number) + ": the park needs its mod");
    }
    for (const uint32_t number : {200u, 209u}) {
        Rides one;
        one.Need(number);
        Check(!needs(Entries(mods, one.bytes, NoType), "rides"), "ride number " + std::to_string(number) + ": not that mod");
    }
    Rides crowd;
    crowd.Need(209);
    entries = Entries(mods, crowd.bytes, NoType);
    Check(needs(entries, "crowds"), "a values mod whose number is in the park is needed all the same");
    for (const Entry& entry : entries)
        if (entry.id == Hash("crowds")) Check(entry.level == kValues && entry.name == "Crowds", "with its own level, and its name");
    const auto type = [](uint32_t wanted) { return [wanted](uint32_t first, uint32_t last) { return wanted >= first && wanted <= last; }; };
    const Rides bare;
    Check(needs(Entries(mods, bare.bytes, type(5010)), "worlds") && !needs(Entries(mods, bare.bytes, type(5010)), "rides"), "a ride type: the park needs the mod that has it");
    Check(needs(Entries(mods, bare.bytes, type(1130)), "rides"), "a type of a mod that has numbers too");
    mods[3].inPark = [] { return true; };
    Check(needs(Entries(mods, bare.bytes, NoType), "worlds"), "a world of a mod's own: the mod says so itself");
    Check(Entries({}, rides.bytes, NoType).empty(), "no mods, no entries");

    // Opened again, with the mods as they are then.
    Record record;
    record.mods = {Needed("rides", "Rides"), Needed("gone", "Gone for good"), Needed("worlds", "Worlds"), Needed("quiet", "Quiet")};
    for (const auto& [id, level] : {std::pair<const char*, uint8_t>{"prices", kValues}, {"old", kPermanent}, {"plain", kNone}, {"unknown", kValues}}) {
        Entry entry;
        entry.id = Hash(id);
        entry.level = level;
        record.mods.push_back(entry);
    }
    Check(NotOn(record, mods).size() == 1, "with them on only the mod this game does not have is missing");
    for (Mod& mod : mods) mod.state = State::kOff;
    mods[3].state = State::kNoFiles;
    const std::vector<Missing> missing = NotOn(record, mods);
    Check(missing.size() == 4 && missing[0].id == "rides" && missing[0].name == "Rides" && missing[0].state == State::kOff, "a mod that is off");
    Check(missing.size() == 4 && missing[1].id.empty() && missing[1].name == "Gone for good" && missing[1].state == State::kNotHere, "one this game does not have, by the name in the record");
    Check(missing.size() == 4 && missing[2].id == "worlds" && missing[2].state == State::kNoFiles, "one whose files are not here");
    record.left = 3;
    const std::vector<std::string> lines = Lines(record, mods);
    Check(lines.size() == 4, "the log says which values and permanent mods are off, and that the list was not complete");
    Record values;
    values.mods.assign(record.mods.begin() + 4, record.mods.end());
    Check(NotOn(values, mods).empty(), "a park no mod is needed for misses none, whatever is off");
}

void Refusals() {
    std::vector<Mod> mods = {Made("rides", "Rides", kNeedsMod, State::kOff, {{false, 201, 208}}),
                             Made("worlds", "Worlds", kNeedsMod, State::kOn, {{true, 5000, 7999}}),
                             Made("more", "More", kNeedsMod, State::kNoFiles, {{true, 1130, 1130}})};
    const std::vector<Missing> named = {{"rides", "Rides", State::kOff}};
    Rides rides;
    rides.Need(201);
    rides.Need(202);
    Refused refused = WhatIsMissing(named, mods, rides.bytes, 0);
    Check(refused.mods.size() == 1 && refused.goldRides == 0 && !refused.others, "the record's mod has the missing rides: nothing else");
    refused = WhatIsMissing({}, mods, rides.bytes, 0);
    Check(refused.mods.size() == 1 && refused.mods[0].id == "rides" && refused.mods[0].state == State::kOff, "without a record the rides' numbers say which mod");
    rides.Need(1);
    rides.Need(200);
    refused = WhatIsMissing(named, mods, rides.bytes, 0);
    Check(refused.goldRides == 2 && refused.mods.size() == 1 && !refused.others, "Gold Edition rides are counted");
    rides.Need(230);
    Check(WhatIsMissing(named, mods, rides.bytes, 0).others, "a number no mod has is something else");
    const std::vector<Missing> gone = {{"", "Gone", State::kNotHere}};
    Check(!WhatIsMissing(gone, mods, rides.bytes, 0).others, "unless the record names a mod this game does not have");
    const Rides bare;
    Check(WhatIsMissing({}, mods, bare.bytes, 6750).others, "a type of a mod that is on: turning it on gives nothing");
    refused = WhatIsMissing({}, mods, bare.bytes, 1130);
    Check(refused.mods.size() == 1 && refused.mods[0].state == State::kNoFiles && !refused.others, "a type whose mod has no files yet");
}

void TheOffer() {
    using namespace tpw::launcher;
    const auto round = [](const HeldPark& park) {
        const HeldPark back = ReadHeldPark(HeldParkValue(park));
        return back.mods == park.mods && back.absent == park.absent && back.goldRides == park.goldRides && back.others == park.others;
    };
    HeldPark park;
    Check(HeldParkValue(park).empty() && ReadHeldPark("").Empty(), "no note");
    park.goldRides = 3;
    Check(HeldParkValue(park).empty(), "a park that lacks Gold Edition rides alone is not the offer's");
    park.mods = {"ps1-rides", "tpi-worlds"};
    park.absent = {"Luxury spas", "A, b = c"};
    park.others = true;
    Check(round(park), "a note is read as it was written");
    Check(HeldParkValue(park) == "ps1-rides|tpi-worlds;Luxury spas|A, b = c;3;1", "on one line");
    park.absent = {"a;b|c\nd"};
    Check(ReadHeldPark(HeldParkValue(park)).absent == std::vector<std::string>{"abcd"}, "a name cannot break the line");
    for (const char* odd : {";", ";;;", "|||;|;x;2", "a", "a;b", ";;99999999999999;1;;;", "a|a|a;;;"}) {
        const HeldPark read = ReadHeldPark(odd);
        Check(read.goldRides <= 256 && read.mods.size() <= 1, std::string("a note edited by hand: ") + odd);
    }

    std::map<std::string, HeldMod> states = {{"off", HeldMod::kCanTurnOn}, {"off-too", HeldMod::kCanTurnOn}, {"on", HeldMod::kOn}, {"blocked", HeldMod::kCannotTurnOn}};
    const auto offer = [&](std::vector<std::string> mods, std::vector<std::string> absent = {}, uint32_t gold = 0, bool others = false) {
        HeldPark held;
        held.mods = std::move(mods);
        held.absent = std::move(absent);
        held.goldRides = gold;
        held.others = others;
        return OfferFor(held, [&](const std::string& id) { const auto at = states.find(id); return at == states.end() ? HeldMod::kNotHere : at->second; });
    };
    using Kind = HeldParkOffer::Kind;
    Check(offer({}).kind == Kind::kNothing && offer({"on"}).kind == Kind::kNothing, "nothing to offer with no note, or with its mods on");
    Check(offer({"off"}).kind == Kind::kTurnOn && offer({"off"}).off == std::vector<std::string>{"off"}, "a mod that is off: the offer");
    Check(offer({"off", "on", "off-too"}).kind == Kind::kTurnOn && offer({"off", "on", "off-too"}).off.size() == 2, "of those that are off alone");
    Check(offer({"off"}, {}, 2).kind == Kind::kTurnOn, "Gold Edition rides beside it do not take the offer away");
    Check(offer({"off"}, {"Gone"}).kind == Kind::kTell, "no offer when a mod this copy does not have is needed too");
    Check(offer({"off", "blocked"}).kind == Kind::kTell && offer({"off", "blocked"}).blocked.size() == 1, "nor when one cannot be turned on yet");
    Check(offer({"off"}, {}, 0, true).kind == Kind::kTell, "nor when it needs something no mod has");
    Check(offer({"removed"}).kind == Kind::kTell && offer({"removed"}).absent == std::vector<std::string>{"removed"}, "a mod that was taken out since is one this copy does not have");
    Check(offer({}, {"Gone"}).kind == Kind::kTell, "a mod this copy does not have is told");
}

}  // namespace

int main() {
    WrittenAndRead();
    TooMany();
    Damaged();
    WhatAParkNeeds();
    Refusals();
    TheOffer();
    std::printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
