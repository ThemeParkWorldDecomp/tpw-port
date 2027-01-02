// texts.cpp: the launcher screen's wording (texts.h).
#include "texts.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "update20.h"

namespace tpw::ui {

std::string LanguageUnlockedText(const assets::LanguageStatus& language) {
    std::string name = language.name.compare(0, 11, "Unofficial-") == 0 ? language.name.substr(11) : language.name;
    static const std::pair<const char*, const char*> kEnglish[] = {
        {"American", "American English"},
        {"TraditionalChinese", "Traditional Chinese"},
        {"SimplifiedChinese", "Simplified Chinese"},
    };
    for (const auto& english : kEnglish)
        if (name == english.first) name = english.second;
    return "You unlocked " + name + (language.unofficial ? kUnofficialSuffix : "") + "! Switch now?";
}

std::string LanguageChangesText(const assets::LanguageStatus& language) {
    // "text, fonts, speech" as the pack's inventory lists them, said "text, fonts and speech"
    std::string changes = language.changes.empty() ? std::string("text and fonts") : language.changes;
    const size_t last = changes.rfind(", ");
    if (last != std::string::npos) changes.replace(last, 2, " and ");
    return "This pack changes " + changes + ". Your game files are unchanged. Switching back in Settings is one click.";
}

using assets::EditionStatus;
using assets::ImportProgress;
using assets::ImportReport;

std::string ContentModLockedText(const std::string& content) {
    if (content == "tpi") return "Drop your SimCoaster AKA Theme Park Inc disc or its folder on the launcher to unlock.";
    if (content == "ps2") return "Drop your own PlayStation 2 disc on the launcher to unlock.";
    return "Drop your own " + std::string(content == "ps1" ? "PlayStation disc" : "disc") +
           " on the launcher to unlock.";
}

const char* ContentStaleNotice(const std::string& content) { return content == "tpi" ? kTpiStaleNotice : kPs1StaleNotice; }

std::string FileUrl(const std::string& path, bool windows) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string url = "file://";
    size_t start = 0;
    if (windows) {
        const auto slash = [](char c) { return c == '\\' || c == '/'; };
        const bool drive = path.size() >= 2 && path[1] == ':' &&
                           ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'));
        if (drive) {
            url += '/';
            url += path.substr(0, 2);
            start = 2;
        } else if (path.size() >= 2 && slash(path[0]) && slash(path[1])) {
            start = 2;   // a UNC path: the server is the URL's host
        }
    }
    for (size_t i = start; i < path.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(path[i]);
        if (windows && c == '\\') c = '/';
        const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' ||
                           c == '-' || c == '.' || c == '_' || c == '~' || (windows && c >= 0x80);
        if (plain) {
            url += static_cast<char>(c);
        } else {
            url += '%';
            url += kHex[c >> 4];
            url += kHex[c & 15];
        }
    }
    return url;
}

std::string FileUrl(const std::string& path) {
#ifdef _WIN32
    return FileUrl(path, true);
#else
    return FileUrl(path, false);
#endif
}

std::string DropKinds(bool sentence) {
    std::string kinds = kDropKinds;
    if (sentence && !kinds.empty() && kinds[0] >= 'a' && kinds[0] <= 'z')
        kinds[0] = static_cast<char>(kinds[0] - 'a' + 'A');
    return kinds;
}

std::string FormatCount(uint64_t n) {
    std::string digits = std::to_string(n), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

std::string FormatBytes(uint64_t bytes) {
    static const char* const units[] = {"bytes", "KB", "MB", "GB", "TB"};
    if (bytes < 1024) return FormatCount(bytes) + (bytes == 1 ? " byte" : " bytes");
    double v = static_cast<double>(bytes);
    int unit = 0;
    while (v >= 1024 && unit < 4) {
        v /= 1024;
        ++unit;
    }
    char buf[32];
    std::snprintf(buf, sizeof buf, v < 10 ? "%.1f %s" : "%.0f %s", v, units[unit]);
    return buf;
}

std::string Files(uint64_t n) {
    return FormatCount(n) + (n == 1 ? " file" : " files");
}

int EditionIndex(assets::Edition edition) {
    switch (edition) {
        case assets::kEditionUs:
        case assets::kEditionUsPc: return 0;
        case assets::kEditionEur:
        case assets::kEditionEurPc: return 1;
        case assets::kEditionGold: return 2;
        case assets::kEditionLanguages: break;
    }
    return 0;
}

assets::Edition WindowsEdition(int slot) {
    return slot == 0 ? assets::kEditionUsPc : slot == 1 ? assets::kEditionEurPc : assets::kEditionGold;
}

int StatusIndex(assets::Edition edition) {
    switch (edition) {
        case assets::kEditionUs: return 0;
        case assets::kEditionEur: return 1;
        case assets::kEditionGold: return 2;
        case assets::kEditionLanguages: return 3;
        case assets::kEditionUsPc: return 4;
        case assets::kEditionEurPc: return 5;
    }
    return 0;
}

const EditionStatus& SlotStatus(const EditionStatus all[6], int slot) {
    const EditionStatus& mac = all[StatusIndex(kEditions[slot])];
    if (slot > 1) return mac;
    const EditionStatus& windows = all[StatusIndex(WindowsEdition(slot))];
    if (mac.unlocked) return mac;
    if (windows.unlocked) return windows;
    return windows.filesPresent > mac.filesPresent ? windows : mac;
}

const char* EditionTitle(assets::Edition edition) {
    switch (edition) {
        case assets::kEditionUs:
        case assets::kEditionUsPc: return "US edition";
        case assets::kEditionEur:
        case assets::kEditionEurPc: return "European edition";
        case assets::kEditionGold: return "Gold bonus rides";
        case assets::kEditionLanguages: break;
    }
    return "?";
}

const char* EditionGame(assets::Edition edition) {
    switch (edition) {
        case assets::kEditionUs: return "Sim Theme Park, Mac CD";
        case assets::kEditionEur: return "Theme Park World, PC CD";
        case assets::kEditionGold: return "PC Gold bonus CD";
        case assets::kEditionUsPc: return "Sim Theme Park, Windows disc";
        case assets::kEditionEurPc: return "Theme Park World, Windows disc";
        case assets::kEditionLanguages: break;
    }
    return "?";
}

const char* DiscName(assets::Edition edition, assets::DiscSource source) {
    if (edition == assets::kEditionUsPc && source == assets::kSourcePcCd) return "the US Windows CD";
    return assets::SourceDiscName(source);   // the European Windows editions' disc is the European PC CD
}

namespace {
// The discs in the order the texts name them: an edition's own disc before the one it borrows from.
constexpr assets::DiscSource kSourceOrder[3] = {assets::kSourcePcCd, assets::kSourceMacCd, assets::kSourceGoldCd};

std::string JoinAnd(const std::vector<std::string>& parts) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += i + 1 == parts.size() ? " and " : ", ";
        out += parts[i];
    }
    return out;
}

const char* EditionPhrase(assets::Edition edition) {
    switch (edition) {
        case assets::kEditionUs: return "the US edition";
        case assets::kEditionEur: return "the European edition";
        case assets::kEditionGold: return "the Gold bonus rides";
        case assets::kEditionUsPc: return "the US edition (Windows disc)";
        case assets::kEditionEurPc: return "the European edition (Windows disc)";
        case assets::kEditionLanguages: break;
    }
    return "?";
}

// "US edition", "US edition (Windows disc)": an edition in the result's lines.
std::string EditionLabel(assets::Edition edition) {
    return std::string(EditionTitle(edition)) + (assets::IsWindowsEdition(edition) ? " (Windows disc)" : "");
}

// The editions a result goes through, the Mac ones first.
constexpr assets::Edition kResultEditions[5] = {assets::kEditionUs, assets::kEditionEur, assets::kEditionGold,
                                                assets::kEditionUsPc, assets::kEditionEurPc};
}  // namespace

std::string DiscsNeeded(const EditionStatus& s) {
    std::vector<std::string> discs;
    for (assets::DiscSource source : kSourceOrder)
        if (s.missing[source]) discs.push_back(DiscName(s.edition, source));
    return JoinAnd(discs);
}

namespace {
// MissingText with each disc's name after `copy` ("an untranslated copy of the US Windows CD").
std::string MissingFrom(const EditionStatus& s, const std::string& copy) {
    uint64_t total = 0;
    std::vector<assets::DiscSource> from;
    for (assets::DiscSource source : kSourceOrder) {
        if (!s.missingFiles[source]) continue;
        total += s.missingFiles[source];
        from.push_back(source);
    }
    if (total == 0) return {};
    std::string head = Files(total) + " still missing: ";
    if (from.size() == 1) return head + (total == 1 ? "it is on " : "they are on ") + copy + DiscName(s.edition, from[0]);
    std::vector<std::string> parts;
    for (assets::DiscSource source : from)
        parts.push_back(FormatCount(s.missingFiles[source]) + " on " + copy + DiscName(s.edition, source));
    return head + JoinAnd(parts);
}
}  // namespace

std::string MissingText(const EditionStatus& s) { return MissingFrom(s, ""); }

std::string WindowsEditionNote(assets::Edition edition) {
    if (!assets::IsWindowsEdition(edition)) return {};
    // The Mac CD's bonus rides, sideshows and features: its "_" wads under data/levels, which the Windows disc lacks.
    const assets::Edition mac = edition == assets::kEditionUsPc ? assets::kEditionUs : assets::kEditionEur;
    size_t bonus = 0;
    const assets::ManifestRecord* records = assets::ManifestRecords();
    for (size_t i = 0; i < assets::ManifestRecordCount(); ++i) {
        const assets::ManifestRecord& r = records[i];
        if (!(r.editions & mac) || std::strncmp(r.dest, "data/levels/", 12) != 0) continue;
        const char* name = std::strrchr(r.dest, '/') + 1;
        const size_t n = std::strlen(name);
        if (name[0] != '_' || n < 4 || std::strcmp(name + n - 4, ".wad") != 0) continue;
        bonus += assets::FindByDest(edition, r.dest) == nullptr;
    }
    if (!bonus) return {};
    return "The Mac CD's " + FormatCount(bonus) +
           " bonus rides, sideshows and features were never on the PC (the Gold CD has them)";
}

CardState EditionCardState(const EditionStatus& s) {
    if (!s.unlocked) return CardState::Red;
    // an edited .sam the game reads is the player's choice, not a gap (the maintainer, 2026-11-16): green; a repaired one is a gap
    return s.gaps.empty() ? CardState::Green : CardState::Orange;
}

namespace {
// How ready a ready edition is: 0 every file matched, 1 its only gaps are repaired settings files, 2 a file is missing.
int ReadyRank(const EditionStatus& s) {
    return s.gaps.empty() ? 0 : s.gaps.size() == s.repaired ? 1 : 2;
}

const char* const kReadyWords[3] = {"Ready to play (all needed files matched)",
                                    "Ready to play (files repaired, minimal effect)",
                                    "Ready to play (files missing, minimal effect)"};

// "ready to play (...)", inside a line
std::string Lowered(const char* words) {
    std::string out = words;
    out[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[0])));
    return out;
}
}  // namespace

std::string ReadyLabel(const EditionStatus& s, bool inLine) {
    const char* words = kReadyWords[ReadyRank(s)];
    return inLine ? Lowered(words) : std::string(words);
}

const char* const kDropMore = "Drop more discs any time.";

std::string GapsText(const EditionStatus& s) {
    std::string out;
    const size_t films = s.introFilms - s.introFilmsPresent;
    if (films && films == s.introFilms) out += "; no intro films, Skip the intro films is on";
    else if (films) out += "; " + FormatCount(films) + (films == 1 ? " intro film" : " intro films") + " missing, skipped";
    if (s.repaired)
        out += "; " + FormatCount(s.repaired) + " settings " + (s.repaired == 1 ? "file" : "files") + " repaired from the original";
    if (s.edited > s.repaired) out += "; your edited settings kept";   // a repaired file is kept as an edit too
    return out;
}

std::string NeededCount(const EditionStatus& s) {
    return FormatCount(s.neededPresent) + " of " + FormatCount(s.needed) + " needed files";
}

float NeededShare(const EditionStatus& s) {
    return s.needed ? static_cast<float>(s.neededPresent) / static_cast<float>(s.needed) : 0.0f;
}

TileText DescribeTile(const EditionStatus& s) {
    TileText t;
    if (s.required == 0) {
        t.state = "Not available";
        t.detail = "This build has no files listed for it";
    } else if (s.unlocked) {
        t.state = ReadyLabel(s);
        t.detail = Files(s.filesPresent) + " confirmed" + GapsText(s);
        // The tile is small: WindowsEditionNote is on the Play screen and the all-confirmed home.
        if (assets::IsWindowsEdition(s.edition) && !WindowsEditionNote(s.edition).empty())
            t.detail += "; no Mac bonus rides";
        // a gap is filled by the next drop; "Drag in" says it on a card that is not ready yet
        if (!s.gaps.empty()) t.detail += std::string(". ") + kDropMore;
    } else if (s.present == 0) {
        t.state = FormatCount(s.needed) + (s.needed == 1 ? " needed file" : " needed files") + " to find";
        t.detail = "Drag in " + DiscsNeeded(s) + " to unlock";
    } else {
        t.state = NeededCount(s);
        t.detail = "Drag in " + DiscsNeeded(s) + " to unlock";
    }
    return t;
}

TileText DescribeSlot(const EditionStatus all[6], int slot) {
    const EditionStatus& shown = SlotStatus(all, slot);
    TileText t = DescribeTile(shown);
    if (slot > 1) {
        if (shown.unlocked && !SlotStatus(all, 0).unlocked && !SlotStatus(all, 1).unlocked) {
            t.state = "Gold rides ready";
            t.detail = "They need a base game: drag in a US or European CD";
        }
        return t;
    }
    const EditionStatus& mac = all[StatusIndex(kEditions[slot])];
    const EditionStatus& windows = all[StatusIndex(WindowsEdition(slot))];
    if (mac.present || windows.present || !mac.required || !windows.required) return t;
    // Nothing yet: either disc unlocks the tile. The European PC CD is the Mac edition's disc too, so it alone is named.
    const std::string macDiscs = DiscsNeeded(mac), windowsDiscs = DiscsNeeded(windows);
    t.detail = "Drag in " +
               (macDiscs.find(windowsDiscs) != std::string::npos ? windowsDiscs : macDiscs + " or " + windowsDiscs) +
               " to unlock";
    return t;
}

std::vector<std::string> DamagedFilms(const ImportReport& report) {
    std::vector<std::string> out;
    for (const std::string& dest : report.differentVersions)
        if (dest.size() > 16 && dest.compare(0, 12, "data/Movies/") == 0 && dest.compare(dest.size() - 4, 4, ".tgq") == 0)
            out.push_back(dest);
    return out;
}

namespace {
// The different versions that another pressing explains: all but the damaged films.
size_t PressingDifferences(const ImportReport& report) {
    size_t count = 0;
    for (const auto& path : report.differentVersions) {
        const std::string extension = path.size() > 4 ? path.substr(path.size() - 4) : std::string();
        if (extension != ".sam" && extension != ".tgq" && extension != ".mov") ++count;
    }
    return count;
}

// The files of an edition the drop confirmed (0 when it confirmed none, or the edition lost files).
size_t Gained(const ImportReport& report, const EditionStatus before[6], assets::Edition edition) {
    const int i = StatusIndex(edition);
    return report.status[i].filesPresent > before[i].filesPresent ? report.status[i].filesPresent - before[i].filesPresent
                                                                    : 0;
}

// An edition's status without the files the drop holds only in a translation's version (ImportReport::translatedOnly):
// they are the translation's, not missing ones. `translated` counts them by the disc they come from (DiscSource).
EditionStatus WithoutTranslated(const EditionStatus& s, const ImportReport& report, size_t translated[3]) {
    EditionStatus out = s;
    for (const assets::FileGap& gap : s.gaps) {
        if (!std::binary_search(report.translatedOnly.begin(), report.translatedOnly.end(), gap.dest)) continue;
        const assets::ManifestRecord* r = assets::FindByDest(s.edition, gap.dest.c_str());
        if (!r || r->source >= 3 || !out.missing[r->source]) continue;
        --out.missing[r->source];
        if (r->flags & (assets::kFlagRsrc | assets::kFlagFinfo)) continue;
        --out.missingFiles[r->source];
        ++translated[r->source];
    }
    return out;
}

// A base game (not the Gold rides alone) is ready to play.
bool AnyBaseReady(const EditionStatus* status) {
    for (assets::Edition e : {assets::kEditionUs, assets::kEditionEur, assets::kEditionUsPc, assets::kEditionEurPc})
        if (status[StatusIndex(e)].unlocked) return true;
    return false;
}

// The first error that refused a translation (unofficial_language.h), or null.
const std::string* RefusedTranslation(const ImportReport& report) {
    for (const std::string& error : report.errors)
        if (error.find(kLanguagePackRefused) != std::string::npos) return &error;
    return nullptr;
}

// What a disc's translated files are, when its translation was taken: not damage and not another pressing.
const char kTranslatedLine[] =
    "The translated files on it are not damage: the translation is added as a language of its own.";

// The problems a result lists one by one; more are counted.
constexpr size_t kShownProblems = 3;
}  // namespace

bool HoldsTranslation(const ImportReport& report) {
    return !report.translations.empty() || RefusedTranslation(report);
}

bool LooksLikeDisc(const ImportReport& report) {
    return report.matched * 2 >= report.status[StatusIndex(assets::kEditionUsPc)].files;
}

bool LooksLikeFirstRelease(const ImportReport& report, const EditionStatus before[6]) {
    const EditionStatus& us = report.status[StatusIndex(assets::kEditionUsPc)];
    return !report.cancelled && !report.aborted && !us.unlocked && report.firstRelease &&
           Gained(report, before, assets::kEditionUsPc) > Gained(report, before, assets::kEditionEurPc) &&
           us.missingFiles[assets::kSourcePcCd] > 0;
}

bool LooksLikeOlderPressing(const ImportReport& report, const EditionStatus before[6]) {
    const EditionStatus& eur = report.status[1];
    const size_t european =
        std::max(Gained(report, before, assets::kEditionEur), Gained(report, before, assets::kEditionEurPc));
    return !report.cancelled && !report.aborted && !eur.unlocked && eur.filesPresent > 0 &&
           PressingDifferences(report) > 0 && eur.missingFiles[assets::kSourcePcCd] > 0 &&
           !report.status[StatusIndex(assets::kEditionEurPc)].unlocked && report.translations.empty() &&
           (LooksLikeDisc(report) || !RefusedTranslation(report)) &&
           european > Gained(report, before, assets::kEditionUsPc) && !LooksLikeFirstRelease(report, before);
}

int OlderThan20Edition(const ImportReport& report, const EditionStatus before[6]) {
    if (report.cancelled || report.aborted) return -1;
    const bool disc = report.update20.older || report.firstRelease;
    if (!disc && (!report.update20.written || AnyBaseReady(report.status))) return -1;
    const int us = StatusIndex(assets::kEditionUsPc), eur = StatusIndex(assets::kEditionEurPc);
    const size_t usGain = Gained(report, before, assets::kEditionUsPc), eurGain = Gained(report, before, assets::kEditionEurPc);
    // The edition the disc is of; a disc dropped again gains nothing, so then the one with more files. The update dropped
    // after its disc gives both editions files, so then the one that needs the fewest more.
    auto needs = [&](int i) { return report.status[i].needed - report.status[i].neededPresent; };
    const bool isUs = !disc              ? needs(us) <= needs(eur)
                      : usGain != eurGain ? usGain > eurGain
                                          : report.status[us].filesPresent >= report.status[eur].filesPresent;
    const EditionStatus& s = report.status[isUs ? us : eur];
    return !s.unlocked && s.filesPresent > 0 && s.missingFiles[assets::kSourcePcCd] > 0 ? (isUs ? us : eur) : -1;
}

bool LooksLikeUpdateAlone(const ImportReport& report) {
    if (report.cancelled || report.aborted || !report.update20.seen || !report.update20.waiting) return false;
    return !LooksLikeDisc(report) && !AnyBaseReady(report.status);
}

ResultText DescribeResult(const ImportReport& report, const EditionStatus before[6]) {
    ResultText r;
    const EditionStatus* after = report.status;
    if (report.aborted) {
        r.headline = "The check stopped before the end";
        if (!report.errors.empty()) r.lines.push_back(report.errors.front());
        r.lines.push_back("Nothing half-written was kept. " + Files(report.written) +
                          " were put in place before it stopped.");
        return r;
    }
    if (report.cancelled) {
        r.headline = "Check cancelled";
        r.lines.push_back(Files(report.written) + " were put in place before you cancelled.");
        return r;
    }

    bool errorShown = false;
    std::vector<std::string> unlockedNow;
    int readyRank = 0;   // the least ready of them, for the headline
    for (assets::Edition e : kResultEditions) {
        const int i = StatusIndex(e);
        // A Windows edition is not named when its tile's Mac edition is ready: the tile shows that one.
        if (assets::IsWindowsEdition(e) && after[StatusIndex(kEditions[EditionIndex(e)])].unlocked) continue;
        if (!before[i].unlocked && after[i].unlocked) {
            unlockedNow.push_back(EditionPhrase(e));
            readyRank = std::max(readyRank, ReadyRank(after[i]));
        }
    }

    // A damaged film: every Windows CD, US or European, of any pressing, has the same one, so a good copy of either
    // fills it (what the tile's "Drag in the US Windows CD" cannot say). An intro film is not needed to play (Play
    // skips a missing one), so the edition can be ready without it; once an edition has all its films, a good copy
    // is in place and the damaged one is only another version.
    const std::vector<std::string> damaged = DamagedFilms(report);
    bool filmNeeded = !damaged.empty();
    for (assets::Edition e : {assets::kEditionUs, assets::kEditionEur, assets::kEditionUsPc, assets::kEditionEurPc}) {
        const EditionStatus& s = after[StatusIndex(e)];
        filmNeeded = filmNeeded && !(s.introFilms && s.introFilmsPresent == s.introFilms);
    }
    std::vector<std::string> damagedNames;
    for (const std::string& dest : damaged) damagedNames.push_back(dest.substr(dest.rfind('/') + 1));
    const std::string damagedLine =
        !filmNeeded ? std::string()
        : damaged.size() == 1
            ? "1 intro film is damaged: " + damagedNames[0] + ". Play skips it. The others still play. To fix it: drop "
              "a good copy of either Windows CD, US or European."
            : FormatCount(damaged.size()) + " intro films are damaged: " + JoinAnd(damagedNames) +
                  ". Play skips them. The others still play. To fix them: drop a good copy of either Windows CD, US or "
                  "European.";
    bool damagedShown = false;
    // A translation pack alone (not a disc that holds one): its own result, never a disc's.
    const bool pack = HoldsTranslation(report) && !LooksLikeDisc(report);
    const std::string* refused = RefusedTranslation(report);
    const int olderEdition = OlderThan20Edition(report, before);
    const bool updateAlone = LooksLikeUpdateAlone(report);
    // Text tables that are no translation (ImportReport::notTranslations), said for a drop that is neither a disc nor a
    // translation's.
    const bool untranslated = !report.notTranslations.empty() && !HoldsTranslation(report) && !LooksLikeDisc(report);
    bool untranslatedShown = false;

    if (updateAlone) {
        bool some = false;   // files of a Windows edition from an earlier drop, whose old files were not kept
        for (assets::Edition e : {assets::kEditionUsPc, assets::kEditionEurPc})
            some = some || after[StatusIndex(e)].filesPresent > 0;
        r.headline = "EA's 2.0 update is kept. It needs the game's disc.";
        r.lines.push_back("This is EA's official 2.0 update, not the game. The launcher reads the new files out of it and "
                          "never runs it.");
        r.lines.push_back(some ? "Now drop your game disc again: the update changes files that were not kept the last time."
                               : "Now drop your game disc. If it is older than version 2.0, the launcher brings it to 2.0.");
    } else if (olderEdition >= 0) {
        const EditionStatus& s = after[olderEdition];
        if (!report.update20.known) {
            r.headline = "Older than version 2.0, " + NeededCount(s) + " confirmed";
            r.lines.push_back("This disc has the game from before version 2.0. " + Files(PressingDifferences(report)) +
                              " on it are an older version (not used).");
            if (!report.translations.empty()) r.lines.push_back(kTranslatedLine);
            r.lines.push_back(std::string("To complete it, also drop EA's free 2.0 update, ") + assets::kUpdate20File +
                              ". The launcher reads it and never runs it.");
        } else {
            r.headline = "Brought to version 2.0, " + NeededCount(s) + " confirmed";
            if (!report.translations.empty()) r.lines.push_back(kTranslatedLine);
            std::vector<std::string> names;
            for (const assets::FileGap& gap : s.gaps)
                if (gap.essential) names.push_back(gap.dest);
            const size_t shown = std::min<size_t>(names.size(), 3);
            if (shown) {
                const std::string rest = names.size() > shown ? " and " + FormatCount(names.size() - shown) + " more" : "";
                names.resize(shown);
                std::string list = names[0];
                for (size_t k = 1; k < shown; ++k) list += (k + 1 == shown && rest.empty() ? " and " : ", ") + names[k];
                r.lines.push_back("Still missing: " + list + rest + ". Neither the disc nor EA's 2.0 update has the version used.");
            }
        }
    } else if (LooksLikeOlderPressing(report, before)) {
        // The counts of the tile's edition (SlotStatus), as the tile shows them.
        const EditionStatus& eur = SlotStatus(after, 1);
        r.headline = "Older pressing, " + NeededCount(eur) + " confirmed";
        r.lines.push_back("This European PC CD is an older pressing. " + Files(PressingDifferences(report)) +
                          " on it are a different version (not used).");
        std::string missing = MissingText(eur);
        if (!missing.empty()) r.lines.push_back(missing + ".");
        r.lines.push_back("A European PC CD from 2000 or later has every file in the version used.");
    } else if (!unlockedNow.empty()) {
        r.headline = std::string(kReadyWords[filmNeeded ? 2 : readyRank]) + ": " + JoinAnd(unlockedNow);
        r.good = true;
        if (filmNeeded) {
            r.lines.push_back(damagedLine);
            damagedShown = true;
        }
        if (!after[StatusIndex(assets::kEditionUs)].unlocked && !after[StatusIndex(assets::kEditionUsPc)].unlocked &&
            !after[StatusIndex(assets::kEditionEur)].unlocked && !after[StatusIndex(assets::kEditionEurPc)].unlocked) {
            r.headline = "Gold rides ready. They need a base game.";
            r.good = false;
        }
        if (!report.translations.empty()) r.lines.push_back(kTranslatedLine);
    } else if (!report.playStation.empty()) {
        r.headline = report.playStationConverted ? "PlayStation rides ready" : "PlayStation disc recognised";
        r.good = report.playStationConverted;
    } else if (!report.themeParkInc.empty()) {
        r.headline = report.themeParkIncConverted ? "SimCoaster AKA Theme Park Inc worlds ready" : "SimCoaster AKA Theme Park Inc disc recognised";
        r.good = report.themeParkIncConverted;
    } else if (!report.themeParkIncAddOn.empty()) {
        r.headline = report.themeParkIncAddOnAdded     ? "SimCoaster Bonus Disk rides added"
                     : report.themeParkIncAddOnAlready ? "Nothing new: the SimCoaster Bonus Disk is already added"
                                                       : "SimCoaster Bonus Disk recognised";
        r.good = report.themeParkIncAddOnAdded || report.themeParkIncAddOnAlready;
    } else if (!report.playStation2.empty()) {
        r.headline = report.playStation2Converted ? "PS2 Guest Models ready" : "PlayStation 2 disc recognised";
        r.good = report.playStation2Converted;
    } else if (pack && !report.translations.empty()) {
        // A translation (unofficial_language.h): its own line says which and what it changes.
        r.headline = report.written ? "Language added" : "Nothing new: this language is already added";
        r.good = true;
    } else if (pack) {
        // A refused translation is said as such, its reason the line below.
        r.headline = "Language not added";
        r.lines.push_back(*refused);
        errorShown = refused == &report.errors.front();
    } else if (untranslated && report.written == 0 && report.alreadyThere == 0) {
        r.headline = "No translation found";
        for (const std::string& note : report.notTranslations) r.lines.push_back(note + ".");
        untranslatedShown = true;
    } else if (!report.programs.empty() && !report.update20.seen && report.written == 0 && report.alreadyThere == 0 && !LooksLikeDisc(report)) {
        // A program (ImportReport::programs), such as a translation's own installer: never run.
        r.headline = "The launcher does not run programs";
        r.lines.push_back(report.programs.front() + " is a program, such as an installer. The launcher never runs one.");
        r.lines.push_back("Unpack it first (7-Zip or The Unarchiver opens most installers, or run it on Windows), then "
                          "drop the files it holds.");
    } else if (!report.installers.empty() && report.written == 0 && report.alreadyThere == 0) {
        // An InstallShield setup of the game (ImportReport::installers): its files are inside the setup's cabinets.
        r.headline = "The game is inside an installer the launcher cannot open";
        r.lines.push_back(report.installers.front() + " is an InstallShield setup of the game (its SETUP.INI or DATA.TAG "
                          "names it, and its data1.cab is InstallShield's). The launcher does not unpack installers.");
        r.lines.push_back("Install it on Windows (or unpack it with an InstallShield unpacker), then drag in the installed "
                          "game folder.");
    } else if (filmNeeded) {
        r.headline = damaged.size() == 1 ? "A damaged intro film on this disc" : FormatCount(damaged.size()) + " damaged intro films on this disc";
        r.lines.push_back(damagedLine);
        damagedShown = true;
    } else if (report.written == 0 && !report.errors.empty()) {
        // A damaged or unreadable drop must not read as "nothing new": name the file and the reason first.
        r.headline = report.errors.size() == 1 ? "A file could not be read" : "Some files could not be read";
        r.lines.push_back(report.errors.front());
        errorShown = true;
    } else if (report.written == 0 && report.alreadyThere > 0) {
        r.headline = "Nothing new: these files were already in place";
        r.good = true;
    } else if (report.written == 0) {
        r.headline = "No game files found";
        r.lines.push_back(report.unknownFiles ? Files(report.unknownFiles) +
                                                    " looked at; none of them belongs to either game."
                                              : "The drop held no files.");
    } else {
        // Progress without an unlock: name what the edition that moved most still needs. A Windows edition beside its
        // ready Mac one is not named (its tile shows the ready one), so a disc's files that only fill it are no gap.
        int best = -1;
        size_t gain = 0;
        for (assets::Edition e : kResultEditions) {
            const int i = StatusIndex(e);
            if (assets::IsWindowsEdition(e) && after[StatusIndex(kEditions[EditionIndex(e)])].unlocked) continue;
            if (after[i].unlocked || after[i].filesPresent < before[i].filesPresent) continue;
            size_t g = after[i].filesPresent - before[i].filesPresent;
            if (best < 0 || g > gain) {
                best = i;
                gain = g;
            }
        }
        // A disc translated in place lacks the game's own versions of its translated files: they are counted as the
        // translation, and only what is really missing is named, on an untranslated copy of the disc just dropped.
        size_t translated[3] = {};
        const EditionStatus net = best >= 0 ? WithoutTranslated(after[best], report, translated) : EditionStatus();
        const bool translatedDisc = !report.translations.empty() && LooksLikeDisc(report);
        std::string missing = best >= 0 ? MissingFrom(net, translatedDisc ? "an untranslated copy of " : "") : std::string();
        if (missing.empty() && !report.translations.empty()) {
            // A translated disc: its translation is the news, playable once a base game is ready.
            r.good = AnyBaseReady(after);
            r.headline = r.good ? "Language added" : "Language added: no edition of the game is ready to play it yet";
        } else {
            r.headline = missing.empty() ? Files(report.written) + " put in place" : missing;
        }
        if (!report.translations.empty()) r.lines.push_back(kTranslatedLine);
        std::vector<std::string> discs;
        size_t translatedFiles = 0;
        for (assets::DiscSource source : kSourceOrder) {
            if (!translated[source]) continue;
            translatedFiles += translated[source];
            discs.push_back(DiscName(net.edition, source));
        }
        if (translatedFiles)
            r.lines.push_back(EditionLabel(net.edition) + ": " + Files(translatedFiles) +
                              (translatedFiles == 1 ? " is" : " are") + " here only in translation. An untranslated copy "
                              "of " + JoinAnd(discs) + " has the game's own.");
    }

    // One line a tile, for the edition it shows (SlotStatus), when either of its editions moved.
    for (int slot = 0; slot < 3; ++slot) {
        const EditionStatus& shown = SlotStatus(after, slot);
        bool changed = false;
        for (assets::Edition e : {kEditions[slot], WindowsEdition(slot)}) {
            const int i = StatusIndex(e);
            changed = changed || after[i].filesPresent != before[i].filesPresent ||
                      after[i].neededPresent != before[i].neededPresent || after[i].unlocked != before[i].unlocked;
        }
        if (!changed && !(report.written == 0 && report.alreadyThere > 0 && shown.filesPresent > 0)) continue;
        if (shown.unlocked)
            r.lines.push_back(EditionLabel(shown.edition) + ": " + ReadyLabel(shown, true));
        else
            r.lines.push_back(EditionLabel(shown.edition) + ": " + NeededCount(shown) + " confirmed");
    }
    for (const std::string& line : report.playStation) r.lines.push_back(line);
    for (const std::string& line : report.themeParkInc) r.lines.push_back(line);
    for (const std::string& line : report.themeParkIncAddOn) r.lines.push_back(line);
    for (const std::string& line : report.playStation2) r.lines.push_back(line);
    for (const std::string& line : report.translations) r.lines.push_back(line);
    if (untranslated && !untranslatedShown)
        for (const std::string& note : report.notTranslations) r.lines.push_back(note + ".");
    if (report.written) r.lines.push_back(Files(report.written) + " put in place");
    if (report.update20.written)
        r.lines.push_back("EA's 2.0 update: " + Files(report.update20.written) + " of these made with it");
    if (report.alreadyThere) r.lines.push_back(Files(report.alreadyThere) + " already in place");
    if (!report.update20.refused.empty()) {
        const size_t shown = std::min<size_t>(report.update20.refused.size(), 3), rest = report.update20.refused.size() - shown;
        std::string list;
        for (size_t k = 0; k < shown; ++k) list += (k ? ", " : "") + report.update20.refused[k];
        r.lines.push_back("EA's 2.0 update did not give the right file for " + list +
                          (rest ? " and " + FormatCount(rest) + " more" : "") + " (not used)");
    }
    if (filmNeeded && !damagedShown) r.lines.push_back(damagedLine);
    const size_t others = report.differentVersions.size() - (filmNeeded ? damaged.size() : 0);
    if (others && !LooksLikeOlderPressing(report, before) && (olderEdition < 0 || report.update20.known))
        r.lines.push_back(Files(others) + " of a different version (not used)");
    if (report.unknownFiles)
        r.lines.push_back(Files(report.unknownFiles) + " not part of either game (not used)");
    // Every problem up to kShownProblems, each a line of its own (the first may be a line above already), and the
    // count of the rest.
    const size_t problems = report.errors.size();
    const size_t shownProblems = std::min(problems, kShownProblems);
    if (problems == 1 && !errorShown) r.lines.push_back("1 problem: " + report.errors.front());
    for (size_t k = errorShown ? 1 : 0; problems > 1 && k < shownProblems; ++k)
        r.lines.push_back("Problem " + FormatCount(k + 1) + " of " + FormatCount(problems) + ": " + report.errors[k]);
    if (problems > shownProblems) {
        const size_t rest = problems - shownProblems;
        r.lines.push_back(FormatCount(rest) + (rest == 1 ? " more problem" : " more problems") + " not shown (" +
                          FormatCount(shownProblems) + " of " + FormatCount(problems) + " shown)");
    }
    r.lines.push_back(kDropMore);   // every result: the next drop fills what is still missing
    return r;
}

bool DescribeProgress(const ImportProgress& p, LogRow& row) {
    switch (p.kind) {
        case ImportProgress::Kind::Written:
            row = {p.path, "confirmed", LogRow::Good};
            return true;
        case ImportProgress::Kind::AlreadyThere:
            row = {p.path, "already in place", LogRow::Same};
            return true;
        case ImportProgress::Kind::DifferentVersion:
            row = {p.path, "different version (not used)", LogRow::Odd};
            return true;
        case ImportProgress::Kind::Error:
            row = {p.message.empty() ? p.path : p.message, "problem", LogRow::Bad};
            return true;
        case ImportProgress::Kind::Content:
            row = {p.message, "", LogRow::Same};
            return true;
        case ImportProgress::Kind::Finished:
            row = {p.message, "done", LogRow::Same};
            return true;
        case ImportProgress::Kind::Scanning:
        case ImportProgress::Kind::Hashing:
            return false;
    }
    return false;
}

}  // namespace tpw::ui
