// held_park.h: the launcher's note of the last park the game did not open for a mod that is off or not here. The game
// writes it in launcher.ini as it refuses the park (launcher/main.cpp, savedmods::gTellRefused), and the next start of the launcher
// offers to turn the mods on, or says why it cannot (launcher_ui.cpp; on Android android/android_import.cpp). The note goes
// when the player has answered, or when its mods are on. Header only and pure: the window, Android and the tests use it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace tpw::launcher {

inline constexpr const char* kHeldParkKey = "held-park";

struct HeldPark {
    std::vector<std::string> mods;     // the ids of the mods it needs that this copy has
    std::vector<std::string> absent;   // the names of the ones it has not
    uint32_t goldRides = 0;            // Gold Edition rides it needs besides
    bool others = false;               // and something no mod of this copy has
    bool Empty() const { return mods.empty() && absent.empty(); }
};

// launcher.ini's value: "ids;names;gold rides;others", ids and names with "|" between them. Empty for a note of no mod.
inline std::string HeldParkValue(const HeldPark& park) {
    if (park.Empty()) return "";
    const auto list = [](const std::vector<std::string>& items) {
        std::string text;
        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) text += '|';
            for (char c : items[i])
                if (c != ';' && c != '|' && static_cast<unsigned char>(c) >= 0x20) text += c;
        }
        return text;
    };
    return list(park.mods) + ";" + list(park.absent) + ";" + std::to_string(park.goldRides) + ";" + (park.others ? "1" : "0");
}

// What HeldParkValue wrote; anything else (a launcher.ini edited by hand) reads as far as it makes sense.
inline HeldPark ReadHeldPark(const std::string& value) {
    std::vector<std::string> fields(1);
    for (char c : value)
        if (c == ';') fields.emplace_back();
        else fields.back() += c;
    fields.resize(4);
    const auto list = [](const std::string& text) {
        std::vector<std::string> items;
        std::string item;
        for (size_t i = 0; i <= text.size(); ++i) {
            if (i < text.size() && text[i] != '|') {
                item += text[i];
                continue;
            }
            if (!item.empty() && std::find(items.begin(), items.end(), item) == items.end()) items.push_back(item);
            item.clear();
        }
        return items;
    };
    HeldPark park;
    park.mods = list(fields[0]);
    park.absent = list(fields[1]);
    for (char c : fields[2])
        if (c >= '0' && c <= '9') park.goldRides = std::min<uint32_t>(park.goldRides * 10 + static_cast<uint32_t>(c - '0'), 256);
    park.others = fields[3] == "1";
    return park;
}

// What to say about it. A mod of the note as the launcher has it now:
enum class HeldMod : uint8_t { kNotHere, kOn, kCanTurnOn, kCannotTurnOn };
struct HeldParkOffer {
    enum class Kind : uint8_t {
        kNothing,   // no note, or every mod it names is on now: the note goes
        kTurnOn,    // every mod it still needs can be turned on: the offer
        kTell       // turning on what can be would not open it: what stands in the way, and no offer
    };
    Kind kind = Kind::kNothing;
    std::vector<std::string> off;       // ids: here, off, and can be turned on
    std::vector<std::string> blocked;   // ids: here, off, and cannot be turned on yet
    std::vector<std::string> absent;    // names (an id whose mod is gone stands for its name)
};
template <class StateOf>
HeldParkOffer OfferFor(const HeldPark& park, StateOf stateOf) {
    HeldParkOffer offer;
    offer.absent = park.absent;
    for (const std::string& id : park.mods) {
        const HeldMod state = stateOf(id);
        if (state == HeldMod::kNotHere) offer.absent.push_back(id);
        else if (state == HeldMod::kCanTurnOn) offer.off.push_back(id);
        else if (state == HeldMod::kCannotTurnOn) offer.blocked.push_back(id);
    }
    if (offer.off.empty() && offer.blocked.empty() && offer.absent.empty()) return offer;
    offer.kind = offer.blocked.empty() && offer.absent.empty() && !park.others ? HeldParkOffer::Kind::kTurnOn
                                                                               : HeldParkOffer::Kind::kTell;
    return offer;
}

}  // namespace tpw::launcher
