// content_overlay.cpp: a mod's content rides laid over the game folder (content_overlay.h).
#include "content_overlay.h"
#include "path_text.h"
#ifdef TPW_PORT_FIX
#include "SavedMods.h"
#endif

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace tpw {

static std::string Lower(const std::string& text) {
    std::string lower = text;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower;
}

static std::string Trim(const std::string& text) {
    size_t begin = 0, end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

static bool LessNoCase(const std::string& a, const std::string& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
    });
}

// The entries of `folder` that are folders (`folders`) or files, in name order (ignoring case, then by case), so a scan
// is the same on every system.
static std::vector<fs::path> Children(const fs::path& folder, bool folders) {
    std::vector<fs::path> children;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code kind;
        const std::string name = PathText(it->path().filename());
        if (name.empty() || name[0] == '.') continue;
        if (folders ? it->is_directory(kind) : it->is_regular_file(kind)) children.push_back(it->path());
    }
    std::sort(children.begin(), children.end(),
              [](const fs::path& a, const fs::path& b) {
                  const std::string x = PathText(a.filename()), y = PathText(b.filename());
                  return LessNoCase(x, y) || (!LessNoCase(y, x) && x < y);
              });
    return children;
}

// Every `name` inside `folder`, matched ignoring case (more than one only where the system tells case apart).
static std::vector<fs::path> ChildrenNoCase(const fs::path& folder, const std::string& name, bool isFolder) {
    std::vector<fs::path> found;
    for (const fs::path& child : Children(folder, isFolder))
        if (Lower(PathText(child.filename())) == Lower(name)) found.push_back(child);
    return found;
}

// `name` inside `folder`, matched ignoring case; empty if none.
static fs::path ChildNoCase(const fs::path& folder, const std::string& name, bool isFolder) {
    const std::vector<fs::path> found = ChildrenNoCase(folder, name, isFolder);
    return found.empty() ? fs::path() : found.front();
}

// Whether `folder` has the folders `parts` (from `at`), one inside the next, each matched ignoring case.
static bool HasFoldersNoCase(const fs::path& folder, const std::vector<std::string>& parts, size_t at = 0) {
    if (at == parts.size()) return true;
    for (const fs::path& child : ChildrenNoCase(folder, parts[at], true))
        if (HasFoldersNoCase(child, parts, at + 1)) return true;
    return false;
}

// A .sam's Info.DownloadedRideNumber and Info.Name ("Aztec Bounce", without its quotes).
static void ReadSam(const fs::path& sam, int& number, std::string& title) {
    std::ifstream in(sam, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        line = Trim(line);
        size_t gap = 0;
        while (gap < line.size() && !std::isspace(static_cast<unsigned char>(line[gap]))) ++gap;
        const std::string key = Lower(line.substr(0, gap)), value = Trim(line.substr(gap));
        if (key == "info.downloadedridenumber") number = std::atoi(value.c_str());
        else if (key == "info.name" && value.size() >= 2 && value.front() == '"' && value.back() == '"')
            title = value.substr(1, value.size() - 2);
        else if (key == "info.name") title = value;
    }
}

// The rides of the content folder `root`, after `rides` (another content folder's, whose numbers and folders they
// cannot have again).
static void ScanContent(const fs::path& root, const fs::path& gameDir, std::vector<std::string>* refused,
                        std::vector<ContentRide>& rides) {
    if (root.empty()) return;
    std::vector<fs::path> themes;
    for (const fs::path& data : ChildrenNoCase(root, "data", true))
        for (const fs::path& levels : ChildrenNoCase(data, "levels", true))
            for (const fs::path& theme : Children(levels, true)) themes.push_back(theme);
    for (const fs::path& theme : themes) {
        for (const char* kind : {"rides", "features", "sideshow"}) {
            for (const fs::path& place : ChildrenNoCase(theme, kind, true)) {
                for (const fs::path& host : Children(place, true)) {
                    const std::string name = PathText(host.filename());
                    ContentRide ride;
                    ride.folder = "data/levels/" + Lower(PathText(theme.filename())) + "/" + kind + "/" + Lower(name);
                    ride.host = host;
                    // <name>.sam, or for a folder named as the game's are, "_<stem>_<number>", _<stem>.sam (the game's item
                    // name drops the "_<number>" of a name with two underscores, CTPItemResource::InitItem)
                    fs::path sam = ChildNoCase(host, name + ".sam", false);
                    const size_t last = name.rfind('_');
                    if (sam.empty() && name.size() > 1 && name[0] == '_' && std::count(name.begin(), name.end(), '_') == 2 &&
                        last + 1 < name.size() &&
                        std::all_of(name.begin() + static_cast<std::ptrdiff_t>(last) + 1, name.end(),
                                    [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }))
                        sam = ChildNoCase(host, name.substr(0, last) + ".sam", false);
                    auto refuse = [&](const std::string& why) {
                        if (refused != nullptr) refused->push_back(ride.folder + ": " + why);
                    };
                    if (sam.empty()) {
                        refuse("no " + name + ".sam");
                        continue;
                    }
                    ReadSam(sam, ride.number, ride.title);
                    if (ride.number < kContentFirstNumber || ride.number > kContentLastNumber) {
                        refuse("Info.DownloadedRideNumber " + std::to_string(ride.number) + " is not " +
                               std::to_string(kContentFirstNumber) + " to " + std::to_string(kContentLastNumber));
                        continue;
                    }
                    if (ride.number == kLargeCrowdsParkNumber) {
                        refuse("Info.DownloadedRideNumber " + std::to_string(ride.number) + " is kept for the parks of the Large crowds mod");
                        continue;
                    }
                    const auto same = std::find_if(rides.begin(), rides.end(),
                                                   [&](const ContentRide& r) { return r.number == ride.number; });
                    if (same != rides.end()) {
                        refuse("Info.DownloadedRideNumber " + std::to_string(ride.number) + " is " + same->folder + "'s too");
                        continue;
                    }
                    if (std::any_of(rides.begin(), rides.end(), [&](const ContentRide& r) { return r.folder == ride.folder; })) {
                        refuse("another content folder has it");
                        continue;
                    }
                    // The game folder's own ride of that name stays the game's.
                    if (!gameDir.empty() &&
                        HasFoldersNoCase(gameDir, {"data", "levels", PathText(theme.filename()), std::string(kind), name})) {
                        refuse("the game folder has a folder in its place");
                        continue;
                    }
                    rides.push_back(ride);
                }
            }
        }
    }
}

std::vector<ContentRide> FindContentRides(const fs::path& root, const fs::path& gameDir, std::vector<std::string>* refused) {
    std::vector<ContentRide> rides;
    ScanContent(root, gameDir, refused, rides);
    return rides;
}

static std::vector<ContentRide>& Overlay() {
    static std::vector<ContentRide> rides;
    return rides;
}

const std::vector<ContentRide>& ContentRides() { return Overlay(); }

size_t UseContentRides(const std::vector<fs::path>& roots, const fs::path& gameDir, std::vector<std::string>* refused) {
    Overlay().clear();
    for (const fs::path& root : roots) ScanContent(root, gameDir, refused, Overlay());
    return Overlay().size();
}

fs::path ContentRideFolder(const std::vector<std::string>& parts, std::vector<std::string>& rest) {
    rest.clear();
    if (Overlay().empty() || parts.empty()) return {};
    std::string path;
    for (size_t i = 0; i < parts.size(); ++i) {
        path += (i == 0 ? "" : "/") + Lower(parts[i]);
        for (const ContentRide& ride : Overlay()) {
            if (path != ride.folder) continue;
            rest.assign(parts.begin() + static_cast<std::ptrdiff_t>(i) + 1, parts.end());
            return ride.host;
        }
    }
    return {};
}

std::vector<DirEntry> ContentEntries(const std::string& inside) {
    std::vector<DirEntry> entries;
    if (Overlay().empty()) return entries;
    std::string folder;
    for (char c : Lower(inside)) {
        if (c == '\\' || c == '/' || c == ':') {
            if (!folder.empty() && folder.back() != '/') folder.push_back('/');
        }
        else folder.push_back(c);
    }
    if (!folder.empty() && folder.back() == '/') folder.pop_back();
    const std::string prefix = folder.empty() ? std::string() : folder + "/";
    for (const ContentRide& ride : Overlay()) {
        if (ride.folder.compare(0, prefix.size(), prefix) != 0 || ride.folder.size() == prefix.size()) continue;
        // The ride's own folder, by its name in the content folder, or a folder on the way to it.
        const std::string rest = ride.folder.substr(prefix.size());
        const bool own = rest.find('/') == std::string::npos;
        const std::string child = own ? PathText(ride.host.filename()) : rest.substr(0, rest.find('/'));
        const bool seen = std::any_of(entries.begin(), entries.end(),
                                      [&](const DirEntry& e) { return Lower(e.name) == Lower(child); });
        if (!seen) entries.push_back({child, true, 0, 0});
    }
    std::sort(entries.begin(), entries.end(), [](const DirEntry& a, const DirEntry& b) { return LessNoCase(a.name, b.name); });
    return entries;
}

static std::vector<ContentMod>& KnownMods() {
    static std::vector<ContentMod> mods;
    return mods;
}

void KnowContentMods(const std::vector<ContentMod>& mods) { KnownMods() = mods; }

// "a", "a and b", "a, b and c".
static std::string JoinAnd(const std::vector<std::string>& items) {
    std::string text;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) text += i + 1 == items.size() ? " and " : ", ";
        text += items[i];
    }
    return text;
}

static std::string Count(size_t count, const std::string& one) {
    return std::to_string(count) + " " + one + (count == 1 ? "" : "s");
}

static std::vector<RideNumberOwner>& NumberOwners() {
    static std::vector<RideNumberOwner> owners;
    return owners;
}

void KnowRideNumberOwners(const std::vector<RideNumberOwner>& owners) { NumberOwners() = owners; }

// Who has the ride number (or, with `type`, the ride type) `number`; null when no mod known here has it.
static const RideNumberOwner* NumberOwner(bool type, uint32_t number) {
    for (const RideNumberOwner& owner : NumberOwners())
        if (owner.type == type && number >= owner.first && number <= owner.last) return &owner;
    return nullptr;
}

// The end of a message: what the player can do (`what`, "Turn those rides on in the launcher"), or, when it is empty,
// that the park needs `them` and this game cannot get them.
static std::string MissingRidesEnd(MissingRidesPlace place, const std::string& what, const std::string& them) {
    switch (place) {
    case MissingRidesPlace::kOwnPark:
        return what.empty() ? "It has been kept as it was, and cannot be played without " + them + "."
                            : "It has been kept as it was. " + what + ", then play it again.";
    case MissingRidesPlace::kOnlinePark:
        return what.empty() ? "It cannot be visited without " + them + "." : what + " to visit it.";
    case MissingRidesPlace::kLoadedPark:
        return what.empty() ? "It cannot be loaded without " + them + "." : what + " to load it.";
    }
    return "";
}

// The message for a park whose ride records need ride type `type`.
static std::string MissingRideTypeText(uint32_t type, MissingRidesPlace place) {
    // the Theme Park Inc converter's world blocks (assets/tpi_convert.cpp kWorlds: 5000, 6000 and 7000)
    const bool tpi = type >= 5000 && type < 8000;
    const std::string number = " (ride type " + std::to_string(type) + ")";
    const RideNumberOwner* owner = NumberOwner(true, type);
    std::string text = "This park needs a ";
    std::string what;
    if (tpi) {
        text += (owner != nullptr ? "ride from the mod " + owner->name + " that" : std::string("Theme Park Inc ride")) +
                " this game hasn't got" + number + ", most likely one of the SimCoaster Bonus Disk's: Depth Charge or Wilbur's Wind Rush. ";
        what = owner != nullptr ? "Turn that mod on or add the Bonus Disk in the launcher" : "Add the Bonus Disk in the launcher";
    }
    else if (owner != nullptr && owner->here) {
        text += "ride from the mod " + owner->name + " that this game hasn't got" + number + ". ";
        what = "Turn that mod on in the launcher";
    }
    else if (owner != nullptr) text += "ride from the mod " + owner->name + ", which this game does not have" + number + ". ";
    else if (type < 5000) text += "ride this game hasn't got" + number + ", most likely from a mod this game does not have. ";
    else text += "ride from a mod this game does not have" + number + ". ";
    return text + MissingRidesEnd(place, what, "it");
}

namespace {

// The message for a park that needs no ride this game lacks, only the Large crowds mod (kLargeCrowdsParkNumber).
std::string LargeCrowdsParkText(MissingRidesPlace place) {
    return "This park has more in it than the game can hold without the Large crowds mod. " +
           MissingRidesEnd(place, "Turn Large crowds on in the launcher", "it");
}

}  // namespace

std::string MissingRidesText(const uint8_t* missing, MissingRidesPlace place, uint32_t missingType, bool badThings) {
    if (badThings) {
        std::string text = "This park's file is damaged, or the park has more in it than this game can hold. It has been kept as it was. ";
        if (place == MissingRidesPlace::kLoadedPark) text += "The park you were in was closed without saving it. ";
        return text + "If it was played with the Large crowds mod, turn that on in the launcher, then play it again.";
    }
    if (missingType != 0) return MissingRideTypeText(missingType, place);
    size_t gold = 0, unknown = 0;
    // the rides no content folder here has, by the mod that owns their numbers
    std::vector<std::pair<const RideNumberOwner*, size_t>> owned;
    bool largeCrowds = false;
    // each known mod's titles of the rides the park needs, in the mods' order
    std::vector<std::vector<std::string>> named(KnownMods().size());
    std::vector<std::vector<ContentRide>> scanned(KnownMods().size());
    for (size_t i = 0; i < KnownMods().size(); ++i) scanned[i] = FindContentRides(KnownMods()[i].root);
    for (int number = 1; number <= 256; ++number) {
        if ((missing[(number - 1) >> 3] & (1 << ((number - 1) & 7))) == 0) continue;
        if (number < kContentFirstNumber) {
            ++gold;
            continue;
        }
        if (number == kLargeCrowdsParkNumber) {
            largeCrowds = true;
            continue;
        }
        bool found = false;
        for (size_t i = 0; i < scanned.size() && !found; ++i) {
            for (const ContentRide& ride : scanned[i]) {
                if (ride.number != number) continue;
                named[i].push_back(ride.title.empty() ? "ride " + std::to_string(number) : ride.title);
                found = true;
                break;
            }
        }
        if (found) continue;
        const RideNumberOwner* owner = NumberOwner(false, static_cast<uint32_t>(number));
        const auto known = std::find_if(owned.begin(), owned.end(), [&](const auto& entry) {
            return owner != nullptr && entry.first->name == owner->name;
        });
        if (owner == nullptr) ++unknown;
        else if (known != owned.end()) ++known->second;
        else owned.push_back({owner, 1});
    }
    std::vector<std::string> parts;
    if (gold > 0) parts.push_back(Count(gold, "Gold Edition ride"));
    for (size_t i = 0; i < named.size(); ++i) {
        if (named[i].empty()) continue;
        std::vector<std::string> titles(named[i].begin(), named[i].begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(named[i].size(), 4)));
        if (named[i].size() > 4) titles.push_back(std::to_string(named[i].size() - 4) + " more");
        parts.push_back(JoinAnd(titles) + " (" + KnownMods()[i].name + ")");
    }
    bool canHave = unknown == 0;
    for (const auto& [owner, count] : owned) {
        parts.push_back(Count(count, "ride") + " from the mod " + owner->name + (owner->here ? "" : ", which this game does not have"));
        canHave = canHave && owner->here;
    }
    if (unknown > 0) parts.push_back(Count(unknown, "ride") + " from a mod this game does not have");
    if (largeCrowds && parts.empty()) return LargeCrowdsParkText(place);
    std::string text = "This park needs rides this game hasn't got: " + JoinAnd(parts) + ". ";
    if (largeCrowds) text += "It also needs the Large crowds mod. ";
    text += MissingRidesEnd(place, canHave ? std::string("Turn those rides ") + (largeCrowds ? "and that mod " : "") + "on in the launcher" : "", "them");
    // the error dialog shows 511 characters at most (UIMain_ConvertMulti); titles are a .sam's, so cut a long one short
    if (text.size() > 500) text = text.substr(0, 497) + "...";
    return text;
}

#ifdef TPW_PORT_FIX
std::string MissingModsText(const savedmods::Refused& refused, MissingRidesPlace place) {
    // the mods by what the player can do about each
    std::vector<std::string> off, noFiles, notHere;
    for (const savedmods::Missing& mod : refused.mods)
        (mod.state == savedmods::State::kNotHere ? notHere : mod.state == savedmods::State::kNoFiles ? noFiles : off).push_back(mod.name);
    std::vector<std::string> parts;
    const auto part = [&](std::vector<std::string> names, const std::string& one, const std::string& more) {
        if (names.empty()) return;
        const bool several = names.size() > 1;
        if (names.size() > 4) {
            const size_t rest = names.size() - 4;
            names.resize(4);
            names.push_back(std::to_string(rest) + " more");
        }
        parts.push_back((several ? "the mods " : "the mod ") + JoinAnd(names) + ", " + (several ? more : one));
    };
    part(off, "which is off", "which are off");
    part(noFiles, "whose files have not been added", "whose files have not been added");
    part(notHere, "which this game does not have", "which this game does not have");
    std::string text = "This park needs ";
    for (size_t i = 0; i < parts.size(); ++i) text += (i > 0 ? ", and " : "") + parts[i];
    text += ". ";
    if (refused.goldRides > 0) text += "It also needs " + Count(refused.goldRides, "Gold Edition ride") + " this game hasn't got. ";
    if (refused.others) text += "It also needs rides this game hasn't got. ";
    const bool one = refused.mods.size() == 1 && refused.goldRides == 0 && !refused.others;
    const std::string them = one ? "it" : "them";
    std::string what;
    if (notHere.empty() && !refused.others)
        what = noFiles.empty() ? "Turn " + them + " on in the launcher"
                               : std::string("Add the missing files in the launcher and turn ") + them + " on";
    text += MissingRidesEnd(place, what, them);
    if (text.size() > 500) text = text.substr(0, 497) + "...";   // as above
    return text;
}
#endif

}  // namespace tpw
