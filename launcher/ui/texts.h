// texts.h: what the launcher screen says about editions, imports and their results, made from the importer's own
// numbers (assets/importer.h): every count shown comes from an EditionStatus or an ImportReport, never a literal. Pure
// functions, no SDL, so the screenshot test checks them directly.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "importer.h"

namespace tpw::ui {

// What the launcher takes in a drop, in one place: the drop field's heading ("Drop your game discs, ... here") and the
// card shown while a drag is over the window ("Game discs, ...") both say it (DropKinds). A new kind of file the
// importer opens is added here.
inline constexpr const char* kDropKinds = "game discs, images, zips, 7z, rar or folders";
// kDropKinds, with a capital letter when `sentence` (it starts a line).
std::string DropKinds(bool sentence);

inline constexpr const char* kLanguageHeading = "Language";
inline constexpr const char* kUnofficialSuffix = " (Unofficial)";
// The heading over every unofficial translation's offer, whatever its line below says it is (unofficial_language.h).
inline constexpr const char* kUnofficialWarning = "Not an official release";
// An unofficial translation's description (LanguageStatus::description) when neither a known release's hashes nor its
// own letters name its language, until the player names it (the launcher's question, kLanguageAskTitle).
inline constexpr const char* kUnofficialUnknown = "Its language is not known";
inline constexpr const char* kLanguageAskTitle = "Which language is this translation?";
inline constexpr const char* kLanguageAskLine =
    "Its text does not say. The name you choose is kept with it and shown in Settings.";
inline constexpr const char* kLanguageAskChoose = "Choose a language";
inline constexpr const char* kLanguageAskName = "Name it";
inline constexpr const char* kLanguageNameError = "Cannot name the translation: ";
inline constexpr const char* kLanguageSwitchNow = "Switch now";
inline constexpr const char* kLanguageNotNow = "Not now";
// The box about the last park the game did not open for a mod (held_park.h).
inline constexpr const char* kHeldParkOne = "A park needs a mod that is off";
inline constexpr const char* kHeldParkMore = "A park needs mods that are off";
inline constexpr const char* kHeldParkCannot = "A park could not be opened";
inline constexpr const char* kHeldParkKept = "The game did not open it. The park is kept as it was.";
inline constexpr const char* kHeldParkOthers = "It also needs rides this copy of the game does not have.";
inline constexpr const char* kLanguageSwitchError = "Cannot keep the language setting: ";
// Starts the reason a dropped translation was not added (unofficial_language.h); the result screen's headline keys on it.
inline constexpr const char* kLanguagePackRefused = "Language pack refused: ";
// Text for the language unlocked by a drop, by its English name ("You unlocked French! Switch now?"), an unofficial one
// with kUnofficialSuffix. Changes are the kinds of files its inventory lists.
std::string LanguageUnlockedText(const assets::LanguageStatus& language);
std::string LanguageChangesText(const assets::LanguageStatus& language);

// "1,683"
std::string FormatCount(uint64_t n);
// "812 KB", "1.4 GB"
std::string FormatBytes(uint64_t bytes);
// "1 file", "12 files"
std::string Files(uint64_t n);
// The Mods box's locked content line. A content mod unlocks when the player's disc supplies its content: the
// PlayStation rides ("ps1") or the Theme Park Inc worlds ("tpi").
std::string ContentModLockedText(const std::string& content);
// The home's notice, and the Game data box's PlayStation line, while the converted rides are an older converter's
// and the launcher could not convert the remembered disc again (launcher/ps1_refresh.h).
inline constexpr const char* kPs1StaleNotice =
    "Your PlayStation rides were converted by an older version. Drop your PlayStation disc on the launcher again to update them.";
inline constexpr const char* kPs1StaleLine = "Converted by an older version: drag in your PlayStation disc again to update them";
// The same two for the Theme Park Inc worlds (launcher/tpi_refresh.h). The disc or its installed folder both do.
inline constexpr const char* kTpiStaleNotice =
    "Your SimCoaster AKA Theme Park Inc worlds are from an older version. Drop the disc again to update them.";
inline constexpr const char* kTpiStaleLine = "Converted by an older version: drag in your SimCoaster AKA Theme Park Inc disc again to update them";
// The worlds mod's name (tpw-mods tpi-worlds/mod.json "name"), for the Game data box's row, which does not read
// mod.json. The one place the launcher spells it.
inline constexpr const char* kTpiModName = "SimCoaster/TPI - New Worlds, Rides and Sprites";
// The home's stale notice for a content mod's folder ("ps1", "tpi"): kPs1StaleNotice or kTpiStaleNotice.
const char* ContentStaleNotice(const std::string& content);

// The three tiles, in order: the US game, the European game, the Gold rides. A tile's settings keys and saves are its
// game's; the edition it shows is its Mac one or its Windows one (SlotStatus).
inline constexpr assets::Edition kEditions[3] = {assets::kEditionUs, assets::kEditionEur, assets::kEditionGold};
int EditionIndex(assets::Edition edition);   // the tile: 0 (us, us-pc), 1 (eur, eur-pc), 2 (gold)
// The Windows edition that shares tile `slot` with its Mac one (us-pc for 0, eur-pc for 1); gold for 2.
assets::Edition WindowsEdition(int slot);
// The index of an edition in ImportReport::status: us 0, eur 1, gold 2, us-pc 4, eur-pc 5.
int StatusIndex(assets::Edition edition);
// What tile `slot` shows, from all six statuses (StatusIndex order): its Mac edition when that is ready, else its
// Windows edition when that is, else the one with more files confirmed (the Mac one when even).
const assets::EditionStatus& SlotStatus(const assets::EditionStatus all[6], int slot);

const char* EditionTitle(assets::Edition edition);   // "US edition", "European edition", "Gold bonus rides"
const char* EditionGame(assets::Edition edition);    // "Sim Theme Park, Mac CD", "Theme Park World, Windows disc", ...
// The disc a missing file of `edition` comes from: SourceDiscName, but a Windows edition names its own disc ("the US
// Windows CD").
const char* DiscName(assets::Edition edition, assets::DiscSource source);

// The discs an edition still needs, from its missing counts: "the European PC CD and the US Mac CD". Empty when none.
std::string DiscsNeeded(const assets::EditionStatus& status);
// "12 files still missing: they are on the US Mac CD", "130 files still missing: 83 on the European PC CD and 47 on
// the US Mac CD". Empty when nothing required is missing.
std::string MissingText(const assets::EditionStatus& status);
// What a game from the Windows discs alone does not have: "The Mac CD's 17 bonus rides, sideshows and features were
// never on the PC (the Gold CD has them)". The count comes from the manifest. Empty for a Mac edition.
std::string WindowsEditionNote(assets::Edition edition);

struct TileText {
    std::string state;   // ReadyLabel, "715 of 791 needed files", "Locked"
    std::string detail;  // "1,683 files confirmed", "Drag in the US Mac CD to unlock", ...
};
// How far an edition that is not ready yet is, "772 of 773 needed files": the files Play waits for only, not the optional
// ones (a pressing's own copies of those are "of a different version") or the films, which Play does without. Short, so
// that it fits a tile of the smallest window; a longer line adds "confirmed".
std::string NeededCount(const assets::EditionStatus& status);
// The same as a share of 1, for the badge's ring: 1 when the edition is ready.
float NeededShare(const assets::EditionStatus& status);
TileText DescribeTile(const assets::EditionStatus& status);
// GREEN every file in place (edited settings the game reads included), ORANGE ready with a gap that does not block
// Play (an intro film, a repaired settings file), RED a file the game needs is missing.
enum class CardState { Green, Orange, Red };
CardState EditionCardState(const assets::EditionStatus& status);
// A ready edition's state (the maintainer, 2026-11-19): "Ready to play (all needed files matched)" when green; orange, "Ready
// to play (files repaired, minimal effect)" when its only gaps are repaired settings files, else "Ready to play (files
// missing, minimal effect)". `inLine`: with a small r, in a line ("US edition: ready to play (all needed files matched)").
std::string ReadyLabel(const assets::EditionStatus& status, bool inLine = false);
// A ready edition's gaps and kept edits, for its tile: "; 1 intro film missing, skipped; your edited settings kept".
std::string GapsText(const assets::EditionStatus& status);
// The last words of every result and of a tile with a gap.
extern const char* const kDropMore;
// Tile `slot` (all six statuses, StatusIndex order): DescribeTile of what it shows, but a tile with nothing yet names
// both its discs ("Drag in the US Mac CD or the US Windows CD to unlock").
TileText DescribeSlot(const assets::EditionStatus all[6], int slot);

// The films (data/Movies/*.tgq) of a drop with other content. Every Windows CD, US or European, of every pressing, has
// the same films, so one of another content is a damaged copy of the disc, never another pressing: the result names
// it and says a good copy of either Windows CD fills it. The two checks below do not count these.
std::vector<std::string> DamagedFilms(const assets::ImportReport& report);

// A drop that holds a translation (unofficial_language.h): one taken (ImportReport::translations) or one refused (an
// error with kLanguagePackRefused; an English disc whose fonts differ can be refused too). Without LooksLikeDisc it is a
// translation pack alone, which gets no disc headline.
bool HoldsTranslation(const assets::ImportReport& report);
// A drop with as many game files as half the US Windows CD's: a disc or an installed game, not a translation pack
// (whose few files of the game are the ones it left untranslated).
bool LooksLikeDisc(const assets::ImportReport& report);
// A European folder that a drop left partial, with files of another content where the manifest expects its own: the
// older pressing of the PC CD. The drop confirmed more European files than US Windows ones (`before`: the six
// statuses from before it), and it is neither a translated disc nor a translation pack alone. Reported as "Older
// pressing, <n> of <needed> needed files confirmed" with the Status counts of the edition the European tile shows
// (SlotStatus). Not the US Windows CD's first release (LooksLikeFirstRelease), which leaves the European folders partial too.
bool LooksLikeOlderPressing(const assets::ImportReport& report, const assets::EditionStatus before[6]);
// The US Windows CD's first release (1.0, ImportReport::firstRelease): the US Windows folder is left partial, with
// files of another version, and the drop confirmed more of its files than of the European Windows folder's.
bool LooksLikeFirstRelease(const assets::ImportReport& report, const assets::EditionStatus before[6]);
// A disc from before 2.0 (the US 1.0 and 1.1 discs, the older European ones: Update20Report::older, or the first
// release), or the update dropped after it, that left its Windows edition partial: that edition's index in the six
// statuses, else -1. The game is played from the 2.0 files: without EA's 2.0 update the result asks for it by name; with
// it, it says what is still missing.
int OlderThan20Edition(const assets::ImportReport& report, const assets::EditionStatus before[6]);
// EA's 2.0 update dropped without the game: no disc came with it and no edition is ready. This is the decision
// point for the update alone; other fixes and updates dropped alone are not its business.
bool LooksLikeUpdateAlone(const assets::ImportReport& report);

struct ResultText {
    std::string headline;
    std::vector<std::string> lines;
    bool good = false;   // a check mark rather than a warning sign
};
// `before` holds the six statuses (StatusIndex order) from before the drop; the report's own are after it.
ResultText DescribeResult(const assets::ImportReport& report, const assets::EditionStatus before[6]);

// One row of the checking log, or false for events that only move the counter (Scanning, Hashing).
struct LogRow {
    std::string path;
    std::string status;
    enum Tone { Good, Same, Odd, Bad } tone = Good;
};
bool DescribeProgress(const assets::ImportProgress& progress, LogRow& row);

// A folder's file:// URL, for SDL_OpenURL (the About box's Show logs): "/Users/a b/x" becomes "file:///Users/a%20b/x".
// Bytes other than letters, digits, '/' and "-._~" are percent-encoded, so a space or a non-ASCII name survives.
// Windows paths (windows true): '\' becomes '/', the drive's colon stays and a third slash leads ("C:\Users\a b" becomes
// "file:///C:/Users/a%20b"), "\\server\share" becomes "file://server/share", and non-ASCII bytes are left as they are:
// SDL hands ShellExecuteW the URL as UTF-16, and Windows may read a percent-encoded byte in the ANSI code page.
std::string FileUrl(const std::string& path, bool windows);
// The host's: Windows paths on Windows, Unix paths elsewhere.
std::string FileUrl(const std::string& path);

}  // namespace tpw::ui
