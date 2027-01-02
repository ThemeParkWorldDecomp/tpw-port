// host_ui_screens.cpp: the launcher window's screens, drawn offscreen. SDL's software renderer draws into a plain surface
// (no window, no video subsystem) every screen state, at 1x and 2x, from a scripted import: a fake backend whose
// editions' states are computed from the compiled-in manifest exactly as the importer computes them, with no disc
// anywhere. Each picture is written as a PNG for a look by eye; the test itself checks only that the drawing worked and
// the pictures have the right size, plus the wording functions (texts.h) and a button click.
//
// Usage: tpw_launcher_ui_tests [output folder]   (default: TPW_UI_SCREENS_DIR from the environment, else the build's
// ui-screens/ folder). ctest runs it as "launcher_ui".
#include <SDL3/SDL.h>
#include <archive.h>
#include <lzma.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "backend.h"
#include "game_settings.h"
#include "launcher_ui.h"
#include "manifest.h"
#include "texts.h"
#include "theme.h"
#include "updater.h"
#include "widgets.h"

#ifndef TPW_UI_SCREENS_DEFAULT
#define TPW_UI_SCREENS_DEFAULT "ui-screens"
#endif

using namespace tpw::ui;
namespace launcher = tpw::launcher;
using tpw::assets::Edition;
using tpw::assets::EditionStatus;
using tpw::assets::ImportProgress;
using tpw::assets::ImportReport;
using tpw::assets::ManifestRecord;
namespace assets = tpw::assets;

namespace {

int g_failures = 0;
int g_checks = 0;

void Check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }
}

void CheckEq(const std::string& got, const std::string& want, const std::string& what) {
    Check(got == want, what + ": got \"" + got + "\", want \"" + want + "\"");
}

// ---- PNG, written by hand with zlib (SDL 3.2 has no PNG writer)

void Put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(v >> s));
}

void Chunk(std::vector<uint8_t>& png, const char type[4], const std::vector<uint8_t>& data) {
    Put32(png, static_cast<uint32_t>(data.size()));
    size_t start = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    uLong crc = crc32(0, png.data() + start, static_cast<uInt>(png.size() - start));
    Put32(png, static_cast<uint32_t>(crc));
}

// `rgb`: rows of width * 3 bytes, `pitch` apart.
bool WritePng(const std::string& path, int width, int height, const uint8_t* rgb, int pitch) {
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(height) * (width * 3 + 1));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);   // no filter
        const uint8_t* row = rgb + static_cast<size_t>(y) * pitch;
        raw.insert(raw.end(), row, row + width * 3);
    }
    uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> packed(packedSize);
    if (compress2(packed.data(), &packedSize, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK) return false;
    packed.resize(packedSize);

    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<uint8_t> header;
    Put32(header, static_cast<uint32_t>(width));
    Put32(header, static_cast<uint32_t>(height));
    header.insert(header.end(), {8, 2, 0, 0, 0});   // 8 bits, RGB, deflate, no filter choice, no interlace
    Chunk(png, "IHDR", header);
    Chunk(png, "IDAT", packed);
    Chunk(png, "IEND", {});
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
    return std::fclose(f) == 0 && ok;
}

// The PNG's own header: width and height.
bool PngSize(const std::string& path, int& width, int& height) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t head[24];
    bool ok = std::fread(head, 1, sizeof head, f) == sizeof head;
    std::fclose(f);
    if (!ok || head[0] != 0x89 || head[1] != 'P' || std::string(reinterpret_cast<char*>(head + 12), 4) != "IHDR")
        return false;
    auto get = [&](int at) {
        return static_cast<int>((uint32_t(head[at]) << 24) | (uint32_t(head[at + 1]) << 16) |
                                (uint32_t(head[at + 2]) << 8) | uint32_t(head[at + 3]));
    };
    width = get(16);
    height = get(20);
    return true;
}

// ---- the scripted backend

bool SideFile(const ManifestRecord& r) {
    return (r.flags & (assets::kFlagRsrc | assets::kFlagFinfo)) != 0;
}

class FakeBackend : public ImportBackend {
public:
    // What one Start() does: the events it sends, the counter it leaves, and what it changes when it ends.
    struct Script {
        std::vector<ImportProgress> events;
        ImportProgress latest;
        bool holdOpen = false;   // keeps running until Release()
        std::function<void(FakeBackend&, ImportReport&)> finish;
    };

    FakeBackend() : present_(assets::ManifestRecordCount(), 0) {}

    // Marks the records of `edition` that `pick` chooses as present.
    void Fill(Edition edition, const std::function<bool(size_t, const ManifestRecord&)>& pick) {
        const ManifestRecord* records = assets::ManifestRecords();
        for (size_t i = 0; i < assets::ManifestRecordCount(); ++i)
            if ((records[i].editions & edition) && pick(i, records[i])) present_[i] |= edition;
    }
    void FillAll(Edition edition) {
        Fill(edition, [](size_t, const ManifestRecord&) { return true; });
    }
    // Present records of `edition` that are now marked, counted as files of their own.
    size_t CountFiles(Edition edition) const {
        size_t n = 0;
        const ManifestRecord* records = assets::ManifestRecords();
        for (size_t i = 0; i < assets::ManifestRecordCount(); ++i)
            n += (present_[i] & edition) && !SideFile(records[i]);
        return n;
    }

    void Queue(Script script) { scripts_.push_back(std::move(script)); }
    void Release() { hold_ = false; }
    const std::vector<std::vector<std::string>>& Started() const { return started_; }

    bool Start(const std::vector<std::string>& paths, std::string& err) override {
        if (running_) {
            err = "already running";
            return false;
        }
        started_.push_back(paths);
        current_ = scripts_.empty() ? Script() : std::move(scripts_.front());
        if (!scripts_.empty()) scripts_.pop_front();
        pending_ = current_.events;
        latest_ = current_.latest;
        hold_ = current_.holdOpen;
        running_ = true;
        drained_ = false;
        return true;
    }
    bool Running() const override { return running_ && (hold_ || !drained_); }
    void Cancel() override { cancelled_ = true; hold_ = false; }
    std::vector<ImportProgress> Drain() override {
        std::vector<ImportProgress> out;
        out.swap(pending_);
        drained_ = true;
        return out;
    }
    ImportProgress Latest() const override { return latest_; }
    ImportReport Wait() override {
        ImportReport report;
        report.cancelled = cancelled_;
        if (current_.finish && !cancelled_) current_.finish(*this, report);
        AllStatuses(report.status);
        ImportProgress done;
        done.kind = ImportProgress::Kind::Finished;
        done.message = report.Summary();
        pending_.push_back(done);
        running_ = false;
        cancelled_ = false;
        current_ = Script();
        return report;
    }
    // The six editions' (StatusIndex order), as ImportReport::status holds them.
    void AllStatuses(EditionStatus out[6]) const {
        for (Edition e : kAllEditions) out[StatusIndex(e)] = Status(e);
    }
    static constexpr Edition kAllEditions[6] = {assets::kEditionUs,         assets::kEditionEur,
                                                assets::kEditionGold,       assets::kEditionLanguages,
                                                assets::kEditionUsPc,       assets::kEditionEurPc};
    // As Importer::StatusLocked (assets/importer.cpp).
    EditionStatus Status(Edition edition) const override {
        EditionStatus s = assets::DescribeEdition(edition, present_);
        auto it = edited.find(edition);
        s.edited = it == edited.end() ? 0 : it->second.size();
        return s;
    }
    std::string DataFolder() const override { return "/home/player/.local/share/" + std::string(kDataFolderName); }
    bool ChangeDataFolder(const std::string&, std::string& err) override {
        err = "not in the test";
        return false;
    }
    long VerifyEdition(Edition, std::string&) override {   // on a thread of its own
        while (holdVerify) SDL_Delay(2);
        return 0;
    }
    std::atomic<bool> holdVerify{false};
    bool RemoveEdition(Edition edition, std::string&) override {
        for (uint8_t& p : present_) p &= static_cast<uint8_t>(~edition);
        return true;
    }
    std::string LastChoice() const override { return lastChoice_; }
    bool SetLastChoice(const std::string& choice, std::string&) override {
        lastChoice_ = choice;
        return true;
    }
    std::string StartupNotice() const override { return startupNotice; }
    std::string startupNotice;   // what the startup check "removed"
    std::string Setting(const std::string& key) const override {
        auto it = settings.find(key);
        return it == settings.end() ? std::string() : it->second;
    }
    bool SaveSetting(const std::string& key, const std::string& value, std::string& err) override {
        if (key == saveFailureKey) {
            err = "synthetic write failure";
            return false;
        }
        settings[key] = value;
        return true;
    }
    std::map<std::string, std::string> settings;   // launcher.ini's settings, as SaveSetting kept them
    std::string saveFailureKey;
    std::vector<assets::LanguageStatus> Languages() const override {
        ++languageReads;
        return languages;
    }
    std::vector<assets::LanguageStatus> languages;   // the data folder's languages, as the verifier would list them
    mutable int languageReads = 0;
    std::vector<assets::EditedFile> EditedFiles(Edition edition) const override {
        auto it = edited.find(edition);
        return it == edited.end() ? std::vector<assets::EditedFile>{} : it->second;
    }
    // As Importer::RestoreOriginal: only a listed file with its original kept; it leaves the list.
    bool RestoreOriginal(Edition edition, const std::string& dest, std::string& err) override {
        std::vector<assets::EditedFile>& list = edited[edition];
        for (size_t k = 0; k < list.size(); ++k) {
            if (list[k].dest != dest) continue;
            if (!list[k].original) {
                err = "no verified copy of " + dest + " is kept; drop the disc again for the original";
                return false;
            }
            list.erase(list.begin() + static_cast<long>(k));
            restored.push_back(dest);
            return true;
        }
        err = dest + " is not an edited settings file";
        return false;
    }
    std::map<Edition, std::vector<assets::EditedFile>> edited;   // the kept edited .sam files an edition
    std::vector<std::string> restored;                           // what Restore original put back, in order

private:
    std::vector<uint8_t> present_;
    std::deque<Script> scripts_;
    Script current_;
    std::vector<ImportProgress> pending_;
    ImportProgress latest_;
    bool running_ = false, hold_ = false, drained_ = false, cancelled_ = false;
    std::vector<std::vector<std::string>> started_;
    std::string lastChoice_ = "eur";
};

// Records of an edition that are files of their own, from one disc.
std::vector<size_t> FileRecords(Edition edition, assets::DiscSource source) {
    std::vector<size_t> out;
    const ManifestRecord* records = assets::ManifestRecords();
    for (size_t i = 0; i < assets::ManifestRecordCount(); ++i)
        if ((records[i].editions & edition) && records[i].source == source && !SideFile(records[i])) out.push_back(i);
    return out;
}

// The European edition as an older pressing of the PC CD leaves it: every sixth PC CD file has other content.
bool OlderPressingMiss(size_t nth) {
    return nth % 6 == 5;
}

void DropOlderPressing(FakeBackend& b, ImportReport& report) {
    std::vector<size_t> pc = FileRecords(assets::kEditionEur, assets::kSourcePcCd);
    std::vector<bool> miss(assets::ManifestRecordCount(), false);
    for (size_t k = 0; k < pc.size(); ++k) {
        if (!OlderPressingMiss(k)) continue;
        miss[pc[k]] = true;
        report.differentVersions.push_back(assets::ManifestRecords()[pc[k]].dest);
    }
    // A side file goes with the file before it.
    const ManifestRecord* records = assets::ManifestRecords();
    bool last = false;
    for (size_t i = 0; i < miss.size(); ++i) {
        if (!(records[i].editions & assets::kEditionEur)) continue;
        if (SideFile(records[i])) miss[i] = last;
        else last = miss[i];
    }
    size_t before = b.CountFiles(assets::kEditionEur);
    b.Fill(assets::kEditionEur,
           [&](size_t i, const ManifestRecord& r) { return r.source == assets::kSourcePcCd && !miss[i]; });
    report.written = b.CountFiles(assets::kEditionEur) - before;
    report.entries = report.hashed = report.matched = pc.size();
    report.unknownFiles = 212;
}

// The US Windows CD's first release (1.0) as it leaves the US Windows folder: every 25th of its files has other content.
void DropFirstRelease(FakeBackend& b, ImportReport& report) {
    report.firstRelease = true; // the importer supplies exact-disc fingerprint evidence, tested by host_pressing
    std::vector<size_t> pc = FileRecords(assets::kEditionUsPc, assets::kSourcePcCd);
    std::vector<bool> miss(assets::ManifestRecordCount(), false);
    for (size_t k = 0; k < pc.size(); ++k) {
        if (k % 25 != 24) continue;
        miss[pc[k]] = true;
        report.differentVersions.push_back(assets::ManifestRecords()[pc[k]].dest);
    }
    size_t before = b.CountFiles(assets::kEditionUsPc);
    b.Fill(assets::kEditionUsPc, [&](size_t i, const ManifestRecord&) { return !miss[i]; });
    report.written = b.CountFiles(assets::kEditionUsPc) - before;
    report.entries = report.hashed = report.matched = pc.size();
    report.unknownFiles = 40;
}

// A US Windows CD whose copy has one damaged film (Reddit, 2026-11-15): every file but data/Movies/jug.tgq is in place,
// and that one has other content.
void DropDamagedFilm(FakeBackend& b, ImportReport& report) {
    const std::string film = "data/Movies/jug.tgq";
    size_t before = b.CountFiles(assets::kEditionUsPc);
    b.Fill(assets::kEditionUsPc, [&](size_t, const ManifestRecord& r) { return film != r.dest; });
    report.differentVersions.push_back(film);
    report.written = b.CountFiles(assets::kEditionUsPc) - before;
    report.entries = report.hashed = report.matched = FileRecords(assets::kEditionUsPc, assets::kSourcePcCd).size();
}

// An older pressing of the European PC CD after it: its films are good (the damaged one is filled for both Windows
// editions), and every sixth of its other files has other content.
void DropOlderPressingAfterDamagedFilm(FakeBackend& b, ImportReport& report) {
    std::vector<size_t> pc = FileRecords(assets::kEditionEurPc, assets::kSourcePcCd);
    std::vector<bool> miss(assets::ManifestRecordCount(), false);
    const ManifestRecord* records = assets::ManifestRecords();
    size_t k = 0;
    for (size_t i : pc) {
        if (std::string(records[i].dest).compare(0, 12, "data/Movies/") == 0 || !OlderPressingMiss(k++)) continue;
        miss[i] = true;
        report.differentVersions.push_back(records[i].dest);
    }
    size_t before = b.CountFiles(assets::kEditionEurPc);
    for (Edition e : {assets::kEditionEur, assets::kEditionEurPc})
        b.Fill(e, [&](size_t i, const ManifestRecord& r) { return r.source == assets::kSourcePcCd && !miss[i]; });
    b.Fill(assets::kEditionUsPc, [](size_t, const ManifestRecord& r) { return std::string(r.dest) == "data/Movies/jug.tgq"; });
    report.written = b.CountFiles(assets::kEditionEurPc) - before + 1;
    report.entries = report.hashed = report.matched = pc.size();
}

void FillWindows(FakeBackend& b) {
    b.FillAll(assets::kEditionUsPc);
    b.FillAll(assets::kEditionEurPc);
}

void FillWindowsAndGold(FakeBackend& b) {
    FillWindows(b);
    b.FillAll(assets::kEditionGold);
}

// Some log rows: real destinations from the manifest, so the log looks as it will.
std::vector<ImportProgress> LogEvents(size_t count) {
    std::vector<ImportProgress> out;
    std::vector<size_t> pc = FileRecords(assets::kEditionEur, assets::kSourcePcCd);
    for (size_t k = 0; k < count && k < pc.size(); ++k) {
        ImportProgress p;
        p.kind = k % 9 == 4 ? ImportProgress::Kind::AlreadyThere
                 : k % 13 == 7 ? ImportProgress::Kind::DifferentVersion
                               : ImportProgress::Kind::Written;
        p.path = std::string("eur/") + assets::ManifestRecords()[pc[k]].dest;
        out.push_back(p);
    }
    return out;
}

// ---- drawing a state

// Game options for the box: a folder of two editions' files under the system's temporary folder, with two players of the
// first, and the game's real sizes' shape (launcher/game_size_rules.h gives the real ones; these need no game header).
struct GameOptionsFolder {
    std::filesystem::path root;
    GameSettingsSource source;

    explicit GameOptionsFolder(const std::string& name) {
        namespace fs = std::filesystem;
        std::error_code ec;
        root = fs::temp_directory_path(ec) / ("tpw-ui-game-options-" + name + "-" + std::to_string(reinterpret_cast<uintptr_t>(this)));
        fs::remove_all(root, ec);
        fs::create_directories(root);
        std::FILE* sam = std::fopen((root / "sound.sam").string().c_str(), "w");
        std::fprintf(sam, "SoundInfo.DEFAULTQUALITY 50\nSoundInfo.SOUNDON 1\nDefaultVolume.SFX 75\nDefaultVolume.MUSIC 60\n"
                          "DefaultVolume.SPEECH 75\nDefaultVolume.MOVIE 100\n");
        std::fclose(sam);
        source.sizes.shapes = {"4:3", "16:10", "16:9"};
        // A hundred heights of 200 at three shapes, and any other size at its own, as a number that holds the size.
        static const auto shapeOf = [](GameSize size) { return size.width * 100 < size.height * 145 ? 0 : size.width * 100 < size.height * 170 ? 1 : 2; };
        source.sizes.chosen = [](int setting, int& shape) {
            GameSize size{3200, 2000};
            if (setting & 0x40000000) size = {(setting >> 15) & 0x7fff, setting & 0x7fff};
            shape = shapeOf(size);
            return size;
        };
        source.sizes.stops = [](int shape, GameSize opened) {
            static const int kWide[] = {4, 16, 16}, kHigh[] = {3, 10, 9};
            std::vector<GameSize> stops;
            for (int i = 1; i <= 10; ++i) stops.push_back({i * 200 * kWide[shape] / kHigh[shape], i * 200});
            if (shapeOf(opened) == shape && std::find(stops.begin(), stops.end(), opened) == stops.end()) {
                stops.push_back(opened);
                std::sort(stops.begin(), stops.end(), [](GameSize a, GameSize b) { return a.height < b.height; });
            }
            return stops;
        };
        source.sizes.closest = [](const std::vector<GameSize>& stops, GameSize size) {
            int best = 0;
            for (int i = 0; i < static_cast<int>(stops.size()); ++i)
                if (std::abs(stops[static_cast<size_t>(i)].height - size.height) < std::abs(stops[static_cast<size_t>(best)].height - size.height))
                    best = i;
            return best;
        };
        source.sizes.setting = [](GameSize size) { return 0x40000000 | size.width << 15 | size.height; };
        const fs::path rootCopy = root;
        source.userFolder = [rootCopy](int edition) { return rootCopy / (edition == 0 ? "us" : "eur"); };
        source.soundSam = [rootCopy](int) { return rootCopy / "sound.sam"; };
    }
    ~GameOptionsFolder() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    std::filesystem::path Config(int edition) const { return source.userFolder(edition) / "save" / "Config.tcf"; }
    std::filesystem::path Player(int edition, const std::string& folder) const {
        return source.userFolder(edition) / "save" / "users" / folder / "gms.dat";
    }
    // A new player's gms.dat: 25 bytes before the 39 of the options, four after.
    void AddPlayer(int edition, const std::string& folder) const {
        std::vector<uint8_t> bytes(68, 0);
        bytes[0] = 0x0c;
        for (int block : {0, 8, 16, 24}) {
            bytes[static_cast<size_t>(25 + block)] = 1;
            bytes[static_cast<size_t>(25 + block + 4)] = 50;
        }
        for (int flag = 32; flag < 39; ++flag) bytes[static_cast<size_t>(25 + flag)] = 1;
        Save(Player(edition, folder), bytes);
    }
    static void Save(const std::filesystem::path& file, const std::vector<uint8_t>& bytes) {
        std::filesystem::create_directories(file.parent_path());
        std::FILE* out = std::fopen(file.string().c_str(), "wb");
        std::fwrite(bytes.data(), 1, bytes.size(), out);
        std::fclose(out);
    }
    static std::vector<uint8_t> Load(const std::filesystem::path& file) {
        std::vector<uint8_t> bytes;
        std::FILE* in = std::fopen(file.string().c_str(), "rb");
        if (!in) return bytes;
        uint8_t buffer[4096];
        size_t got = 0;
        while ((got = std::fread(buffer, 1, sizeof buffer, in)) > 0) bytes.insert(bytes.end(), buffer, buffer + got);
        std::fclose(in);
        return bytes;
    }
};

struct Shot {
    std::string name;
    int width = metric::kStartWidth, height = metric::kStartHeight;
    std::function<void(FakeBackend&)> before;                    // the folder before the screen opens
    std::function<void(LauncherUi&, FakeBackend&, const std::function<void(int)>&)> drive;   // frames(n)
    LauncherUi::Screen screen = LauncherUi::Screen::Home;
    std::string update;   // the update check's state (MakeUpdater), empty: no update check
    bool script = true;   // an install of the install script; false: the Flatpak below
    update::FlatpakCopy flatpak = {};
};

// The release page's opening: the page asked for, never a browser.
std::string gOpened;
bool FakeOpenUrl(const char* url) {
    gOpened = url;
    return true;
}

// The About box's Export logs: a scripted export that counts its calls and says ok or not.
int gExportCalls = 0;
bool gExportOk = true;
std::string gExportFolder;
LogsExport FakeExportLogs(const std::string& logsFolder) {
    ++gExportCalls;
    gExportFolder = logsFolder;
    LogsExport result;
    result.ok = gExportOk;
    result.message = gExportOk ? "Saved to Downloads: STP-TPW Launcher v0.2.0-dev logs 2026-10-25 10-12.txt" : "The Downloads folder was not found.";
    result.folder = gExportOk ? "/Users/player/Downloads" : "";
    return result;
}

constexpr float kDt = 1.0f / 60;

// The About box's Show logs: a scripted reveal that counts its calls and says it worked (so the folder is not opened).
int gShowCalls = 0;
std::string gShowFolder;
bool FakeShowLogs(const std::string& logsFolder) {
    ++gShowCalls;
    gShowFolder = logsFolder;
    return true;
}

SDL_Event DropEvent(SDL_EventType type, float x = 0, float y = 0, const char* data = nullptr) {
    SDL_Event e{};
    e.type = type;
    e.drop.x = x;
    e.drop.y = y;
    e.drop.data = data;
    return e;
}

SDL_Event MotionEvent(float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.x = x;
    e.motion.y = y;
    return e;
}

SDL_Event ButtonEvent(SDL_EventType type, float x, float y) {
    SDL_Event e{};
    e.type = type;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = x;
    e.button.y = y;
    return e;
}

// `lines` of the wheel; positive: towards the top.
SDL_Event WheelEvent(float lines) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.y = lines;
    e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    return e;
}

// A click at the middle of `r`: the pointer moved there, the button down and up, a frame each.
void ClickAt(LauncherUi& ui, const Rect& r, const std::function<void(int)>& frames) {
    ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
    frames(1);
    ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
    frames(1);
    ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
    frames(1);
}

void FillEverything(FakeBackend& b) {
    b.FillAll(assets::kEditionUs);
    b.FillAll(assets::kEditionEur);
    b.FillAll(assets::kEditionGold);
}

// Edited .sam files the US edition keeps (tpw-port #94): one the game reads to its end, one with a line its parser stops
// at, and one with no original kept yet (edited before the launcher kept copies).
void EditUsSettings(FakeBackend& b) {
    const std::string folder = "/home/player/.local/share/STP-TPW Launcher/assets/us/Theme Park Data/";
    b.edited[assets::kEditionUs] = {
        {"data/levels/Standard.sam", folder + "data/levels/Standard.sam", true, 0},
        {"data/levels/Online_Standard.sam", folder + "data/levels/Online_Standard.sam", true, 161},
        {"data/med.sam", folder + "data/med.sam", false, 0},
    };
}


std::vector<std::string> g_written;

int gSwitches = 0;               // the switches to a new version MakeUpdater's updaters started
bool gSwitchStarts = true;       // false: they do not start

// An update check (updater.h) brought to `state` with no internet and no script, as the window would have it: "found"
// (version 0.0.9 is out), "offline" (found on an earlier launch, Update pressed with no answer now), "staging" (the
// script on its third step, until the updater goes), "staged" or "failed". "first": nothing found yet (the home as a first
// launch has it). `script` false: not an install of the install script, but the Flatpak when `flatpak` says so. `image`: an
// AppImage of this file instead, whose "switch" is the rename that puts the new one in its place
// (appimage_update_tests.cpp has the rest of it).
std::unique_ptr<Updater> MakeUpdater(FakeBackend& b, const std::string& state, bool script = true,
                                     const std::string& image = "", const update::FlatpakCopy& flatpak = {}) {
    update::Current current;
    current.version = "0.0.3";
    current.flatpak = flatpak;
    {   // an earlier updater's relaunch goes, with its locks
        appimage::Relaunch before;
        appimage::TakeRelaunch(before);
    }
    if (!image.empty()) {
        current.image.appImage = current.image.canUpdate = true;
        current.image.file = image;
        current.image.identity = appimage::Identify(image);
    } else if (script) current.install.dir = "/Users/player/Applications/STP-TPW-Launcher";
    UpdaterHooks hooks;
    hooks.spawn = [](const std::vector<std::string>&, const std::string&, std::string& err) {   // never the real script
        ++gSwitches;
        if (!gSwitchStarts) err = "no such file";
        return gSwitchStarts;
    };
    hooks.questions.latestRelease = [state](const tpw::net::Limits&) {
        tpw::net::Release r;
        r.answered = state != "offline";
        r.version = state == "first" ? "" : "0.0.9";
        r.why = r.answered ? "" : "curl failed (exit code 6)";
        return r;
    };
    hooks.questions.onlinePointer = [](const tpw::net::Limits&) {   // never the real one: no internet in the tests
        tpw::net::OnlinePointer p;
        p.why = "not asked in the tests";
        return p;
    };
    hooks.run = [state](const tpw::proc::Options& o) {
        o.onLine("STEP 1/4 Checking this computer");
        o.onLine("STEP 2/4 Downloading the source");
        tpw::proc::Result r;
        r.started = true;
        if (state == "staging") {
            o.onLine("STEP 3/4 Building the new version (a few minutes)");
            while (!o.cancel->load()) SDL_Delay(5);
            r.cancelled = true;
        } else if (state == "failed") {
            o.onLine("RESULT fail Couldn't download the source. Check the internet connection and try again.");
            r.exitCode = 1;
        } else {
            o.onLine("RESULT ok 0.0.9");
            r.exitCode = 0;
        }
        return r;
    };
    hooks.exists = [](const std::string&) { return true; };
    hooks.image.text = [](const std::string&, const std::string& name, const tpw::net::Limits&) {
        tpw::net::Download d;
        d.ok = name == "SHA256SUMS.txt";   // the SHA-256 of an empty file
        d.body = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  STP-TPW-Launcher-0.0.9-x86_64.AppImage\n";
        return d;
    };
    hooks.image.file = [state](const std::string&, const std::string&, const std::string&, const tpw::net::Limits& limits) {
        while (state == "staging" && !limits.cancel->load()) SDL_Delay(5);
        tpw::net::Download d;
        d.ok = state != "staging" && state != "failed";
        if (!d.ok) d.problem = state == "failed" ? tpw::net::Download::Problem::Network : tpw::net::Download::Problem::Stopped;
        return d;
    };
    hooks.image.link = [](const std::string&, const std::string&, std::string&) { return true; };
    hooks.image.rename = [](const std::string&, const std::string&, std::string& err) {
        ++gSwitches;
        if (!gSwitchStarts) err = "no such file";
        return gSwitchStarts;
    };
    hooks.image.run = [](const tpw::proc::Options&) {
        tpw::proc::Result r;
        r.started = true;
        r.exitCode = 0;
        r.output = "STP/TPW Launcher v0.0.9\n";
        return r;
    };
    if (state == "offline") {
        b.settings[kUpdateFoundKey] = "0.0.9";
        b.settings[kUpdateLastCheckKey] = std::to_string(static_cast<long long>(std::time(nullptr)));
    }
    auto updater = std::make_unique<Updater>(b, current, nullptr, hooks);
    auto settle = [&](bool staging) {
        for (int i = 0; i < 2000; ++i) {
            updater->Poll();
            const Updater::Phase p = updater->CurrentPhase();
            if (staging ? p == Updater::Phase::Staging &&
                              updater->StepText().find(image.empty() ? "step 3" : "step 1") != std::string::npos
                        : p != Updater::Phase::Checking && p != Updater::Phase::Probing && p != Updater::Phase::Staging)
                return;
            SDL_Delay(2);
        }
        Check(false, "update check " + state + ": did not settle");
    };
    updater->StartupCheck(static_cast<long long>(std::time(nullptr)));
    settle(false);
    if (state != "found" && state != "first") {
        updater->Update();
        settle(state == "staging");
    }
    return updater;
}

void Render(const std::string& dir, const Shot& shot, int scale) {
    std::string label = shot.name + " @" + std::to_string(scale) + "x";
    int pw = shot.width * scale, ph = shot.height * scale;
    SDL_Surface* surface = SDL_CreateSurface(pw, ph, SDL_PIXELFORMAT_XRGB8888);
    Check(surface != nullptr, label + ": SDL_CreateSurface: " + SDL_GetError());
    if (!surface) return;
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    Check(renderer != nullptr, label + ": SDL_CreateSoftwareRenderer: " + SDL_GetError());
    if (!renderer) {
        SDL_DestroySurface(surface);
        return;
    }
    {
        FakeBackend backend;
        if (shot.before) shot.before(backend);
        LauncherUi ui(renderer, backend);
        Check(ui.Ok(), label + ": fonts: " + ui.Error());
        std::unique_ptr<Updater> updater;   // goes before the window it is shown in
        if (!shot.update.empty()) {
            updater = MakeUpdater(backend, shot.update, shot.script, "", shot.flatpak);
            ui.SetOpenUrl(FakeOpenUrl);
            ui.SetUpdater(updater.get());
        }
        auto step = [&](float dt) {
            ui.Frame(dt, static_cast<float>(shot.width), static_cast<float>(shot.height), static_cast<float>(scale));
        };
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) step(kDt);
        };
        // Every frame but the last is drawn into a one-pixel viewport: the software renderer then clips each triangle
        // and blit to it, so those frames cost their layout and almost no drawing. The launcher never sets the viewport,
        // and each frame clears and draws the whole window again, so the last frame's picture is the same.
        const SDL_Rect pixel{0, 0, 1, 1};
        SDL_SetRenderViewport(renderer, &pixel);
        frames(1);
        if (shot.drive) shot.drive(ui, backend, frames);
        // Let the springs settle: two seconds in long steps (the springs integrate in small ones of their own).
        for (int i = 0; i < 20; ++i) {
            if (i == 19) SDL_SetRenderViewport(renderer, nullptr);
            step(0.1f);
        }
        Check(ui.CurrentScreen() == shot.screen, label + ": not on the expected screen");
        Check(SDL_FlushRenderer(renderer), label + ": SDL_FlushRenderer: " + SDL_GetError());
        SDL_Surface* rgb = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGB24);
        Check(rgb != nullptr, label + ": SDL_ConvertSurface: " + SDL_GetError());
        if (rgb) {
            // Drawn at all: more than a handful of distinct colours.
            const uint8_t* px = static_cast<const uint8_t*>(rgb->pixels);
            std::vector<uint32_t> seen;
            for (int y = 0; y < rgb->h && seen.size() < 64; y += 7)
                for (int x = 0; x < rgb->w && seen.size() < 64; x += 5) {
                    const uint8_t* p = px + static_cast<size_t>(y) * rgb->pitch + x * 3;
                    uint32_t c = (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
                    bool known = false;
                    for (uint32_t s : seen) known = known || s == c;
                    if (!known) seen.push_back(c);
                }
            Check(seen.size() >= 16, label + ": the picture is nearly blank");
            std::string path = dir + "/" + shot.name + "@" + std::to_string(scale) + "x.png";
            Check(WritePng(path, rgb->w, rgb->h, px, rgb->pitch), label + ": cannot write " + path);
            int w = 0, h = 0;
            Check(PngSize(path, w, h) && w == pw && h == ph, label + ": the PNG has the wrong size");
            g_written.push_back(path);
            SDL_DestroySurface(rgb);
        }
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
}

// ---- the states

// The Mods box's rows (SetMods): tpw-mods' Enable strikes and Patrolling staff can cross bridges as their mod.json files
// have them, and a made-up mod that conflicts with Enable strikes, for the European edition only, and changes saved games
// (with no category or summary, as an outside mod.json may leave them out: in Gameplay, its text's first sentence).
ModRow EnableStrikes() {
    ModRow row;
    row.id = "enable-strikes";
    row.name = "Enable strikes";
    row.category = "Gameplay";
    row.summary = "Unhappy staff can go on strike in an open park.";
    row.version = "1.1.1";
    row.author = "TPW Decomp";
    row.text = "Staff can go on strike in an open park, as Bullfrog's code was written to do before the release blocked "
               "it. Strikes still need a park older than 24 months and staff with a real grievance. The advisor also gives the two "
               "strike messages the original never used: a last warning a week before a strike, and word when a strike is over.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.saves = ModSaves::kValues;
    return row;
}
ModRow StaffCrossBridges() {
    ModRow row;
    row.id = "staff-cross-bridges";
    row.name = "Patrolling staff can cross bridges";
    row.category = "Gameplay";
    row.summary = "Staff on patrol walk over footbridges too.";
    row.version = "1.0.1";
    row.author = "TPW Decomp";
    row.text = "Staff walking their rounds can cross a footbridge, like the bridge over the stream in the Lost Kingdom. In "
               "the original they only crossed one when sent to a job on the other side. A bridge outside a worker's patrol "
               "area is still never taken.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.saves = ModSaves::kValues;
    return row;
}
// A content mod (mod.json's "content") before the player's own disc is converted: locked, as launcher/main.cpp gives it.
ModRow Ps1Rides() {
    ModRow row;
    row.id = "ps1-rides";
    row.name = "PlayStation rides";
    row.category = "Bonus Content";
    row.summary = "The PlayStation edition's seven rides, from your own disc.";
    row.version = "0.1.0";
    row.author = "TPW Decomp";
    row.text = "Adds the rides only the PlayStation edition had, converted from your own PlayStation disc.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.saves = ModSaves::kNeedsMod;
    row.locked = ContentModLockedText("ps1");
    row.content = "ps1";
    return row;
}
// The same once the player's PlayStation disc is converted: its rides, as launcher/main.cpp reads them.
ModRow Ps1RidesConverted() {
    ModRow row = Ps1Rides();
    row.locked.clear();
    row.rides = {"Crazy Clown", "Jumping Skulls", "Eye Slide", "Aztec Bounce", "Diplo-Dip", "Inca Pot", "Romper Stomper",
                 "Tower"};
    return row;
}
// The TPI Worlds and Rides mod (tpw-mods tpi-worlds, content "tpi") before the player's own Theme Park Inc disc is
// converted: locked, as launcher/main.cpp gives it.
ModRow TpiWorlds() {
    ModRow row;
    row.id = "tpi-worlds";
    row.name = kTpiModName;
    row.category = "Bonus Content";
    row.summary = "Three SimCoaster worlds, from your own copy of that game.";
    row.version = "0.1.0";
    row.author = "TPW Decomp";
    row.text = "Adds SimCoaster AKA Theme Park Inc's three worlds and their rides, converted from your own SimCoaster AKA Theme Park Inc disc.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.saves = ModSaves::kNeedsMod;
    row.locked = ContentModLockedText("tpi");
    row.content = "tpi";
    return row;
}
// The same once the disc is converted: its three worlds, as launcher/main.cpp reads them (platform/tpi_content.h).
ModRow TpiWorldsConverted() {
    ModRow row = TpiWorlds();
    row.locked.clear();
    row.rides = {"Arabian Nights", "Polar Zone", "Land of Invention"};
    return row;
}
// The same converted by an older converter that the launcher could not run again (launcher/tpi_refresh.h).
ModRow TpiWorldsStale() {
    ModRow row = TpiWorldsConverted();
    row.stale = true;
    return row;
}
// tpw-mods' Entertainers' second acts, and its PS2 Guest Models (3D) locked until the player's own PlayStation 2 disc is
// converted, as their mod.json files have them.
ModRow SecondActs() {
    ModRow row;
    row.id = "entertainer-second-acts";
    row.name = "Entertainers' second acts";
    row.category = "Bonus Content";
    row.summary = "Eight entertainer costumes perform their unused second act.";
    row.version = "1.0.1";
    row.author = "TPW Decomp";
    row.text = "Eight entertainer costumes have a finished second act in the game's files that never plays: the vampire, "
               "Frankenstein's monster and the hunchback (Halloween World), the dinosaur, the explorer and the tribal dancer "
               "(Lost Kingdom), and the orange alien and the purple monster (Space Zone). With the mod on, each act is the "
               "first or the second at random. Both last as long and cheer visitors alike.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.saves = ModSaves::kValues;
    return row;
}
ModRow Ps2Characters() {
    ModRow row;
    row.id = "ps2-characters";
    row.name = "PS2 Guest Models (3D)";
    row.category = "Bonus Content";
    row.summary = "Children, staff and entertainers as the PS2's 3D models.";
    row.version = "0.1.1";
    row.author = "TPW Decomp";
    row.text = "Draws the park's children, staff and entertainers as the PlayStation 2 edition's 3D models, converted from "
               "your own PlayStation 2 disc: walking and animated where the sprites were, with the visitors' heads on rides "
               "and in the first-person views too. The PC's two mechanics share the PS2's one, and the four entertainers it "
               "has no model for wear one from their own world (the ladybird the flower, the hunchback Frankenstein's "
               "monster, the native the hunter, the tentacle monster the alien). Every staff and entertainer type can still "
               "be hired. Locked until that disc's models are in the data folder: drop the disc on the launcher. Display "
               "only: parks play and save exactly as before.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.locked = ContentModLockedText("ps2");
    row.content = "ps2";
    return row;
}
// Every mod of tpw-mods, in its mods.cmake's order, the content ones before the player's discs are converted.
std::vector<ModRow> AllMods() {
    return {EnableStrikes(), StaffCrossBridges(), Ps1Rides(), TpiWorlds(), SecondActs(), Ps2Characters()};
}
ModRow NoStrikes() {
    ModRow row;
    row.id = "no-strikes";
    row.name = "No strikes";
    row.version = "0.1.0";
    row.author = "A tester";
    row.text = "Staff never strike.";
    row.editions[1] = true;
    row.saves = ModSaves::kValues;
    row.conflicts = {"enable-strikes"};
    return row;
}

// A made-up mod that changes parks for good.
ModRow NewCapacities() {
    ModRow row;
    row.id = "new-capacities";
    row.name = "New capacities";
    row.category = "Gameplay";
    row.summary = "Rides hold more visitors.";
    row.version = "0.1.0";
    row.author = "A tester";
    row.text = "Every ride of a park is given a larger capacity.";
    row.editions[0] = row.editions[1] = row.editions[2] = true;
    row.saves = ModSaves::kPermanent;
    return row;
}

void PartialUsEur(FakeBackend& b) {
    b.FillAll(assets::kEditionUs);
    b.Fill(assets::kEditionEur, [](size_t, const ManifestRecord& r) { return r.source == assets::kSourcePcCd; });
}

// A language as Importer::Languages() lists it: complete, or `speechMissing` of its 20 speech files short, or `textMissing`
// of its text files; `baseDateFonts` with or without the base edition's date fonts there.
assets::LanguageStatus Language(const std::string& name, size_t speechMissing = 0, size_t textMissing = 0,
                                bool baseDateFonts = false, bool dateFontsPresent = true) {
    assets::LanguageStatus l;
    l.name = name;
    l.text = 61;
    l.textPresent = l.text - textMissing;
    l.filter = l.filterPresent = 1;
    l.meshes = l.meshesPresent = 3;
    l.speech = 20;
    l.speechPresent = l.speech - speechMissing;
    l.baseDateFonts = baseDateFonts;
    l.baseDateFontsPresent = dateFontsPresent;
    l.oldTables = baseDateFonts;
    bool complete = speechMissing == 0 && textMissing == 0 && (!baseDateFonts || dateFontsPresent);
    l.state = complete ? assets::LanguageStatus::State::Available : assets::LanguageStatus::State::Partial;
    return l;
}

// The languages of the five-language European disc (English, French, German, Danish, Swedish), as its import leaves them.
void FiveLanguages(FakeBackend& b) {
    PartialUsEur(b);
    b.languages = {Language("English"), Language("French"), Language("German"), Language("Danish"), Language("Swedish")};
}

// A data folder with languages from several discs, some of them short of a file.
std::vector<assets::LanguageStatus> MixedLanguages() {
    return {
        Language("English"), Language("American"), Language("French"), Language("German", 3),
        Language("Danish", 0, 2),                     // text short: not offered
        Language("Spanish", 0, 0, true, false),       // needs the base edition's date fonts, not there: not offered
        Language("Italian", 0, 0, true, true), Language("Dutch", 20), Language("Korean"),
        Language("TraditionalChinese"), assets::LanguageStatus{},
    };
}

// Both editions with the mixed languages; the European game is kept in French, the US one in Japanese, which is gone.
void MixedLanguagesKept(FakeBackend& b) {
    FillEverything(b);
    b.languages = MixedLanguages();
    b.settings[kLanguageEurKey] = "French";
    b.settings[kLanguageUsKey] = "Japanese";
}

// The About box's "Made with" rows: every one has a version and a licence, and the versions are the libraries' own
// (SDL's run-time version equals the headers the build compiled, zlib's likewise), none written into the launcher.
void CheckAboutRows(LauncherUi& ui) {
    static bool done = false;   // the shot is drawn at two scales; once is enough
    if (done) return;
    done = true;
    std::vector<MadeWith> rows = ui.AboutRows();
    auto find = [&](const std::string& prefix) -> const MadeWith* {
        for (const MadeWith& r : rows)
            if (r.name.compare(0, prefix.size(), prefix) == 0) return &r;
        return nullptr;
    };
    for (const MadeWith& r : rows) {
        Check(!r.version.empty(), "About: " + r.name + " has a version");
        Check(!r.license.empty(), "About: " + r.name + " has a licence");
        Check(r.version.find_first_not_of("0123456789.ab, ") == std::string::npos,
              "About: " + r.name + "'s version \"" + r.version + "\" is a version number");
    }
    std::string sdl = std::to_string(SDL_MAJOR_VERSION) + "." + std::to_string(SDL_MINOR_VERSION) + "." +
                      std::to_string(SDL_MICRO_VERSION);
    const MadeWith* row = find("SDL");
    Check(row != nullptr, "About lists SDL");
    if (row) CheckEq(row->version, sdl, "About: SDL's version is the headers' (SDL_VERSION)");
    row = find("zlib");
    Check(row != nullptr, "About lists zlib");
    if (row) CheckEq(row->version, ZLIB_VERSION, "About: zlib's version is the headers' (ZLIB_VERSION)");
    row = find("libjpeg");
    Check(row != nullptr, "About lists libjpeg");
    if (row) CheckEq(row->license, "IJG License", "About: libjpeg's licence");
    row = find("libarchive");
    Check(row != nullptr, "About lists libarchive");
    if (row) CheckEq(row->version, ARCHIVE_VERSION_ONLY_STRING, "About: libarchive's version is the headers'");
    row = find("liblzma");
    Check(row != nullptr, "About lists liblzma");
    if (row) CheckEq(row->version, LZMA_VERSION_STRING, "About: liblzma's version is the headers'");
    Check(find("stb_truetype") != nullptr, "About lists stb");
    Check(find("Fredoka") != nullptr && find("Nunito") != nullptr, "About lists both fonts");
#if TPW_TEST_FFMPEG
    row = find("FFmpeg");
    Check(row != nullptr, "About lists FFmpeg (the build plays the films)");
    if (row) CheckEq(row->license, "GNU LGPL 2.1 or later", "About: FFmpeg's licence");
#else
    Check(find("FFmpeg") == nullptr, "About leaves FFmpeg out (the build skips the films)");
#endif

    // The Licenses box's texts (the maintainer, 2026-11-16: the "Made with" table gone, its licences' notices kept): each row's
    // notice is what its licence asks a program built with it to carry.
    const auto has = [&](const std::string& prefix, const std::string& text, const std::string& what) {
        const MadeWith* r = find(prefix);
        Check(r != nullptr && r->notice.find(text) != std::string::npos, "Licenses: " + what);
    };
    for (const MadeWith& r : rows) Check(r.notice.size() > 100, "Licenses: " + r.name + " has its notice");
    has("SDL", "This software is provided 'as-is'", "SDL's zlib License text");
    has("zlib", "Jean-loup Gailly and Mark Adler", "zlib's notice");
    has("libjpeg", "This software is based in part on the work of the Independent JPEG Group",
        "libjpeg's sentence the IJG License asks for");
    has("libarchive", "Redistribution and use in source and binary forms", "libarchive's BSD notice");
    has("liblzma", "Permission to use, copy, modify, and/or distribute", "liblzma's 0BSD text");
    has("stb_truetype", "Permission is hereby granted", "stb's licence");
    has("Fredoka", "SIL OPEN FONT LICENSE", "Fredoka's OFL");
    has("Fredoka", "The Fredoka Project Authors", "Fredoka's copyright");
    has("Nunito", "SIL OPEN FONT LICENSE", "Nunito's OFL");
#if TPW_TEST_FFMPEG
    has("FFmpeg", "GNU LESSER GENERAL PUBLIC LICENSE", "FFmpeg's notice carries the LGPL's text");
    has("FFmpeg", "github.com/ThemeParkWorldDecomp/tpw-port", "FFmpeg's notice says where the source is");
#endif

    // The port's own license (tpw-port #138): GPL-3.0-or-later, its warranty words, where its full text is, and that the
    // original game's code and data are not covered. It is not one of the libraries.
    const MadeWith port = PortLicense();
    CheckEq(port.name, std::string(kProductName), "Licenses: the port's own license is the launcher's");
    CheckEq(port.version, std::string(kLauncherVersion), "Licenses: the port's own license names the launcher's version");
    CheckEq(port.license, std::string("GNU GPL 3.0 or later"), "Licenses: the port's own license");
    for (const char* text : {"GNU General Public License", "either version 3 of the License, or (at your option) any later",
                             "WITHOUT ANY WARRANTY", "LICENSE file", "github.com/ThemeParkWorldDecomp/tpw-port",
                             "gnu.org/licenses", "Electronic Arts"})
        Check(port.notice.find(text) != std::string::npos, std::string("Licenses: the port's notice has ") + text);
    Check(find(kProductName) == nullptr, "Licenses: the port is not listed among the libraries");
}

std::vector<Shot> Shots() {
    using Screen = LauncherUi::Screen;
    std::vector<Shot> shots;

    shots.push_back({"01-home-empty", metric::kStartWidth, metric::kStartHeight, nullptr, nullptr, Screen::Home, {}});

    shots.push_back({"02-home-drag-over-field", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, 400, 200));
                     },
                     Screen::Home, {}});

    shots.push_back({"03-home-drag-over-eu-tile", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         Rect t = ui.TileRect(1);
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, t.CentreX(), t.CentreY()));
                     },
                     Screen::Home, {}});

    shots.push_back({"04-checking", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>& frames) {
                         FakeBackend::Script s;
                         s.events = LogEvents(40);
                         size_t total = FileRecords(assets::kEditionEur, assets::kSourcePcCd).size() + 212;
                         s.latest.kind = ImportProgress::Kind::Hashing;
                         s.latest.n = total * 2 / 5;
                         s.latest.total = total;
                         s.latest.totalBytes = 412ull << 20;
                         s.latest.bytes = s.latest.totalBytes * 2 / 5;
                         s.latest.path = "Theme Park World.iso/a folder/another folder/a file being read";
                         s.holdOpen = true;
                         b.Queue(s);
                         ui.OfferPaths({"/home/player/Theme Park World.iso"});
                         frames(2);
                         ui.OfferPaths({"/home/player/SimTheme Park.dmg"});   // queued, with a notice
                     },
                     Screen::Checking, {}});

    shots.push_back({"05-result-older-pressing", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.events = LogEvents(12);
                         s.finish = DropOlderPressing;
                         b.Queue(s);
                         ui.OfferPaths({"/media/PC CD"});
                     },
                     Screen::Result, {}});

    shots.push_back({"06-result-all-confirmed", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         b.Fill(assets::kEditionEur,
                                [](size_t, const ManifestRecord& r) { return r.source == assets::kSourcePcCd; });
                     },
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend& fb, ImportReport& r) {
                             size_t before = fb.CountFiles(assets::kEditionUs) + fb.CountFiles(assets::kEditionEur);
                             fb.FillAll(assets::kEditionUs);
                             fb.FillAll(assets::kEditionEur);
                             r.written = fb.CountFiles(assets::kEditionUs) + fb.CountFiles(assets::kEditionEur) - before;
                             r.unknownFiles = 31;
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/Mac CD"});
                     },
                     Screen::Result, {}});

    shots.push_back({"07-result-mac-files-missing", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.events = LogEvents(30);
                         s.finish = [](FakeBackend& fb, ImportReport& r) {
                             fb.Fill(assets::kEditionEur,
                                     [](size_t, const ManifestRecord& rec) { return rec.source == assets::kSourcePcCd; });
                             r.written = fb.CountFiles(assets::kEditionEur);
                             r.unknownFiles = 212;
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/PC CD"});
                     },
                     Screen::Result, {}});

    shots.push_back({"08-home-mixed-hover-tile", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         b.FillAll(assets::kEditionUs);
                         b.Fill(assets::kEditionEur, [](size_t i, const ManifestRecord& r) {
                             return r.source == assets::kSourcePcCd && i % 3 != 0;
                         });
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         Rect t = ui.TileRect(1);
                         ui.HandleEvent(MotionEvent(t.CentreX(), t.CentreY()));
                     },
                     Screen::Home, {}});

    shots.push_back({"09-play-two-editions-gold", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         b.FillAll(assets::kEditionUs);
                         b.FillAll(assets::kEditionEur);
                         b.FillAll(assets::kEditionGold);
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ShowScreen(LauncherUi::Screen::Play);
                         ui.ChoosePlay(assets::kEditionEur, true);
                     },
                     Screen::Play, {}});

    shots.push_back({"10-play-one-edition", metric::kStartWidth, metric::kStartHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ShowScreen(LauncherUi::Screen::Play);
                     },
                     Screen::Play, {}});

    shots.push_back({"11-settings-remove-confirm", metric::kStartWidth, metric::kStartHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ArmRemove(assets::kEditionUs);
                     },
                     Screen::Home, {}});

    shots.push_back({"12-about", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetLogsFolder("/Users/player/Library/Application Support/STP-TPW Launcher/logs");
                         ui.ShowAbout(true);
                         CheckAboutRows(ui);
                     },
                     Screen::Home, {}});

    shots.push_back({"12b-about-exported", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.SetLogsFolder("/Users/player/Library/Application Support/STP-TPW Launcher/logs");
                         ui.SetExportLogs(&FakeExportLogs);
                         ui.ShowAbout(true);
                         frames(2);
                         const Rect r = ui.ExportLogsRect();
                         ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
                         frames(1);
                         ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
                         frames(1);
                         ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
                         frames(2);
                         Check(ui.OpenDownloadsRect().w > 0, "About picture: the export saved");
                     },
                     Screen::Home, {}});

    shots.push_back({"13-home-wide", 1100, 760, PartialUsEur, nullptr, Screen::Home, {}});

    shots.push_back({"14-home-smallest", metric::kMinWidth, metric::kMinHeight, nullptr, nullptr, Screen::Home, {}});

    shots.push_back({"15-result-older-pressing-smallest", metric::kMinWidth, metric::kMinHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = DropOlderPressing;
                         b.Queue(s);
                         ui.OfferPaths({"/media/PC CD"});
                     },
                     Screen::Result, {}});

    shots.push_back({"16-checking-smallest", metric::kMinWidth, metric::kMinHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.events = LogEvents(200);
                         s.latest.kind = ImportProgress::Kind::Scanning;
                         s.latest.total = 1250;
                         s.latest.path = "SimTheme Park.dmg/SimTheme Park/Data";
                         s.holdOpen = true;
                         b.Queue(s);
                         ui.OfferPaths({"/home/player/SimTheme Park.dmg"});
                     },
                     Screen::Checking, {}});

    shots.push_back({"31-home-windows-editions", metric::kStartWidth, metric::kStartHeight, FillWindows, nullptr,
                     Screen::Home, {}});
    shots.push_back({"32-result-first-release", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = DropFirstRelease;
                         b.Queue(s);
                         ui.OfferPaths({"/media/SimTheme Park (USA).bin"});
                     },
                     Screen::Result, {}});
    shots.push_back({"33-home-ready-windows-gold", metric::kStartWidth, metric::kStartHeight, FillWindowsAndGold,
                     nullptr, Screen::Home, {}});
    shots.push_back({"34-play-windows-edition", metric::kStartWidth, metric::kStartHeight, FillWindows,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ShowScreen(LauncherUi::Screen::Play);
                     },
                     Screen::Play, {}});
    shots.push_back({"35-home-windows-smallest", metric::kMinWidth, metric::kMinHeight, FillWindows, nullptr,
                     Screen::Home, {}});

    shots.push_back({"17-result-nothing-new", metric::kStartWidth, metric::kStartHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend& fb, ImportReport& r) {
                             r.alreadyThere = fb.CountFiles(assets::kEditionUs);
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/Mac CD"});
                     },
                     Screen::Result, {}});

    shots.push_back({"19-result-damaged", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend&, ImportReport& r) {
                             r.errors.push_back("Mac CD.zip/damaged.dat: zip: checksum mismatch in damaged.dat");
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/Mac CD.zip"});
                     },
                     Screen::Result, {}});

    // Gaps that do not block Play: the US Windows edition without one intro film is ready, orange, with a What's
    // missing button that lists the film and what it costs; a partial edition is red and lists its essential files.
    // Every record but the film `gone` (empty: but every film).
    const auto allBut = [](const std::string& gone) {
        return [gone](size_t, const ManifestRecord& r) {
            const std::string dest = r.dest;
            return dest.compare(0, 12, "data/Movies/") != 0 || (!gone.empty() && dest != gone);
        };
    };
    const auto oneFilmGone = [allBut](FakeBackend& b) {
        b.Fill(assets::kEditionUsPc, allBut("data/Movies/jug.tgq"));
        b.FillAll(assets::kEditionEurPc);
    };
    shots.push_back({"47-home-ready-film-gap", metric::kStartWidth, metric::kStartHeight, oneFilmGone,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         Check(ui.MissingButtonRect(0).w > 0 && ui.MissingButtonRect(1).w == 0,
                               "ready home: What's missing on the orange tile only");
                     },
                     Screen::Home, {}});
    shots.push_back({"47-ready-home-film-gap", metric::kStartWidth, metric::kStartHeight,
                     [oneFilmGone](FakeBackend& b) {
                         oneFilmGone(b);
                         b.FillAll(assets::kEditionGold);
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         Check(ui.MissingButtonRect(0).w > 0 && ui.MissingButtonRect(1).w == 0,
                               "all-confirmed home: What's missing on the orange tile only");
                     },
                     Screen::Home, {}});
    // An orange card's state line (the maintainer, 2026-11-19): the pointer over it lists the gaps in short, a click on it opens
    // the What's missing box; a green card's has neither.
    const auto hoverState = [](LauncherUi& ui, const std::function<void(int)>& frames, const char* where) {
        const Rect r = ui.StateLineRect(0);
        Check(r.w > 0 && ui.StateLineRect(1).w == 0, std::string(where) + ": a state line to point at on the orange card only");
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(30);
        Check(ui.GapHintShown() == 0 && ui.GapHintRect().w > 0 && ui.MissingOpen() < 0,
              std::string(where) + ": the pointer over the orange state line shows its gaps");
    };
    shots.push_back({"47-home-film-gap-hover", metric::kStartWidth, metric::kStartHeight, oneFilmGone,
                     [hoverState](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         hoverState(ui, frames, "drop-field home");
                     },
                     Screen::Home, {}});
    shots.push_back({"47-home-film-gap-hover-smallest", metric::kMinWidth, metric::kMinHeight, oneFilmGone,
                     [hoverState](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         hoverState(ui, frames, "drop-field home, smallest");
                     },
                     Screen::Home, {}});
    shots.push_back({"47-ready-home-film-gap-hover", metric::kStartWidth, metric::kStartHeight,
                     [oneFilmGone](FakeBackend& b) {
                         oneFilmGone(b);
                         b.FillAll(assets::kEditionGold);
                     },
                     [hoverState](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         hoverState(ui, frames, "all-confirmed home");
                         ui.HandleEvent(MotionEvent(10, 10));
                         frames(2);
                         Check(ui.GapHintShown() < 0, "all-confirmed home: the pointer gone, so are the gaps");
                         hoverState(ui, frames, "all-confirmed home, again");
                     },
                     Screen::Home, {}});
    shots.push_back({"47-ready-home-green", metric::kStartWidth, metric::kStartHeight, FillEverything,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         Check(ui.StateLineRect(0).w == 0 && ui.StateLineRect(1).w == 0 && ui.MissingButtonRect(0).w == 0,
                               "green home: no state line to point at, no What's missing");
                         ui.HandleEvent(MotionEvent(metric::kStartWidth * 0.25f, metric::kStartHeight * 0.3f));
                         frames(30);
                         Check(ui.GapHintShown() < 0, "green home: nothing listed under the pointer");
                     },
                     Screen::Home, {}});
    shots.push_back({"47-state-line-click", metric::kStartWidth, metric::kStartHeight, oneFilmGone,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         ClickAt(ui, ui.StateLineRect(0), frames);
                         Check(ui.MissingOpen() == 0 && ui.GapHintShown() < 0,
                               "a click on the orange state line opens What's missing, over the short list");
                     },
                     Screen::Home, {}});
    shots.push_back({"47-whats-missing-film", metric::kStartWidth, metric::kStartHeight, oneFilmGone,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         ui.ShowMissing(0);
                     },
                     Screen::Home, {}});
    shots.push_back({"47-whats-missing-essential-smallest", metric::kMinWidth, metric::kMinHeight,
                     [](FakeBackend& b) {
                         b.Fill(assets::kEditionUsPc, [](size_t i, const ManifestRecord&) { return i % 7 != 0; });
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         Check(ui.MissingButtonRect(0).w > 0 && ui.MissingButtonRect(1).w == 0,
                               "drop-field home: What's missing on the partial tile only");
                         ui.ShowMissing(0);
                     },
                     Screen::Home, {}});
    shots.push_back({"47-result-damaged-film", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend& fb, ImportReport& r) { DropDamagedFilm(fb, r); };
                         b.Queue(s);
                         ui.OfferPaths({"/media/US Windows CD"});
                     },
                     Screen::Result, {}});
    // No intro film at all: Skip the intro films is on and locked, and says why.
    shots.push_back({"47-settings-no-intro-films", metric::kStartWidth, metric::kStartHeight,
                     [allBut](FakeBackend& b) { b.Fill(assets::kEditionUsPc, allBut("")); },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         frames(1);
                         Check(ui.IntroUnavailable(), "no intro films: Skip intro is forced on");
                         ui.ShowSettings(true);
                     },
                     Screen::Home, {}});

    shots.push_back({"18-play-wide", 1100, 760, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ShowScreen(LauncherUi::Screen::Play);
                     },
                     Screen::Play, {}});
    // After Play (launcher/ui/starting.cpp): the Play screen dimmed under the Starting box, with the bar at 42% of the
    // last start's total, and with no total yet (the bar moves without a number).
    shots.push_back({"16-starting-eur-42-percent", metric::kStartWidth, metric::kStartHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ShowScreen(LauncherUi::Screen::Play);
                         ui.BeginStarting(assets::kEditionEur);
                         ui.SetStartingProgress(0.42f);
                     },
                     Screen::Starting, {}});
    shots.push_back({"17-starting-indeterminate", metric::kStartWidth, metric::kStartHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.ShowScreen(LauncherUi::Screen::Play);
                         ui.BeginStarting(assets::kEditionEur);
                         ui.SetStartingProgress(-1.0f);
                     },
                     Screen::Starting, {}});

    // Edited .sam files (tpw-port #94): the Customized settings badge on both homes, its box, in the smallest window too.
    auto editUs = [](FakeBackend& b) {
        FillEverything(b);
        EditUsSettings(b);
    };
    shots.push_back({"31-home-all-confirmed-customized", metric::kStartWidth, metric::kStartHeight, editUs, nullptr,
                     Screen::Home, {}});
    shots.push_back({"32-customized-settings-box", metric::kStartWidth, metric::kStartHeight, editUs,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) { ui.ShowEdited(0); },
                     Screen::Home, {}});
    shots.push_back({"33-customized-settings-box-smallest", metric::kMinWidth, metric::kMinHeight, editUs,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) { ui.ShowEdited(0); },
                     Screen::Home, {}});
    shots.push_back({"34-home-customized-small-tiles", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         PartialUsEur(b);
                         EditUsSettings(b);
                     },
                     nullptr, Screen::Home, {}});
    shots.push_back({"35-home-customized-smallest", metric::kMinWidth, metric::kMinHeight,
                     [](FakeBackend& b) {
                         PartialUsEur(b);
                         EditUsSettings(b);
                         b.edited[assets::kEditionEur] = {{"data/med.sam", "/x/data/med.sam", true, 0}};
                     },
                     nullptr, Screen::Home, {}});

    // Some of the discs: each playable edition's small tile has its own Play, in the smallest window, with the Customized
    // settings badge, with Mods in the header, under the update banner and in a large window.
    auto usMac = [](FakeBackend& b) { b.FillAll(assets::kEditionUs); };
    auto eurMac = [](FakeBackend& b) { b.FillAll(assets::kEditionEur); };
    auto usWin = [](FakeBackend& b) { b.FillAll(assets::kEditionUsPc); };
    auto eurWin = [](FakeBackend& b) { b.FillAll(assets::kEditionEurPc); };
    auto bothMods = [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
        ui.SetMods({EnableStrikes(), StaffCrossBridges()});
    };
    shots.push_back({"40-tile-play-us", metric::kStartWidth, metric::kStartHeight, usMac, nullptr, Screen::Home, {}});
    shots.push_back({"40-tile-play-eur", metric::kStartWidth, metric::kStartHeight, eurMac, nullptr, Screen::Home, {}});
    shots.push_back({"40-tile-play-us-pc", metric::kStartWidth, metric::kStartHeight, usWin, nullptr, Screen::Home, {}});
    shots.push_back({"40-tile-play-eur-pc", metric::kStartWidth, metric::kStartHeight, eurWin, nullptr, Screen::Home, {}});
    shots.push_back({"41-tile-play-both-smallest", metric::kMinWidth, metric::kMinHeight, FillWindows, nullptr, Screen::Home, {}});
    shots.push_back({"41-tile-play-mods", metric::kStartWidth, metric::kStartHeight, PartialUsEur, bothMods, Screen::Home, {}});
    shots.push_back({"41-tile-play-mods-smallest", metric::kMinWidth, metric::kMinHeight, FillWindows, bothMods,
                     Screen::Home, {}});
    shots.push_back({"42-tile-play-customized-smallest", metric::kMinWidth, metric::kMinHeight,
                     [](FakeBackend& b) {
                         b.FillAll(assets::kEditionUs);
                         b.FillAll(assets::kEditionEur);
                         EditUsSettings(b);
                         b.edited[assets::kEditionEur] = {{"data/med.sam", "/x/data/med.sam", true, 0}};
                     },
                     bothMods, Screen::Home, {}});
    shots.push_back({"42-tile-play-banner-smallest", metric::kMinWidth, metric::kMinHeight, PartialUsEur, bothMods,
                     Screen::Home, "found"});
    shots.push_back({"42-tile-play-banner-customized", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         PartialUsEur(b);
                         EditUsSettings(b);
                     },
                     bothMods, Screen::Home, "found"});
    shots.push_back({"44-tile-play-hover-smallest", metric::kMinWidth, metric::kMinHeight, FillWindows,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         const Rect r = ui.TilePlayRect(1);
                         ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
                     },
                     Screen::Home, {}});
    shots.push_back({"44-tile-play-drag-over", metric::kStartWidth, metric::kStartHeight, usMac,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         const Rect t = ui.TileRect(0);
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, t.CentreX(), t.CentreY()));
                     },
                     Screen::Home, {}});
    shots.push_back({"43-tile-play-large", 1600, 1000, FillWindows, bothMods, Screen::Home, {}});
    shots.push_back({"43-tile-play-gold-and-one", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         b.FillAll(assets::kEditionEur);
                         b.FillAll(assets::kEditionGold);
                     },
                     nullptr, Screen::Home, {}});

    // Every edition confirmed: two large tiles with their Gold badges and Play buttons, no drop field.
    shots.push_back({"12-home-all-confirmed", metric::kStartWidth, metric::kStartHeight, FillEverything, nullptr,
                     Screen::Home, {}});

    shots.push_back({"13-home-all-confirmed-drag-over", metric::kStartWidth, metric::kStartHeight, FillEverything,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         Rect t = ui.TileRect(1);
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, t.CentreX(), t.CentreY()));
                     },
                     Screen::Home, {}});

    // A drag over the window, in the smallest window: the drop-field home and the all-confirmed home with the pointer
    // over a tile, and the Game data box open. The whole window takes the drop, whatever is under the pointer.
    const auto dragOverTile = [](int index) {
        return [index](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
            const Rect t = ui.TileRect(index);
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, t.CentreX(), t.CentreY()));
        };
    };
    shots.push_back({"46-drag-over-tile-smallest", metric::kMinWidth, metric::kMinHeight, nullptr, dragOverTile(1),
                     Screen::Home, {}});
    shots.push_back({"46-all-confirmed-drag-over-smallest", metric::kMinWidth, metric::kMinHeight, FillEverything,
                     dragOverTile(1), Screen::Home, {}});
    shots.push_back({"46-game-data-drag-over", metric::kStartWidth, metric::kStartHeight, nullptr,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.ShowGameData(true);
                         frames(1);
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
                         ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, 400, 300));
                     },
                     Screen::Home, {}});

    // Settings taller than the window:scrolled to its end with the wheel (the pointer in the box's left margin), and
    // in the smallest window at its top, the last row cut off under the bar.
    shots.push_back({"20-settings-scrolled-down", metric::kStartWidth, metric::kStartHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.ShowSettings(true);
                         frames(1);
                         ui.HandleEvent(MotionEvent(90, metric::kStartHeight * 0.5f));
                         ui.HandleEvent(WheelEvent(-10));
                     },
                     Screen::Home, {}});
    shots.push_back({"21-settings-smallest", metric::kMinWidth, metric::kMinHeight, PartialUsEur,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) { ui.ShowSettings(true); },
                     Screen::Home, {}});

    // The Game options section, at the window's start size and in the smallest window, scrolled to it and to its player's rows.
    static const GameOptionsFolder shotFolder("shots");
    shotFolder.AddPlayer(0, "1Ann");
    shotFolder.AddPlayer(1, "1Ann");
    for (const auto& [name, w, h, past] : std::vector<std::tuple<std::string, float, float, GameOption>>{
             {"36-settings-game-options", metric::kStartWidth, metric::kStartHeight, GameOption::Resolution},
             {"36-settings-game-options-rendering", metric::kStartWidth, metric::kStartHeight, GameOption::MusicVolume},
             {"37-settings-game-options-player", metric::kStartWidth, metric::kStartHeight, GameOption::Scroll},
             {"38-settings-game-options-smallest", metric::kMinWidth, metric::kMinHeight, GameOption::Resolution},
             {"39-settings-game-options-player-smallest", metric::kMinWidth, metric::kMinHeight, GameOption::Scroll}}) {
        const float high = h;
        const GameOption option = past;
        const float wide = w;
        shots.push_back({name, static_cast<int>(wide), static_cast<int>(high), PartialUsEur,
                         [high, option](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                             ui.SetGameSettings(shotFolder.source);
                             ui.ShowSettings(true);
                             frames(2);
                             ui.HandleEvent(MotionEvent(90, high * 0.5f));
                             for (int notch = 0; notch < 80 && ui.GameOptionRect(option).Bottom() > high * 0.9f; ++notch) {
                                 ui.HandleEvent(WheelEvent(-1));
                                 frames(1);
                             }
                         },
                         Screen::Home, {}});
    }

    // The Graphics section's Draw distance row (launcher_ui.h kDrawDistanceKey), scrolled into view, at the window's start
    // size and in the smallest window.
    for (const auto& [name, w, h] : std::vector<std::tuple<std::string, float, float>>{
             {"40-settings-draw-distance", metric::kStartWidth, metric::kStartHeight},
             {"40-settings-draw-distance-smallest", metric::kMinWidth, metric::kMinHeight}}) {
        const float high = h, wide = w;
        shots.push_back({name, static_cast<int>(wide), static_cast<int>(high), PartialUsEur,
                         [high, wide](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                             ui.ShowSettings(true);
                             frames(1);
                             ui.HandleEvent(MotionEvent(wide * 0.5f, high * 0.5f));
                             for (int notch = 0; notch < 80 &&
                                                 (ui.DrawDistanceRect().w == 0 || ui.DrawDistanceRect().Bottom() > high * 0.6f);
                                  ++notch) {
                                 ui.HandleEvent(WheelEvent(-1));
                                 frames(1);
                             }
                         },
                         Screen::Home, {}});
    }

    for (const bool unofficial : {false, true}) {
        shots.push_back({unofficial ? "81-language-unofficial-unlocked" : "80-language-official-unlocked",
                         metric::kMinWidth, metric::kMinHeight, FillEverything,
                         [unofficial](LauncherUi& ui, FakeBackend& backend, const std::function<void(int)>& frames) {
                             FakeBackend::Script script;
                             script.finish = [unofficial](FakeBackend& b, ImportReport& report) {
                                 auto language = Language(unofficial ? "Russian" : "French");
                                 language.unofficial = unofficial;
                                 language.description = unofficial ? "Russian (unofficial translation, 2000)" : "";
                                 language.changes = "text, fonts, speech";
                                 b.languages = {language};
                                 report.languages = b.languages;
                                 // as the importer says it: the translation's line (unofficial_language.h), or a
                                 // language disc's files
                                 report.written = unofficial ? 350 : 64;
                                 if (unofficial)
                                     report.translations = {
                                         "Russian (unofficial translation, 2000) added: text, fonts, speech"};
                             };
                             backend.Queue(std::move(script));
                             ui.OfferPaths({"synthetic-language.zip"});
                             frames(2);
                         }, Screen::Result, {}});
    }

    // The Language section (launcher_ui.h LanguageKey) with the European edition's list open, on the five-language disc's
    // data: scrolled until the rows are in view, the list below its field.
    shots.push_back({"28-settings-language-open", metric::kStartWidth, metric::kStartHeight, FiveLanguages,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.ShowSettings(true);
                         frames(1);
                         ui.HandleEvent(MotionEvent(90, metric::kStartHeight * 0.5f));
                         for (int notch = 0; notch < 40 && ui.LanguageRect(1).y > metric::kStartHeight * 0.3f; ++notch) {
                             ui.HandleEvent(WheelEvent(-1));
                             frames(1);
                         }
                         ui.ShowLanguageList(1);
                         frames(1);
                         const Rect row = ui.LanguageListRow(1);
                         ui.HandleEvent(MotionEvent(row.CentreX(), row.CentreY()));   // the pointer over Francais
                     },
                     Screen::Home, {}});
    // The same with the languages of several discs, French kept: the partial ones say what is in English.
    shots.push_back({"29-settings-language-many", metric::kStartWidth, metric::kStartHeight, MixedLanguagesKept,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.ShowSettings(true);
                         frames(1);
                         ui.HandleEvent(MotionEvent(90, metric::kStartHeight * 0.5f));
                         for (int notch = 0; notch < 40 && ui.LanguageRect(1).y > metric::kStartHeight * 0.2f; ++notch) {
                             ui.HandleEvent(WheelEvent(-1));
                             frames(1);
                         }
                         ui.ShowLanguageList(1);
                         frames(1);
                         const Rect row = ui.LanguageListRow(5);
                         ui.HandleEvent(MotionEvent(row.CentreX(), row.CentreY()));   // the pointer over Nederlands
                     },
                     Screen::Home, {}});
    // The US list in the smallest window, its kept Japanese gone from the data folder.
    shots.push_back({"30-settings-language-us-smallest", metric::kMinWidth, metric::kMinHeight, MixedLanguagesKept,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.ShowSettings(true);
                         frames(1);
                         ui.HandleEvent(MotionEvent(90, metric::kMinHeight * 0.5f));
                         for (int notch = 0; notch < 40 && ui.LanguageRect(0).y > metric::kMinHeight * 0.2f; ++notch) {
                             ui.HandleEvent(WheelEvent(-1));
                             frames(1);
                         }
                         ui.ShowLanguageList(0);
                         frames(1);
                         const Rect row = ui.LanguageListRow(6);
                         ui.HandleEvent(MotionEvent(row.CentreX(), row.CentreY()));   // the pointer over Korean
                     },
                     Screen::Home, {}});

    // The Mods box (SetMods) with Enable strikes off and on, the home saying "1 mod on", and the box in the smallest
    // window with a second mod that conflicts with it.
    shots.push_back({"31-mods-off", metric::kStartWidth, metric::kStartHeight, FillEverything,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({EnableStrikes()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});
    shots.push_back({"32-mods-on", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("enable-strikes")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({EnableStrikes()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});
    shots.push_back({"33-home-one-mod-on", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("enable-strikes")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) { ui.SetMods({EnableStrikes()}); },
                     Screen::Home, {}});
    shots.push_back({"34-mods-smallest", metric::kMinWidth, metric::kMinHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("enable-strikes")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({EnableStrikes(), NoStrikes()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});
    // The box with both of tpw-mods' mods on.
    shots.push_back({"35-mods-two-on", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("enable-strikes")] = "1";
                         b.settings[ModKey("staff-cross-bridges")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({EnableStrikes(), StaffCrossBridges()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});

    // The box with a locked content mod (its launcher.ini key on, kept for when it unlocks) under a mod that is on.
    shots.push_back({"36-mods-locked", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("enable-strikes")] = "1";
                         b.settings[ModKey("ps1-rides")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({EnableStrikes(), Ps1Rides()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});
    // Both content mods: the Theme Park Inc one locked under the converted PlayStation one, then both unlocked and on.
    shots.push_back({"37-mods-tpi-locked", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("ps1-rides")] = "1";
                         b.settings[ModKey("tpi-worlds")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({Ps1RidesConverted(), TpiWorlds()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});
    shots.push_back({"38-mods-tpi-unlocked", metric::kStartWidth, metric::kStartHeight,
                     [](FakeBackend& b) {
                         FillEverything(b);
                         b.settings[ModKey("ps1-rides")] = "1";
                         b.settings[ModKey("tpi-worlds")] = "1";
                     },
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>&) {
                         ui.SetMods({Ps1RidesConverted(), TpiWorldsConverted()});
                         ui.ShowMods(true);
                     },
                     Screen::Home, {}});

    // Every mod of tpw-mods in its group (the maintainer, 2026-11-18): Bonus Content, then Gameplay, each row its name and one line,
    // with Enable strikes on and the content mods locked; then with one row opened (its whole text and details), with the
    // locked PS2 row opened, in the smallest window, and with an outside mod that names no category (in Gameplay).
    const auto allModsOn = [](FakeBackend& b) {
        FillEverything(b);
        b.settings[ModKey("enable-strikes")] = "1";
    };
    const auto openRows = [](std::vector<ModRow> mods, std::vector<size_t> open) {
        return [mods, open](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
            ui.SetMods(mods);
            ui.ShowMods(true);
            frames(1);
            for (size_t index : open) ClickAt(ui, ui.ModOpenRect(index), frames);
            ui.HandleEvent(MotionEvent(4, 4));   // the pointer off the rows
        };
    };
    shots.push_back({"45-mods-groups", metric::kStartWidth, metric::kStartHeight, allModsOn, openRows(AllMods(), {}),
                     Screen::Home, {}});
    shots.push_back({"45-mods-one-open", metric::kStartWidth, metric::kStartHeight, allModsOn, openRows(AllMods(), {4}),
                     Screen::Home, {}});
    shots.push_back({"45-mods-ps2-locked-open", metric::kStartWidth, metric::kStartHeight, allModsOn,
                     openRows({Ps1RidesConverted(), Ps2Characters(), EnableStrikes()}, {1}), Screen::Home, {}});
    shots.push_back({"45-mods-groups-smallest", metric::kMinWidth, metric::kMinHeight, allModsOn, openRows(AllMods(), {}),
                     Screen::Home, {}});
    shots.push_back({"45-mods-one-open-smallest", metric::kMinWidth, metric::kMinHeight, allModsOn,
                     openRows(AllMods(), {2}), Screen::Home, {}});
    shots.push_back({"45-mods-no-category", metric::kStartWidth, metric::kStartHeight, allModsOn,
                     openRows({EnableStrikes(), NoStrikes(), SecondActs()}, {}), Screen::Home, {}});

    // What a mod does to saved parks: the question before a mod that parks will need goes on or off, and before one that
    // changes them for good goes on; and the line of each level in an opened row. In both sizes of the window.
    const std::vector<ModRow> levels = {Ps1RidesConverted(), Ps2Characters(), EnableStrikes(), NewCapacities()};
    const auto pressSwitch = [levels](size_t index) {
        return [levels, index](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
            ui.SetMods(levels);
            ui.ShowMods(true);
            frames(1);
            ClickAt(ui, ui.ModSwitchRect(index), frames);
            ui.HandleEvent(MotionEvent(4, 4));
            frames(20);
        };
    };
    const auto ridesOn = [](FakeBackend& b) {
        FillEverything(b);
        b.settings[ModKey("ps1-rides")] = "1";
    };
    for (const bool smallest : {false, true}) {
        const int w = static_cast<int>(smallest ? metric::kMinWidth : metric::kStartWidth);
        const int h = static_cast<int>(smallest ? metric::kMinHeight : metric::kStartHeight);
        const std::string end = smallest ? "-smallest" : "";
        shots.push_back({"46-mods-ask-on" + end, w, h, FillEverything, pressSwitch(0), Screen::Home, {}});
        shots.push_back({"46-mods-ask-off" + end, w, h, ridesOn, pressSwitch(0), Screen::Home, {}});
        shots.push_back({"46-mods-ask-permanent" + end, w, h, FillEverything, pressSwitch(3), Screen::Home, {}});
        const char* names[] = {"needs-mod", "none", "values", "permanent"};
        for (size_t i = 0; i < 4; ++i)
            shots.push_back({std::string("46-mods-level-") + names[i] + end, w, h, FillEverything, openRows({levels[i]}, {0}),
                             Screen::Home, {}});
        // and the offer for a park the game did not open for its mods
        const auto held = [&](const char* name, const std::string& note, const std::vector<ModRow>& mods) {
            shots.push_back({std::string("46-held-park-") + name + end, w, h,
                             [note](FakeBackend& b) {
                                 FillEverything(b);
                                 b.settings[launcher::kHeldParkKey] = note;
                             },
                             [mods](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                                 ui.SetMods(mods);
                                 frames(20);
                             },
                             Screen::Home, {}});
        };
        held("one", "ps1-rides;;0;0", {Ps1RidesConverted()});
        held("two", "ps1-rides|tpi-worlds;;2;0", {Ps1RidesConverted(), TpiWorldsConverted()});
        held("cannot", "ps1-rides|tpi-worlds;Luxury spas;2;1", {Ps1Rides(), TpiWorldsConverted()});
    }

    // The update banner under the title (updater.h), in the smallest window: on the home with the drop field (whose
    // icon makes room for it) and on the all-confirmed one.
    shots.push_back({"22-update-found-smallest", metric::kMinWidth, metric::kMinHeight, nullptr, nullptr, Screen::Home,
                     "found"});
    shots.push_back({"23-update-found-ready-smallest", metric::kMinWidth, metric::kMinHeight, FillEverything, nullptr,
                     Screen::Home, "found"});
    shots.push_back({"24-update-offline", metric::kStartWidth, metric::kStartHeight, FillEverything, nullptr,
                     Screen::Home, "offline"});
    shots.push_back({"25-update-staging-smallest", metric::kMinWidth, metric::kMinHeight, nullptr, nullptr,
                     Screen::Home, "staging"});
    shots.push_back({"26-update-staged", metric::kStartWidth, metric::kStartHeight, FillEverything, nullptr,
                     Screen::Home, "staged"});
    shots.push_back({"27-update-failed-smallest", metric::kMinWidth, metric::kMinHeight, FillEverything, nullptr,
                     Screen::Home, "failed"});
    // The Flatpak's Update button pressed: how to update it, by the themepark command and without it.
    const auto pressUpdate = [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
        ClickAt(ui, ui.UpdateButtonRect(), frames);
    };
    shots.push_back({"28-update-flatpak-command-smallest", metric::kMinWidth, metric::kMinHeight, FillEverything,
                     pressUpdate, Screen::Home, "found", false, {"io.github.ThemeParkWorldDecomp.Launcher", true}});
    shots.push_back({"28-update-flatpak-by-hand-smallest", metric::kMinWidth, metric::kMinHeight, FillEverything,
                     pressUpdate, Screen::Home, "found", false, {"io.github.ThemeParkWorldDecomp.Launcher", false}});

    // The Settings box's Online server field (launcher_ui.h kOnlineServerKey) at the box's end: empty, the automatic
    // address greyed in it; and a value that is not a host being typed, with the line saying why it is not used.
    auto onlineServer = [](const std::string& typed) {
        return [typed](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
            ui.ShowSettings(true);
            frames(1);
            ui.HandleEvent(MotionEvent(90, metric::kStartHeight * 0.5f));
            ui.HandleEvent(WheelEvent(-40));
            frames(1);
            if (typed.empty()) return;
            const Rect r = ui.OnlineServerRect();
            ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
            frames(1);
            ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
            frames(1);
            ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
            frames(1);
            SDL_Event text{};
            text.type = SDL_EVENT_TEXT_INPUT;
            text.text.text = typed.c_str();
            ui.HandleEvent(text);
        };
    };
    shots.push_back({"31-settings-online-server", metric::kStartWidth, metric::kStartHeight, FillEverything,
                     onlineServer(""), Screen::Home, {}});
    shots.push_back({"32-settings-online-server-typed", metric::kStartWidth, metric::kStartHeight, FillEverything,
                     onlineServer("192.0.2.7:7598"), Screen::Home, {}});

    // The Game data box: a fresh download (locked), everything (unlocked), and a mix; the drop-field home's button.
    const auto gameData = [](std::vector<ModRow> mods) {
        return [mods](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
            ui.SetMods(mods);
            ui.ShowGameData(true);
            frames(1);
        };
    };
    const auto everything = [](FakeBackend& b) {
        FillEverything(b);
        FillWindows(b);
        b.languages = {Language("English"), Language("American"), Language("French"), Language("German"),
                       Language("Danish"), Language("Swedish")};
    };
    const auto mixed = [](FakeBackend& b) {
        PartialUsEur(b);
        b.FillAll(assets::kEditionUsPc);
        b.languages = MixedLanguages();
    };
    shots.push_back({"60-gamedata-locked", metric::kStartWidth, metric::kStartHeight, nullptr,
                     gameData({EnableStrikes(), Ps1Rides(), TpiWorlds()}), Screen::Home, {}});
    shots.push_back({"61-gamedata-unlocked", metric::kStartWidth, metric::kStartHeight, everything,
                     gameData({EnableStrikes(), Ps1RidesConverted(), TpiWorldsConverted()}), Screen::Home, {}});
    shots.push_back({"62-gamedata-mixed", metric::kStartWidth, metric::kStartHeight, mixed,
                     gameData({EnableStrikes(), Ps1Rides(), TpiWorlds()}), Screen::Home, {}});
    shots.push_back({"63-gamedata-unlocked-smallest", metric::kMinWidth, metric::kMinHeight, everything,
                     gameData({EnableStrikes(), Ps1RidesConverted(), TpiWorldsConverted()}), Screen::Home, {}});
    // The Theme Park Inc worlds alone unlocked (the PlayStation disc not dropped yet), and the home's notice while they
    // were converted by an older version and the launcher could not convert them again (launcher/tpi_refresh.h).
    shots.push_back({"67-gamedata-tpi-unlocked", metric::kStartWidth, metric::kStartHeight, everything,
                     gameData({EnableStrikes(), Ps1Rides(), TpiWorldsConverted()}), Screen::Home, {}});
    shots.push_back({"68-home-tpi-stale-notice", metric::kStartWidth, metric::kStartHeight, everything,
                     [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
                         ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsStale()});
                         frames(1);
                     },
                     Screen::Home, {}});
    // The result screen after a Theme Park Inc disc drop: the converter's own lines, and nothing about the editions.
    shots.push_back({"69-result-tpi-ready", metric::kStartWidth, metric::kStartHeight, everything,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend&, ImportReport& r) {
                             r.themeParkIncConverted = true;
                             r.themeParkInc.push_back("SimCoaster AKA Theme Park Inc: 3 worlds converted from the European disc.");
                             r.themeParkInc.push_back("Arabian Nights, Polar Zone and Land of Invention are in the Mods box.");
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/Theme Park Inc"});
                     },
                     Screen::Result, {}});
    // The result screen after a PS2 disc drop (the PS2 Guest Models mod): the converter's line, and nothing about the
    // editions.
    shots.push_back({"80-result-ps2-ready", metric::kStartWidth, metric::kStartHeight, everything,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend&, ImportReport& r) {
                             r.playStation2Converted = true;
                             r.playStation2.push_back("PS2 Guest Models: 24 characters converted from the US PlayStation 2 "
                                                      "disc (SLUS_200.99).");
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/Theme Park Roller Coaster (USA).cue"});
                     },
                     Screen::Result, {}});
    // The result screen after a SimCoaster Bonus Disk drop on an imported SimCoaster: what it added and what it kept.
    shots.push_back({"81-result-tpi-bonus-disk", metric::kStartWidth, metric::kStartHeight, everything,
                     [](LauncherUi& ui, FakeBackend& b, const std::function<void(int)>&) {
                         FakeBackend::Script s;
                         s.finish = [](FakeBackend&, ImportReport& r) {
                             r.themeParkIncAddOnAdded = true;
                             r.themeParkIncAddOn.push_back(
                                 "SimCoaster Bonus Disk: added Depth Charge (Polar Zone) and Wilbur's Wind Rush (Land "
                                 "of Invention); its 35 ready-made coasters are kept but cannot be built (Theme Park "
                                 "World has no ready-made coasters).");
                         };
                         b.Queue(s);
                         ui.OfferPaths({"/media/SimCoaster - Bonus Disk (USA).iso"});
                     },
                     Screen::Result, {}});
    shots.push_back({"64-home-header-smallest-update", metric::kMinWidth, metric::kMinHeight, nullptr, nullptr,
                     Screen::Home, "found"});
    // A wide window: the same three buttons in the header, on both homes.
    shots.push_back({"65-home-header-wide", 1600, 1000, PartialUsEur, nullptr, Screen::Home, {}});
    shots.push_back({"66-ready-header-wide", 1600, 1000, FillEverything, nullptr, Screen::Home, {}});

    // The 0.5.7 layout (the maintainer, 2026-11-16): the three header buttons with the Mods diamond at zero mods, the yellow
    // "2 mods on" otherwise, at the start size, the smallest and a large one; the About / Game Data box; its Licenses.
    const auto twoMods = [](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
        ui.SetMods({EnableStrikes(), StaffCrossBridges()});
        frames(1);
    };
    const auto bothOn = [](FakeBackend& b) {
        FillEverything(b);
        b.settings[ModKey("enable-strikes")] = "1";
        b.settings[ModKey("staff-cross-bridges")] = "1";
    };
    shots.push_back({"70-home-mods-diamond", metric::kStartWidth, metric::kStartHeight, FillEverything, twoMods,
                     Screen::Home, {}});
    shots.push_back({"71-home-two-mods-on", metric::kStartWidth, metric::kStartHeight, bothOn, twoMods, Screen::Home, {}});
    shots.push_back({"72-home-mods-diamond-smallest", metric::kMinWidth, metric::kMinHeight, FillEverything, twoMods,
                     Screen::Home, {}});
    shots.push_back({"73-home-mods-diamond-large", 1600, 1000, FillEverything, twoMods, Screen::Home, {}});
    shots.push_back({"74-home-empty-mods-diamond", metric::kStartWidth, metric::kStartHeight, nullptr, twoMods,
                     Screen::Home, {}});
    const auto aboutBox = [](bool licenses) {
        return [licenses](LauncherUi& ui, FakeBackend&, const std::function<void(int)>& frames) {
            ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsConverted()});
            ui.SetLogsFolder("/Users/player/Library/Application Support/STP-TPW Launcher/logs");
            ui.SetExportLogs(&FakeExportLogs);
            ui.ShowAbout(true);
            if (licenses) ui.ShowLicenses(true);
            frames(1);
        };
    };
    shots.push_back({"75-about-gamedata", metric::kStartWidth, metric::kStartHeight, everything, aboutBox(false),
                     Screen::Home, {}});
    shots.push_back({"76-about-gamedata-smallest", metric::kMinWidth, metric::kMinHeight, everything, aboutBox(false),
                     Screen::Home, {}});
    shots.push_back({"77-about-gamedata-locked", metric::kStartWidth, metric::kStartHeight, nullptr, aboutBox(false),
                     Screen::Home, {}});
    shots.push_back({"78-licenses", metric::kStartWidth, metric::kStartHeight, everything, aboutBox(true), Screen::Home, {}});
    shots.push_back({"79-licenses-smallest", metric::kMinWidth, metric::kMinHeight, everything, aboutBox(true),
                     Screen::Home, {}});
    return shots;
}

// ---- checks that need no pictures

// The Windows editions' wording: the tile a slot shows, the disc names, what a game from the Windows disc lacks, and the
// US first release's result.
void CheckWindowsTexts() {
    CheckEq(EditionTitle(assets::kEditionUsPc), "US edition", "EditionTitle us-pc");
    CheckEq(EditionTitle(assets::kEditionEurPc), "European edition", "EditionTitle eur-pc");
    CheckEq(EditionGame(assets::kEditionUsPc), "Sim Theme Park, Windows disc", "EditionGame us-pc");
    CheckEq(EditionGame(assets::kEditionEurPc), "Theme Park World, Windows disc", "EditionGame eur-pc");
    Check(EditionIndex(assets::kEditionUsPc) == 0 && EditionIndex(assets::kEditionEurPc) == 1, "a Windows edition's tile");
    Check(StatusIndex(assets::kEditionUsPc) == 4 && StatusIndex(assets::kEditionEurPc) == 5, "a Windows edition's status");
    CheckEq(DiscName(assets::kEditionUsPc, assets::kSourcePcCd), "the US Windows CD", "DiscName us-pc");
    CheckEq(DiscName(assets::kEditionEurPc, assets::kSourcePcCd), assets::SourceDiscName(assets::kSourcePcCd),
            "DiscName eur-pc: the European PC CD");
    CheckEq(GoldKey(assets::kEditionUsPc), kGoldUsKey, "GoldKey us-pc");
    CheckEq(LanguageKey(assets::kEditionEurPc), kLanguageEurKey, "LanguageKey eur-pc");
    CheckEq(OwnLanguage(assets::kEditionUsPc), "American", "OwnLanguage us-pc");
    CheckEq(OwnLanguage(assets::kEditionEurPc), "English", "OwnLanguage eur-pc");
    const std::string note = "The Mac CD's 17 bonus rides, sideshows and features were never on the PC (the Gold CD has "
                             "them)";
    CheckEq(WindowsEditionNote(assets::kEditionUsPc), note, "WindowsEditionNote us-pc");
    CheckEq(WindowsEditionNote(assets::kEditionEurPc), note, "WindowsEditionNote eur-pc");
    CheckEq(WindowsEditionNote(assets::kEditionUs), "", "WindowsEditionNote: none for a Mac edition");

    // nothing yet: the Mac editions show, and each tile names the discs that unlock it
    FakeBackend b;
    EditionStatus all[6];
    b.AllStatuses(all);
    Check(SlotStatus(all, 0).edition == assets::kEditionUs && SlotStatus(all, 1).edition == assets::kEditionEur &&
              SlotStatus(all, 2).edition == assets::kEditionGold,
          "SlotStatus: nothing yet shows the Mac editions");
    CheckEq(DescribeSlot(all, 0).detail, "Drag in the US Mac CD or the US Windows CD to unlock", "empty US tile");
    CheckEq(DescribeSlot(all, 1).detail, "Drag in the European PC CD to unlock", "empty European tile");
    CheckEq(DescribeSlot(all, 2).detail, DescribeTile(all[2]).detail, "empty Gold tile");

    // the Windows discs alone: their editions show, ready, with what they lack
    EditionStatus before[6];
    b.AllStatuses(before);
    ImportReport report;
    FillWindows(b);
    report.written = b.CountFiles(assets::kEditionUsPc) + b.CountFiles(assets::kEditionEurPc);
    b.AllStatuses(report.status);
    b.AllStatuses(all);
    const EditionStatus& us = SlotStatus(all, 0);
    Check(us.edition == assets::kEditionUsPc && us.unlocked, "SlotStatus: the US Windows edition shows when ready");
    Check(SlotStatus(all, 1).edition == assets::kEditionEurPc, "SlotStatus: the European Windows edition shows when ready");
    CheckEq(DescribeSlot(all, 0).state, "Ready to play (all needed files matched)", "US Windows tile state");
    CheckEq(DescribeSlot(all, 0).detail, Files(us.filesPresent) + " confirmed; no Mac bonus rides", "US Windows tile detail");
    ResultText r = DescribeResult(report, before);
    CheckEq(r.headline, "Ready to play (all needed files matched): the US edition (Windows disc) and the European edition "
                        "(Windows disc)",
            "Windows discs headline");
    Check(r.lines.back() == "Drop more discs any time.", "a result ends with: drop more discs any time");
    Check(r.good && r.lines.size() >= 2 && r.lines[0] == "US edition (Windows disc): ready to play (all needed files matched)" &&
              r.lines[1] == "European edition (Windows disc): ready to play (all needed files matched)",
          "Windows discs: a line a tile");

    // the Mac CD then: the Mac editions show again, and the European one is named alone
    b.AllStatuses(before);
    b.FillAll(assets::kEditionUs);
    b.FillAll(assets::kEditionEur);
    b.AllStatuses(report.status);
    b.AllStatuses(all);
    Check(SlotStatus(all, 0).edition == assets::kEditionUs && SlotStatus(all, 1).edition == assets::kEditionEur,
          "SlotStatus: a ready Mac edition goes first");
    CheckEq(DescribeResult(report, before).headline, "Ready to play (all needed files matched): the US edition and the European edition",
            "Mac CD after the Windows discs");
    // both editions dropped together: the Windows one is not named beside the Mac one of its tile
    for (int i = 0; i < 6; ++i) before[i] = EditionStatus();
    CheckEq(DescribeResult(report, before).headline, "Ready to play (all needed files matched): the US edition and the European edition",
            "Mac and Windows discs together");

    // partial: the one with more files shows, and its missing files name its own disc
    FakeBackend p;
    p.Fill(assets::kEditionUsPc, [](size_t i, const ManifestRecord&) { return i % 2 == 0; });
    p.AllStatuses(all);
    const EditionStatus& half = SlotStatus(all, 0);
    Check(half.edition == assets::kEditionUsPc && !half.unlocked, "SlotStatus: the edition with more files shows");
    Check(MissingText(half).find("the US Windows CD") != std::string::npos, "MissingText names the US Windows CD");
    Check(DescribeSlot(all, 0).detail == "Drag in the US Windows CD to unlock", "a partial US Windows tile");

    // the US first release
    FakeBackend f;
    f.AllStatuses(before);
    ImportReport first;
    DropFirstRelease(f, first);
    f.AllStatuses(first.status);
    const EditionStatus& usPc = first.status[StatusIndex(assets::kEditionUsPc)];
    Check(LooksLikeFirstRelease(first, before), "the first release is recognised");
    Check(!LooksLikeOlderPressing(first, before), "the first release is not an older European pressing");
    ResultText fr = DescribeResult(first, before);
    CheckEq(fr.headline, "Older than version 2.0, " + NeededCount(usPc) + " confirmed", "first release headline");
    Check(!fr.good && fr.lines.size() >= 3 &&
              fr.lines[1] == "To complete it, also drop EA's free 2.0 update, TPPatchTwoEUROAMER20000324a.exe. The "
                             "launcher reads it and never runs it.",
          "first release: drop EA's 2.0 update too");
    for (const std::string& line : fr.lines)
        Check(line.find("drop the US Windows CD") == std::string::npos && line.find("http") == std::string::npos,
              "first release: never the disc just dropped, and no link: " + line);
    for (const std::string& line : fr.lines)
        Check(line.find("of a different version") == std::string::npos, "first release: the versions are said once");
    std::printf("first release (scripted): %s\n", fr.headline.c_str());

    // a US Windows CD with one damaged film (Reddit, 2026-11-15): not the first release; an intro film is not needed to
    // play, so the edition is ready with a gap (orange), and the film is named, with the discs that have it
    FakeBackend d;
    d.AllStatuses(before);
    ImportReport film;
    DropDamagedFilm(d, film);
    d.AllStatuses(film.status);
    const EditionStatus& usFilm = film.status[StatusIndex(assets::kEditionUsPc)];
    Check(usFilm.unlocked && usFilm.filesPresent + 1 == usFilm.files, "a damaged film: the US Windows folder lacks one file");
    Check(EditionCardState(usFilm) == CardState::Orange && usFilm.introFilmsPresent + 1 == usFilm.introFilms &&
              usFilm.gaps.size() == 1 && usFilm.gaps[0].dest == "data/Movies/jug.tgq",
          "a damaged film: the card is orange, and its gap is the film");
    CheckEq(DescribeTile(usFilm).state, "Ready to play (files missing, minimal effect)", "a damaged film: the tile state");
    {
        // the same edition with only a repaired settings file for a gap, nothing missing (the maintainer, 2026-11-19)
        EditionStatus repaired = usFilm;
        repaired.gaps = {{"data/Data/Global.sam", "Damaged settings, repaired from the original game's", false}};
        repaired.repaired = 1;
        Check(EditionCardState(repaired) == CardState::Orange, "a repaired settings file: the card is orange");
        CheckEq(DescribeTile(repaired).state, "Ready to play (files repaired, minimal effect)",
                "a repaired settings file: the tile state");
        repaired.gaps.push_back(usFilm.gaps[0]);
        CheckEq(DescribeTile(repaired).state, "Ready to play (files missing, minimal effect)",
                "a repaired settings file and a missing film: the tile state");
    }
    CheckEq(DescribeTile(usFilm).detail, Files(usFilm.filesPresent) + " confirmed; 1 intro film missing, skipped; "
                                         "no Mac bonus rides. Drop more discs any time.", "a damaged film: the tile detail");
    Check(DamagedFilms(film) == std::vector<std::string>{"data/Movies/jug.tgq"}, "a damaged film is found");
    Check(!LooksLikeFirstRelease(film, before), "a damaged film is not the first release");
    Check(!LooksLikeOlderPressing(film, before), "a damaged film is not an older pressing");
    ResultText dr = DescribeResult(film, before);
    CheckEq(dr.headline, "Ready to play (files missing, minimal effect): the US edition (Windows disc)", "damaged film headline");
    const std::string filmLine = "1 intro film is damaged: jug.tgq. Play skips it. The others still play. To fix it: "
                                 "drop a good copy of either Windows CD, US or European.";
    Check(dr.good && !dr.lines.empty() && dr.lines[0] == filmLine, "damaged film: the file and the discs that have it");
    for (const std::string& line : dr.lines)
        Check(line.find("of a different version") == std::string::npos && line.find("1.0") == std::string::npos,
              "damaged film: said once, and no patch advice");
    std::printf("damaged film (scripted): %s\n", dr.headline.c_str());

    // the Gold CD in the same drop: Gold is confirmed, and the film is still named
    FakeBackend g;
    g.AllStatuses(before);
    ImportReport gold;
    DropDamagedFilm(g, gold);
    g.FillAll(assets::kEditionGold);
    g.AllStatuses(gold.status);
    ResultText gr = DescribeResult(gold, before);
    bool named = false;
    for (const std::string& line : gr.lines) named = named || line == filmLine;
    Check(gr.good && named, "damaged film with Gold: Gold is confirmed and the film is named");

    // then an older pressing of the European PC CD: its film completes the US edition, and the headline counts are the
    // European tile's
    d.AllStatuses(before);
    ImportReport older;
    DropOlderPressingAfterDamagedFilm(d, older);
    d.AllStatuses(older.status);
    Check(older.status[StatusIndex(assets::kEditionUsPc)].unlocked, "the European disc's film completes the US edition");
    const EditionStatus& eurTile = SlotStatus(older.status, 1);
    Check(eurTile.edition == assets::kEditionEurPc && !eurTile.unlocked, "the European tile shows its Windows edition");
    Check(LooksLikeOlderPressing(older, before), "the older pressing after a damaged film is recognised");
    ResultText orr = DescribeResult(older, before);
    CheckEq(orr.headline, "Older pressing, " + NeededCount(eurTile) + " confirmed",
            "older pressing headline: the European tile's counts");
    bool tile = false, newer = false;
    for (const std::string& line : orr.lines) {
        tile = tile || line == "US edition (Windows disc): ready to play (all needed files matched)";
        newer = newer || line == "A European PC CD from 2000 or later has every file in the version used.";
        Check(line != filmLine, "older pressing: the film is in place, so not named");
    }
    Check(tile && newer, "older pressing: the US tile is ready, and a 2000 European PC CD is named");
    std::printf("older pressing after a damaged film (scripted): %s\n", orr.headline.c_str());
}

void CheckTexts() {
    CheckEq(ContentModLockedText("ps1"), "Drop your own PlayStation disc on the launcher to unlock.",
            "content mod: how to unlock PlayStation rides");
    CheckEq(ContentModLockedText("tpi"), "Drop your SimCoaster AKA Theme Park Inc disc or its folder on the launcher to unlock.",
            "content mod: how to unlock the Theme Park Inc worlds");
    Check(ContentStaleNotice("ps1") == std::string(kPs1StaleNotice) && ContentStaleNotice("tpi") == std::string(kTpiStaleNotice),
          "content mod: each content's stale notice");
    {
        ImportReport tpi;
        EditionStatus before[6] = {};
        tpi.themeParkInc.push_back("SimCoaster AKA Theme Park Inc: 3 worlds converted from the European disc.");
        tpi.themeParkIncConverted = true;
        ResultText result = DescribeResult(tpi, before);
        CheckEq(result.headline, "SimCoaster AKA Theme Park Inc worlds ready", "TPI conversion headline");
        Check(result.good && result.lines.size() == 2 && result.lines.front() == tpi.themeParkInc.front(),
              "TPI conversion reports its own content without changing edition counts");
        tpi.themeParkIncConverted = false;
        result = DescribeResult(tpi, before);
        Check(!result.good && result.headline == "SimCoaster AKA Theme Park Inc disc recognised", "TPI recognised but not converted stays honest");
        // Both discs in one drop: the PlayStation headline first, both converters' lines.
        tpi.themeParkIncConverted = true;
        tpi.playStation.push_back("PlayStation rides: 7 rides and the Tower converted.");
        tpi.playStationConverted = true;
        result = DescribeResult(tpi, before);
        Check(result.headline == "PlayStation rides ready" && result.lines.size() == 3 &&
                  result.lines[1] == tpi.themeParkInc.front(),
              "both discs: the PlayStation headline, then both converters' lines");
    }
    {
        ImportReport ps1;
        EditionStatus before[6] = {};
        ps1.playStation.push_back("PlayStation rides: 7 rides and the Tower converted from the USA disc (SLUS_010.69).");
        ps1.playStationConverted = true;
        ResultText result = DescribeResult(ps1, before);
        CheckEq(result.headline, "PlayStation rides ready", "PS1 conversion headline");
        Check(result.good && result.lines.size() == 2 && result.lines.front() == ps1.playStation.front(),
              "PS1 conversion reports its own content without changing edition counts");
        ps1.playStationConverted = false;
        result = DescribeResult(ps1, before);
        Check(!result.good && result.headline == "PlayStation disc recognised", "PS1 without PC donors stays honest");
    }
    {
        ImportReport bonus;
        EditionStatus before[6] = {};
        bonus.themeParkIncAddOn.push_back("SimCoaster Bonus Disk: added Depth Charge (Polar Zone).");
        bonus.themeParkIncAddOnAdded = true;
        ResultText result = DescribeResult(bonus, before);
        CheckEq(result.headline, "SimCoaster Bonus Disk rides added", "Bonus Disk headline");
        Check(result.good && result.lines.size() == 2 && result.lines.front() == bonus.themeParkIncAddOn.front(),
              "Bonus Disk reports its own line without changing edition counts");
        Check(!bonus.ChangedNothing(), "a Bonus Disk that added rides changed something");
        bonus.themeParkIncAddOnAdded = false;
        bonus.themeParkIncAddOnAlready = true;
        result = DescribeResult(bonus, before);
        Check(result.good && result.headline == "Nothing new: the SimCoaster Bonus Disk is already added",
              "Bonus Disk added again: nothing new");
        bonus.themeParkIncAddOnAlready = false;
        bonus.themeParkIncAddOn.front() = "SimCoaster Bonus Disk recognised; import SimCoaster AKA Theme Park Inc first.";
        result = DescribeResult(bonus, before);
        Check(!result.good && result.headline == "SimCoaster Bonus Disk recognised" &&
                  result.lines.front() == bonus.themeParkIncAddOn.front(),
              "Bonus Disk without SimCoaster: refused, and the line says why");
        // With the game in the same drop: the copy's headline, then both lines.
        bonus.themeParkInc.push_back("SimCoaster AKA Theme Park Inc: 3 worlds converted from the US copy.");
        bonus.themeParkIncConverted = true;
        result = DescribeResult(bonus, before);
        Check(result.headline == "SimCoaster AKA Theme Park Inc worlds ready" && result.lines.size() == 3 &&
                  result.lines[1] == bonus.themeParkIncAddOn.front(),
              "Bonus Disk with the game: the game's headline, then both lines");
    }
    {
        CheckEq(ContentModLockedText("ps2"), "Drop your own PlayStation 2 disc on the launcher to unlock.",
                "content mod: how to unlock the PS2 Guest Models");
        ImportReport ps2;
        EditionStatus before[6] = {};
        ps2.playStation2.push_back("PS2 Guest Models: 24 characters converted from the US PlayStation 2 disc (SLUS_200.99).");
        ps2.playStation2Converted = true;
        ResultText result = DescribeResult(ps2, before);
        CheckEq(result.headline, "PS2 Guest Models ready", "PS2 conversion headline");
        Check(result.good && result.lines.size() == 2 && result.lines.front() == ps2.playStation2.front(),
              "PS2 conversion reports its own content without changing edition counts");
        ps2.playStation2Converted = false;
        result = DescribeResult(ps2, before);
        Check(!result.good && result.headline == "PlayStation 2 disc recognised", "PS2 recognised but not converted stays honest");
        // A refused PS2 disc is an error line under the damaged-drop headline.
        ImportReport refused;
        refused.errors.push_back("TPRC.bin: PlayStation 2 disc refused: DATA/DATA.WAD is missing");
        result = DescribeResult(refused, before);
        Check(!result.good && result.headline == "A file could not be read" && !result.lines.empty() &&
                  result.lines.front() == refused.errors.front(),
              "a refused PS2 disc names the file and the reason");
        // Merged rounds keep the PS2 lines (launcher_ui.cpp's merge).
        ImportReport both;
        both.playStation.push_back("PlayStation rides: 7 rides and the Tower converted.");
        both.playStationConverted = true;
        both.playStation2 = ps2.playStation2;
        both.playStation2Converted = true;
        result = DescribeResult(both, before);
        Check(result.headline == "PlayStation rides ready" && result.lines.size() == 3 &&
                  result.lines[1] == ps2.playStation2.front(),
              "PS1 and PS2 discs: the PlayStation headline, then both converters' lines");
    }
    CheckEq(FileUrl("/Users/a b/Library/Application Support/STP-TPW Launcher/logs"),
            "file:///Users/a%20b/Library/Application%20Support/STP-TPW%20Launcher/logs", "FileUrl: spaces");
    CheckEq(FileUrl("/Users/Ren\xC3\xA9" "e/logs#1", false), "file:///Users/Ren%C3%A9e/logs%231",
            "FileUrl: UTF-8 and '#'");
    CheckEq(FileUrl("/Users/a b/logs", false), "file:///Users/a%20b/logs", "FileUrl: Unix path");
    CheckEq(FileUrl("C:\\x", false), "file://C%3A%5Cx", "FileUrl: Unix rules encode ':' and '\\'");
    CheckEq(FileUrl("C:\\Users\\Dan\\AppData\\Roaming\\STP-TPW Launcher\\logs", true),
            "file:///C:/Users/Dan/AppData/Roaming/STP-TPW%20Launcher/logs", "FileUrl: Windows drive path");
    CheckEq(FileUrl("d:/Games/TPW\\logs#1", true), "file:///d:/Games/TPW/logs%231", "FileUrl: Windows mixed slashes");
    CheckEq(FileUrl("C:\\Users\\Ren\xC3\xA9" "e\\logs", true), "file:///C:/Users/Ren\xC3\xA9" "e/logs",
            "FileUrl: Windows keeps UTF-8");
    CheckEq(FileUrl("\\\\server\\share\\logs", true), "file://server/share/logs", "FileUrl: Windows UNC path");
    CheckEq(FormatCount(0), "0", "FormatCount 0");
    CheckEq(FormatCount(999), "999", "FormatCount 999");
    CheckEq(FormatCount(1683), "1,683", "FormatCount 1683");
    CheckEq(FormatCount(1234567), "1,234,567", "FormatCount 1234567");
    CheckEq(FormatBytes(512), "512 bytes", "FormatBytes 512");
    CheckEq(FormatBytes(1536), "1.5 KB", "FormatBytes 1536");
    CheckEq(FormatBytes(412ull << 20), "412 MB", "FormatBytes 412 MB");
    CheckEq(Files(1), "1 file", "Files 1");
    CheckEq(Files(12), "12 files", "Files 12");

    EditionStatus s;
    s.missingFiles[assets::kSourceMacCd] = 12;
    s.missing[assets::kSourceMacCd] = 14;
    CheckEq(MissingText(s), std::string("12 files still missing: they are on ") +
                                assets::SourceDiscName(assets::kSourceMacCd), "MissingText one disc");
    s.missingFiles[assets::kSourcePcCd] = 83;
    s.missing[assets::kSourcePcCd] = 83;
    CheckEq(MissingText(s), std::string("95 files still missing: 83 on ") + assets::SourceDiscName(assets::kSourcePcCd) +
                                " and 12 on " + assets::SourceDiscName(assets::kSourceMacCd),
            "MissingText two discs");
    CheckEq(DiscsNeeded(s), std::string(assets::SourceDiscName(assets::kSourcePcCd)) + " and " +
                                assets::SourceDiscName(assets::kSourceMacCd), "DiscsNeeded");

    // The tiles and the older pressing's headline, from the backend's own Status counts.
    FakeBackend b;
    EditionStatus empty = b.Status(assets::kEditionEur);
    Check(empty.required > 0 && empty.files > 0, "the manifest lists European files");
    TileText t = DescribeTile(empty);
    CheckEq(t.state, FormatCount(empty.needed) + " needed files to find", "empty tile state");
    CheckEq(t.detail, "Drag in " + DiscsNeeded(empty) + " to unlock", "empty tile detail");

    EditionStatus before[6];
    b.AllStatuses(before);
    ImportReport report;
    DropOlderPressing(b, report);
    b.AllStatuses(report.status);
    const EditionStatus& eur = report.status[1];
    Check(LooksLikeOlderPressing(report, before), "an older pressing is recognised");
    Check(!LooksLikeFirstRelease(report, before), "an older European pressing is not the US first release");
    ResultText r = DescribeResult(report, before);
    CheckEq(r.headline, "Older pressing, " + NeededCount(eur) + " confirmed",
            "older pressing headline");
    std::printf("older pressing (scripted): %s\n", r.headline.c_str());
    CheckEq(DescribeTile(eur).state, NeededCount(eur),
            "partial tile state");

    b.FillAll(assets::kEditionEur);
    EditionStatus full = b.Status(assets::kEditionEur);
    Check(full.unlocked, "a full European folder unlocks");
    CheckEq(DescribeTile(full).state, "Ready to play (all needed files matched)", "unlocked tile state");
    CheckEq(DescribeTile(full).detail, Files(full.filesPresent) + " confirmed", "unlocked tile detail");

    // a damaged container: the result names the file and the reason, and is not "nothing new"
    ImportReport damaged;
    damaged.errors.push_back("Mac CD.zip/damaged.dat: zip: checksum mismatch in damaged.dat");
    for (int i = 0; i < 6; ++i) damaged.status[i] = before[i];
    ResultText dr = DescribeResult(damaged, before);
    CheckEq(dr.headline, "A file could not be read", "damaged container headline");
    Check(!dr.good && !dr.lines.empty() && dr.lines.front() == damaged.errors.front(), "damaged container names the file and the reason");
    damaged.alreadyThere = 5;
    Check(DescribeResult(damaged, before).headline == "A file could not be read", "an error beats \"nothing new\"");
    damaged.errors.push_back("second.zip: zip: bad deflate data in x");
    ResultText two = DescribeResult(damaged, before);
    CheckEq(two.headline, "Some files could not be read", "several damaged containers headline");
    bool counted = false;
    for (const std::string& line : two.lines) counted = counted || line == "Problem 2 of 2: " + damaged.errors[1];
    Check(counted, "the second problem is shown with the count");

    CheckWindowsTexts();

    LogRow row;
    ImportProgress hashing;
    hashing.kind = ImportProgress::Kind::Hashing;
    Check(!DescribeProgress(hashing, row), "hashing events make no log row");
    ImportProgress written;
    written.kind = ImportProgress::Kind::Written;
    written.path = "eur/x";
    Check(DescribeProgress(written, row) && row.tone == LogRow::Good && row.path == "eur/x", "written log row");
}

// A press and a release on a button click it, once; a press off it does not.
void CheckButton(SDL_Renderer* renderer) {
    Canvas canvas(renderer);
    Text text(canvas);
    Check(text.Ok(), "fonts load: " + text.Error());
    Ui ui(canvas, text);
    Rect r{100, 100, 120, 40};
    auto frame = [&](Input in) {
        canvas.Begin(1);
        ui.Begin(kDt, in);
        bool clicked = ui.Button("b", r, "Button", ButtonKind::Go);
        ui.End();
        return clicked;
    };
    Input in;
    in.mouseX = 150;
    in.mouseY = 120;
    Check(!frame(in), "hover is no click");
    in.down = in.pressed = true;
    Check(!frame(in), "a press alone is no click");
    in.pressed = false;
    in.down = false;
    in.released = true;
    Check(frame(in), "press and release click");
    in.released = false;
    Check(!frame(in), "one click only");
    in.mouseX = 10;
    in.down = in.pressed = true;
    frame(in);
    in.mouseX = 150;
    in.down = in.pressed = false;
    in.released = true;
    Check(!frame(in), "a press elsewhere then a release on the button is no click");
    in.released = false;
    in.down = in.pressed = true;
    ui.SetInteractive(false);
    canvas.Begin(1);
    ui.Begin(kDt, in);
    ui.SetInteractive(false);
    Check(!ui.Button("b", r, "Button", ButtonKind::Go), "no click while an overlay covers it");
    ui.End();
}

// Drops: DROP_TEXT is ignored, a file drop starts an import with the dropped paths, a drop while one runs waits.
void CheckDrops(SDL_Renderer* renderer) {
    FakeBackend b;
    LauncherUi ui(renderer, b);
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    frames(1);
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_TEXT, 10, 10, "some text"));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
    frames(1);
    Check(b.Started().empty(), "dropped text starts nothing");
    Check(ui.CurrentScreen() == LauncherUi::Screen::Home, "dropped text stays home");

    FakeBackend::Script s;
    s.holdOpen = true;
    b.Queue(s);
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, 300, 200));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, 300, 200, "/a/one.iso"));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, 300, 200, "/a/two.zip"));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
    frames(1);
    Check(b.Started().size() == 1 && b.Started()[0] == std::vector<std::string>{"/a/one.iso", "/a/two.zip"},
          "a file drop starts one import with both paths");
    Check(ui.CurrentScreen() == LauncherUi::Screen::Checking, "a file drop shows the checking screen");

    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, 0, 0, "/a/three.dmg"));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
    frames(1);
    Check(b.Started().size() == 1, "a drop during an import waits");
    b.Queue(FakeBackend::Script());
    b.Release();
    frames(3);
    Check(b.Started().size() == 2 && b.Started()[1] == std::vector<std::string>{"/a/three.dmg"},
          "the waiting drop runs next");
    Check(ui.CurrentScreen() == LauncherUi::Screen::Result, "both done: the result");

    // Play reports the choice once.
    b.FillAll(assets::kEditionUs);
    ui.ShowScreen(LauncherUi::Screen::Play);
    frames(1);
    LaunchChoice choice;
    Check(!ui.TakePlay(choice), "no play before the button");
}

bool SameRect(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

// A drag over the window is one state for all of it (the maintainer, 2026-11-09): the card shows wherever the pointer is, no tile
// grows or lights up under it, and the card goes when the drag leaves the window and when the drop lands.
void CheckDropOverlay(SDL_Renderer* renderer) {
    const auto run = [&](const std::string& what, const std::function<void(FakeBackend&)>& fill, int width, int height,
                         int tiles) {
        FakeBackend b;
        if (fill) fill(b);
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, static_cast<float>(width), static_cast<float>(height), 1);
        };
        frames(1);
        Check(ui.DropOverlayRect().w == 0, what + ": no card before a drag");
        const Rect t = ui.TileRect(1);
        Check(t.w > 0, what + ": the European tile is shown");

        // The pointer alone over a tile grows it a little (so the check below would see a grown tile).
        ui.HandleEvent(MotionEvent(t.CentreX(), t.CentreY()));
        frames(60);
        Check(ui.TileDrawnRect(1).w > t.w, what + ": the pointer over a tile grows it");

        // A drag over that tile: the card, and every tile drawn where it is laid out.
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, t.CentreX(), t.CentreY()));
        frames(2);
        const Rect card = ui.DropOverlayRect();
        Check(card.w > 0 && card.h > 0, what + ": a drag over a tile shows the card");
        Check(card.x >= 0 && card.y >= 0 && card.Right() <= width && card.Bottom() <= height,
              what + ": the card is inside the window");
        frames(120);
        for (int i = 0; i < tiles; ++i)
            Check(SameRect(ui.TileDrawnRect(i), ui.TileRect(i)),
                  what + ": tile " + std::to_string(i) + " neither grows nor moves under a drag");
        Check(ui.DropOverlayRect().w > 0, what + ": the card stays while the drag does");
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, 5, 5));
        frames(2);
        Check(ui.DropOverlayRect().w > 0, what + ": the card stays in the window's corner");

        // It leaves the window (SDL sends DROP_COMPLETE with no file): the card goes at once, nothing is checked.
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
        frames(1);
        Check(ui.DropOverlayRect().w == 0, what + ": the card goes when the drag leaves");
        Check(b.Started().empty() && ui.CurrentScreen() == LauncherUi::Screen::Home,
              what + ": a drag that leaves checks nothing");

        // Dropped on the tile: the card goes, and the import has the file.
        b.Queue(FakeBackend::Script());
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, t.CentreX(), t.CentreY()));
        frames(2);
        Check(ui.DropOverlayRect().w > 0, what + ": a second drag shows the card again");
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, t.CentreX(), t.CentreY(), "/a/disc.iso"));
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
        frames(1);
        Check(ui.DropOverlayRect().w == 0, what + ": the card goes when the drop lands");
        Check(b.Started().size() == 1 && b.Started()[0] == std::vector<std::string>{"/a/disc.iso"},
              what + ": the drop on a tile is imported like any other");
    };
    run("drag, drop-field home", nullptr, metric::kStartWidth, metric::kStartHeight, 3);
    run("drag, drop-field home, smallest window", nullptr, metric::kMinWidth, metric::kMinHeight, 3);
    run("drag, all-confirmed home", FillEverything, metric::kStartWidth, metric::kStartHeight, 2);
    run("drag, all-confirmed home, smallest window", FillEverything, metric::kMinWidth, metric::kMinHeight, 2);

    // Over the Game data box: the same card, and the box is still open when the drag leaves.
    FakeBackend b;
    LauncherUi ui(renderer, b);
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    frames(1);
    ui.ShowGameData(true);
    frames(1);
    const Rect box = ui.GameDataBoxRect();
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, box.CentreX(), box.CentreY()));
    frames(2);
    Check(ui.DropOverlayRect().w > 0, "drag over the Game data box: the card shows");
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
    frames(1);
    Check(ui.DropOverlayRect().w == 0 && ui.GameDataOpen(), "drag over the Game data box: it leaves, the box stays");
}

// The all-confirmed home: two large tiles (the Gold one is gone), each Play button starts its
// edition with the Gold rides, and the startup check's notice is shown.
void CheckReady(SDL_Renderer* renderer) {
    FakeBackend b;
    FillEverything(b);
    b.startupNotice = "3 files of the European edition had changed and were removed; drop its disc to restore them.";
    LauncherUi ui(renderer, b);
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    frames(1);
    Check(ui.Animating(), "all confirmed: the startup notice shows");
    Rect us = ui.TileRect(0), eu = ui.TileRect(1);
    Check(us.w > 300 && eu.w > 300 && us.x < eu.x, "all confirmed: two large tiles, the US one on the left");
    Check(ui.TileRect(2).w == 0, "all confirmed: no Gold tile");
    Rect usPlay = ui.ReadyPlayRect(0), euPlay = ui.ReadyPlayRect(1);
    Check(usPlay.w > 0 && us.Contains(usPlay.CentreX(), usPlay.CentreY()), "all confirmed: the US Play is in its tile");
    Check(euPlay.w > 0 && eu.Contains(euPlay.CentreX(), euPlay.CentreY()), "all confirmed: the European Play is in its tile");
    std::printf("all confirmed at %dx%d points: US Play centre %.0f,%.0f; European Play centre %.0f,%.0f; Gold Edition "
                "switches %.0f,%.0f and %.0f,%.0f\n",
                metric::kStartWidth, metric::kStartHeight, usPlay.CentreX(), usPlay.CentreY(), euPlay.CentreX(),
                euPlay.CentreY(), ui.ReadyGoldRect(0).CentreX(), ui.ReadyGoldRect(0).CentreY(),
                ui.ReadyGoldRect(1).CentreX(), ui.ReadyGoldRect(1).CentreY());

    // a drag over the European tile is the window's drop like anywhere else: the tile stays as it is
    b.Queue(FakeBackend::Script());
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, eu.CentreX(), eu.CentreY()));
    frames(1);
    Check(ui.DropOverlayRect().w > 0, "all confirmed: a drag over a tile shows the window's drop card");
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, eu.CentreX(), eu.CentreY(), "/a/eu.iso"));
    ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
    frames(3);
    Check(b.Started().size() == 1 && b.Started()[0] == std::vector<std::string>{"/a/eu.iso"},
          "all confirmed: a drop on a tile is imported");
    ui.ShowScreen(LauncherUi::Screen::Home);
    frames(1);

    auto click = [&](const Rect& r) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        frames(1);
    };
    LaunchChoice choice;
    Check(!ui.TakePlay(choice), "all confirmed: no play before a click");
    click(ui.ReadyPlayRect(0));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionUs && choice.gold,
          "all confirmed: the US Play starts the US edition with the Gold rides");
    Check(b.LastChoice() == "us", "all confirmed: the US choice is kept");
    click(ui.ReadyPlayRect(1));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionEur && choice.gold,
          "all confirmed: the European Play starts the European edition with the Gold rides");
    Check(b.LastChoice() == "eur", "all confirmed: the European choice is kept");

    // Each tile's Gold Edition switch: inside the tile, above its Play button without touching it; off, that edition's
    // Play starts without the Gold rides and launcher.ini keeps it (gold_eur), the other edition's switch untouched.
    Rect euGold = ui.ReadyGoldRect(1), usGold = ui.ReadyGoldRect(0);
    Check(euGold.w > 0 && eu.Contains(euGold.CentreX(), euGold.CentreY()) && euGold.Bottom() < euPlay.y,
          "all confirmed: the European Gold Edition switch is in its tile, above Play");
    Check(usGold.w > 0 && us.Contains(usGold.CentreX(), usGold.CentreY()) && usGold.Bottom() < usPlay.y,
          "all confirmed: the US Gold Edition switch is in its tile, above Play");
    Check(b.settings.count("gold_eur") == 0 && b.settings.count("gold_us") == 0, "Gold switch: nothing kept until flipped");
    click(euGold);
    Check(b.settings["gold_eur"] == "0", "Gold switch: off is kept in launcher.ini as gold_eur=0");
    click(ui.ReadyPlayRect(1));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionEur && !choice.gold,
          "Gold switch off: the European Play starts the plain European edition");
    click(ui.ReadyPlayRect(0));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionUs && choice.gold,
          "Gold switch off for Europe: the US Play still starts with the Gold rides");
    // the Play screen's card shows the same state and its toggle changes the tile's
    ui.ShowScreen(LauncherUi::Screen::Play);
    ui.ChoosePlay(assets::kEditionEur, true);
    frames(1);
    Check(b.settings["gold_eur"] == "1", "Gold switch: the Play screen's toggle is the same switch, kept as gold_eur=1");
    ui.ShowScreen(LauncherUi::Screen::Home);
    frames(1);
    click(ui.ReadyPlayRect(1));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionEur && choice.gold,
          "Gold switch on again: the European Play starts with the Gold rides");
    // a new launcher reads the kept switches: US off, Europe on
    b.settings["gold_us"] = "0";
    {
        LauncherUi again(renderer, b);
        auto framesAgain = [&](int n) {
            for (int i = 0; i < n; ++i) again.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        auto clickAgain = [&](const Rect& r) {
            again.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
            framesAgain(1);
            again.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
            framesAgain(1);
            again.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
            framesAgain(1);
        };
        framesAgain(1);
        clickAgain(again.ReadyPlayRect(0));
        Check(again.TakePlay(choice) && choice.edition == assets::kEditionUs && !choice.gold,
              "Gold switch remembered: a new launcher starts the plain US edition");
        clickAgain(again.ReadyPlayRect(1));
        Check(again.TakePlay(choice) && choice.edition == assets::kEditionEur && choice.gold,
              "Gold switch remembered: a new launcher starts the European edition with the Gold rides");
    }
    b.settings.erase("gold_us");

    // without the Gold rides it is the home with the drop field again
    std::string err;
    b.RemoveEdition(assets::kEditionGold, err);
    frames(1);
    Check(ui.ReadyPlayRect(0).w == 0 && ui.TileRect(2).w > 0, "Gold missing: the three tiles again");
}

// A data folder with the Windows discs and the Gold CD: each Play starts its tile's Windows edition with the Gold rides
// and keeps the tile's game's settings; once the Mac CD is in, the tiles play the Mac editions.
void CheckWindowsReady(SDL_Renderer* renderer) {
    FakeBackend b;
    FillWindowsAndGold(b);
    LauncherUi ui(renderer, b);
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    auto click = [&](const Rect& r) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        frames(1);
    };
    frames(1);
    Check(ui.ReadyPlayRect(0).w > 0 && ui.ReadyPlayRect(1).w > 0, "Windows editions: the all-confirmed home");
    LaunchChoice choice;
    click(ui.ReadyPlayRect(0));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionUsPc && choice.gold,
          "Windows editions: the US Play starts the US Windows edition with the Gold rides");
    Check(b.LastChoice() == "us-pc", "Windows editions: the US Windows choice is kept");
    click(ui.ReadyGoldRect(0));
    Check(b.settings["gold_us"] == "0", "Windows editions: the US tile's Gold switch is the US game's (gold_us)");
    click(ui.ReadyPlayRect(1));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionEurPc && choice.gold,
          "Windows editions: the European Play starts the European Windows edition");
    b.FillAll(assets::kEditionUs);
    frames(1);
    click(ui.ReadyPlayRect(0));
    Check(ui.TakePlay(choice) && choice.edition == assets::kEditionUs && !choice.gold,
          "Mac CD added: the US Play starts the Mac edition, the switch kept");
}

// The home with the drop field: a playable edition's tile has its own Play at every window size, whatever the header has
// room for, and it starts that tile's edition as the all-confirmed home's does. A locked tile and the Gold one have none.
void CheckTilePlay(SDL_Renderer* renderer) {
    const float sizes[4][2] = {{metric::kMinWidth, metric::kMinHeight}, {metric::kStartWidth, metric::kStartHeight},
                               {1600, 1000}, {2560, 1440}};
    auto click = [](LauncherUi& ui, const Rect& r, float w, float h) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        ui.Frame(kDt, w, h, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, w, h, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, w, h, 1);
    };
    Canvas canvas(renderer);
    Text text(canvas);
    const float titleW = text.Width(style::kHeading, EditionTitle(assets::kEditionEur));

    // One disc alone: its tile's Play starts its edition, in every size, with Mods in the header and without, with the
    // Customized settings badge on the tile and without.
    const struct {
        Edition edition;
        int slot;
        const char* name;
    } alone[4] = {{assets::kEditionUs, 0, "us"}, {assets::kEditionEur, 1, "eur"},
                  {assets::kEditionUsPc, 0, "us-pc"}, {assets::kEditionEurPc, 1, "eur-pc"}};
    for (const auto& one : alone)
        for (const auto& size : sizes)
            for (const bool mods : {false, true})
                for (const bool edited : {false, true}) {
                    const float w = size[0], h = size[1];
                    const std::string what = std::string("tile Play, ") + one.name + " alone at " +
                                             std::to_string(static_cast<int>(w)) + "x" +
                                             std::to_string(static_cast<int>(h)) + (mods ? " with Mods" : "") +
                                             (edited ? " customized" : "");
                    FakeBackend b;
                    b.FillAll(one.edition);
                    if (edited) b.edited[one.edition] = {{"data/med.sam", "/x/data/med.sam", true, 0}};
                    LauncherUi ui(renderer, b);
                    if (mods) ui.SetMods({EnableStrikes(), StaffCrossBridges()});
                    ui.Frame(kDt, w, h, 1);
                    const Rect tile = ui.TileRect(one.slot), play = ui.TilePlayRect(one.slot);
                    Check(play.w > 0, what + ": the tile has a Play");
                    Check(play.x >= tile.x && play.Right() <= tile.Right() && play.y >= tile.y && play.Bottom() <= tile.y + 42,
                          what + ": it is in the tile's header band");
                    Check(tile.x + metric::kOutline + 14 + titleW + 2 <= play.x, what + ": it is clear of the tile's title");
                    Check(ui.TilePlayRect(1 - one.slot).w == 0 && ui.TileRect(1 - one.slot).w > 0,
                          what + ": the locked tile has no Play");
                    Check(ui.TilePlayRect(2).w == 0, what + ": the Gold tile has no Play");
                    Check(ui.ReadyPlayRect(one.slot).w == 0, what + ": this is the home with the drop field");
                    const Rect badge = ui.EditedBadgeRect(one.slot);
                    Check((badge.w > 0) == edited, what + ": the badge is there only with edits");
                    if (edited)
                        Check(play.Bottom() < badge.y && badge.Bottom() <= tile.Bottom(),
                              what + ": Play and the badge do not touch, both in the tile");
                    LaunchChoice choice;
                    Check(!ui.TakePlay(choice), what + ": no play before a click");
                    click(ui, play, w, h);
                    Check(ui.TakePlay(choice) && choice.edition == one.edition, what + ": a click starts that edition");
                    Check(!choice.gold, what + ": without the Gold data no Gold rides");
                    CheckEq(b.LastChoice(), one.name, what + ": the choice is kept");
                    Check(ui.CurrentScreen() == LauncherUi::Screen::Home, what + ": the click stays on the home");
                }

    // The case of the bug: at the start width the header had no room for its Play beside Mods, Settings and About. The
    // header has no Play now; its leftmost button is Mods.
    {
        FakeBackend b;
        b.FillAll(assets::kEditionUs);
        LauncherUi ui(renderer, b);
        ui.SetMods({EnableStrikes(), StaffCrossBridges()});
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.HeaderButtonsRect().x == ui.ModsButtonRect().x,
              "tile Play: no header Play beside Mods at the start width");
        Check(ui.TilePlayRect(0).w > 0, "tile Play: there all the same on the tile");
    }

    // Both editions without the Gold rides, one from each kind of disc: each tile starts its own.
    {
        FakeBackend b;
        b.FillAll(assets::kEditionUs);
        b.FillAll(assets::kEditionEurPc);
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        LaunchChoice choice;
        click(ui, ui.TilePlayRect(0), metric::kStartWidth, metric::kStartHeight);
        Check(ui.TakePlay(choice) && choice.edition == assets::kEditionUs, "tile Play: the US tile's starts the US edition");
        click(ui, ui.TilePlayRect(1), metric::kStartWidth, metric::kStartHeight);
        Check(ui.TakePlay(choice) && choice.edition == assets::kEditionEurPc,
              "tile Play: the European tile's starts the European Windows edition");
    }

    // A disc only partly there: no Play on that tile.
    {
        FakeBackend b;
        PartialUsEur(b);
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.TilePlayRect(0).w > 0 && ui.TilePlayRect(1).w == 0, "tile Play: none on a partial tile");
    }

    // Nothing there: no Play at all.
    {
        FakeBackend b;
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.TilePlayRect(0).w == 0 && ui.TilePlayRect(1).w == 0 && ui.TilePlayRect(2).w == 0,
              "tile Play: none with no disc");
    }

    // One edition and the Gold rides: not the all-confirmed home, the Gold tile has no Play, the edition's kept switch
    // decides the rides, and the rest of the choice is what the other Play buttons hand on.
    {
        FakeBackend b;
        b.FillAll(assets::kEditionEur);
        b.FillAll(assets::kEditionGold);
        b.languages = {Language("English"), Language("French")};
        b.settings[kSkipIntroKey] = "1";
        b.settings[kBackToLauncherKey] = "1";
        b.settings[LanguageKey(assets::kEditionEur)] = "French";
        LaunchChoice choice;
        for (const bool on : {true, false}) {
            b.settings["gold_eur"] = on ? "1" : "0";
            LauncherUi ui(renderer, b);
            ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
            Check(ui.TilePlayRect(1).w > 0 && ui.TilePlayRect(0).w == 0 && ui.TilePlayRect(2).w == 0 &&
                      ui.TileRect(2).w > 0,
                  "tile Play, Gold data: on the European tile only");
            click(ui, ui.TilePlayRect(1), metric::kStartWidth, metric::kStartHeight);
            Check(ui.TakePlay(choice) && choice.edition == assets::kEditionEur && choice.gold == on,
                  "tile Play, Gold data: the kept switch decides the Gold rides");
            Check(choice.skipIntro && choice.backToLauncher, "tile Play: hands on Skip the intro and Back to the launcher");
            CheckEq(choice.language, "French", "tile Play: hands on the edition's language");
        }
    }

    // Under an open box the button is gone and takes no click; a drag over the window does not press it either.
    {
        FakeBackend b;
        b.FillAll(assets::kEditionUs);
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        const Rect play = ui.TilePlayRect(0);
        ui.ShowAbout(true);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.TilePlayRect(0).w == 0, "tile Play: not offered under the About box");
        click(ui, play, metric::kStartWidth, metric::kStartHeight);
        LaunchChoice choice;
        Check(!ui.TakePlay(choice), "tile Play: a click on the About box does not start the game");
    }

    // The result screen has its own Play and keeps it; the tiles there have none.
    {
        FakeBackend b;
        b.FillAll(assets::kEditionUs);
        b.Queue(FakeBackend::Script());
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, 300, 200, "/a/one.iso"));
        ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
        for (int i = 0; i < 3; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.CurrentScreen() == LauncherUi::Screen::Result && ui.TileRect(0).w > 0 && ui.TilePlayRect(0).w == 0,
              "tile Play: none on the result screen's tiles");
    }

    // The all-confirmed home is as it was: no small tiles' Play, the large ones where the play test clicks them.
    for (const bool windows : {false, true}) {
        FakeBackend b;
        if (windows) FillWindowsAndGold(b);
        else FillEverything(b);
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.TilePlayRect(0).w == 0 && ui.TilePlayRect(1).w == 0 && ui.TilePlayRect(2).w == 0,
              "all confirmed: no small tile's Play");
        const Rect us = ui.ReadyPlayRect(0), eu = ui.ReadyPlayRect(1);
        Check(us.Contains(236, 627) && eu.Contains(689, 627), "all confirmed: the large Play buttons where the play test clicks");
        std::printf("all confirmed: Play buttons %.0f,%.0f %.0fx%.0f and %.0f,%.0f %.0fx%.0f\n", us.x, us.y, us.w, us.h, eu.x,
                    eu.y, eu.w, eu.h);
    }
}

// Scrolling: the wheel over the area moves the offset a step a line and stops at both ends, the wheel elsewhere does
// nothing, small steps add up, and content not drawn for a frame starts at its top again. Its bar is dragged by the
// thumb or pressed on its track. A clip keeps the pointer too: a button outside it is not clicked.
void CheckScroll(SDL_Renderer* renderer) {
    Canvas canvas(renderer);
    Text text(canvas);
    Ui ui(canvas, text);
    const Rect area{100, 100, 200, 100};
    auto frame = [&](const Input& in, bool drawn = true) {
        canvas.Begin(1);
        ui.Begin(kDt, in);
        float offset = drawn ? ui.Scroll("s", area, 50, 120) : -1;
        ui.End();
        return offset;
    };
    Input in;
    in.mouseX = in.mouseY = 150;
    Check(frame(in) == 0, "scroll: starts at the top");
    in.wheel = -1;
    Check(frame(in) == 50, "scroll: a line down is a step");
    in.wheel = -5;
    Check(frame(in) == 120, "scroll: stops at the end");
    in.wheel = 1;
    Check(frame(in) == 70, "scroll: a line up");
    in.mouseX = 10;
    in.wheel = -1;
    Check(frame(in) == 70, "scroll: the wheel away from the area does nothing");
    in.mouseX = 150;
    in.wheel = 5;
    Check(frame(in) == 0, "scroll: stops at the top");
    in.wheel = -0.01f;
    for (int i = 0; i < 3; ++i) frame(in);
    Check(frame(in) == 2, "scroll: a touchpad's small steps add up");
    in.wheel = -1;
    frame(in);
    in.wheel = 0;
    frame(in, false);
    Check(frame(in) == 0, "scroll: drawn again after a frame without it, it starts at the top");

    // The bar beside it, 100 of 220 in view: its thumb is 100 * 100 / 220 high, and travels the rest of the track.
    const Rect bar{310, 100, 6, 100};
    const float thumbH = 100.0f * 100.0f / 220.0f, travel = 100.0f - thumbH;
    auto barFrame = [&](float x, float y, bool down, bool pressed, bool released) {
        Input b;
        b.mouseX = x;
        b.mouseY = y;
        b.down = down;
        b.pressed = pressed;
        b.released = released;
        canvas.Begin(1);
        ui.Begin(kDt, b);
        const float offset = ui.Scroll("b", area, 50, 120, bar, 100);
        ui.End();
        return offset;
    };
    Check(barFrame(313, 110, false, false, false) == 0, "scroll bar: starts at the top");
    Check(barFrame(313, 110, true, true, false) == 0, "scroll bar: pressed on the thumb, the view stays");
    Check(barFrame(313, 110 + travel * 0.5f, true, false, false) == 60, "scroll bar: the thumb dragged half way");
    Check(barFrame(400, 900, true, false, false) == 120, "scroll bar: dragged past the end, off the bar, it stops there");
    Check(barFrame(400, 900, false, false, true) == 120, "scroll bar: let go");
    Check(barFrame(313, 110, false, false, false) == 120, "scroll bar: the pointer moved without the button: no drag");
    Check(barFrame(313, 101, true, true, false) == 0, "scroll bar: pressed on the track above the thumb, it comes there");
    barFrame(313, 101, false, false, true);
    Check(barFrame(313, 100 + thumbH * 0.5f + travel * 0.75f, true, true, false) == 90,
          "scroll bar: pressed on the track below, the thumb's middle comes to the pointer");
    barFrame(313, 150, false, false, true);
    Check(barFrame(306, 199, true, true, false) == 120, "scroll bar: a press just beside the bar takes it");
    barFrame(306, 199, false, false, true);
    Check(barFrame(300, 101, true, true, false) == 120, "scroll bar: a press further away does not");
    barFrame(300, 101, false, false, true);

    const Rect button{100, 100, 120, 40};
    auto click = [&](const Rect& clip) {
        Input press;
        press.mouseX = 150;
        press.mouseY = 120;
        press.down = press.pressed = true;
        Input release = press;
        release.down = release.pressed = false;
        release.released = true;
        bool clicked = false;
        for (const Input& i : {press, release}) {
            canvas.Begin(1);
            ui.Begin(kDt, i);
            ui.Clip(clip);
            clicked = ui.Button("clipped", button, "Button", ButtonKind::Go) || clicked;
            ui.Unclip();
            ui.End();
        }
        return clicked;
    };
    Check(!click({0, 130, 320, 110}), "scroll: a button under the pointer but outside the clip is not clicked");
    Check(click({0, 110, 320, 130}), "scroll: inside the clip it is");
}

// The Settings box in the smallest window: its Interface size row starts below the box, the wheel over the box brings it
// into view (a notch at a time, as the Graphics section follows it), a click on it there keeps the setting, and the wheel
// back up (or opening the box again) puts it where it was. In a window tall enough for the box (the first height, a point
// at a time, at which it stops scrolling) nothing scrolls.
void CheckSettingsScroll(SDL_Renderer* renderer) {
    FakeBackend b;
    LauncherUi ui(renderer, b);
    float width = metric::kMinWidth, height = metric::kMinHeight;
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    ui.ShowSettings(true);
    frames(1);
    const Rect start = ui.InterfaceSizeRect();
    Check(start.w > 0 && start.Bottom() > height - metric::kMargin,
          "settings: in the smallest window the Interface size row starts below the box");
    Check(ui.SettingsScrolls(), "settings: in the smallest window the box scrolls");

    ui.HandleEvent(MotionEvent(10, height * 0.5f));   // beside the box
    ui.HandleEvent(WheelEvent(-10));
    frames(1);
    Check(ui.InterfaceSizeRect().y == start.y, "settings: the wheel beside the box does not scroll it");

    ui.HandleEvent(MotionEvent(width * 0.5f, height * 0.5f));
    const auto inBox = [&](const Rect& r) { return r.y > metric::kMargin && r.Bottom() <= height - metric::kMargin; };
    for (int notch = 0; notch < 40 && !inBox(ui.InterfaceSizeRect()); ++notch) {
        ui.HandleEvent(WheelEvent(-1));
        frames(1);
    }
    const Rect end = ui.InterfaceSizeRect();
    Check(end.y < start.y && inBox(end), "settings: scrolled down, the Interface size row is in the box");
    std::printf("settings at %dx%d points: the Interface size switch at y %.0f, scrolled down %.0f\n",
                metric::kMinWidth, metric::kMinHeight, start.y, end.y);

    // a click on its third choice, 70%
    float x = end.Right() - end.w / 6, y = end.CentreY();
    ui.HandleEvent(MotionEvent(x, y));
    frames(1);
    ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
    frames(1);
    ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
    frames(1);
    CheckEq(b.Setting(kInterfaceSizeKey), "70", "settings: a click on the scrolled-in row keeps the setting");

    ui.HandleEvent(WheelEvent(40));
    frames(1);
    Check(ui.InterfaceSizeRect().y == start.y, "settings: the wheel back up puts the row where it was");
    ui.HandleEvent(WheelEvent(-10));
    frames(1);
    ui.ShowSettings(false);
    frames(1);
    ui.ShowSettings(true);
    frames(1);
    Check(ui.InterfaceSizeRect().y == start.y, "settings: opened again, the box starts at its top");

    // Tall windows, the box only just fitting at some heights: no clip and no bar, whatever the rounding. The first height
    // at which the box stops scrolling, found a point at a time, then a point and 40 points more.
    width = 1100;
    float fits = 700;
    for (height = fits; height < 3000 && (frames(1), ui.SettingsScrolls()); height += 1) fits = height + 1;
    std::printf("settings at %.0f points wide: the box fits from %.0f points tall\n", width, fits);
    for (const float tallHeight : {fits, fits + 1, fits + 40}) {
        height = tallHeight;
        frames(1);
        const Rect tall = ui.InterfaceSizeRect();
        ui.HandleEvent(MotionEvent(width * 0.5f, height * 0.5f));
        ui.HandleEvent(WheelEvent(-10));
        frames(1);
        Check(tall.Bottom() < height - metric::kMargin && ui.InterfaceSizeRect().y == tall.y,
              "settings: in a tall window the box fits and the wheel moves nothing");
        Check(!ui.SettingsScrolls(), "settings: in a tall window the box does not scroll, so no bar is drawn");
        const Rect lastSam = ui.SamOptionRect(SamOptions().size() - 1), updates = ui.CheckUpdatesRect();
        Check(lastSam.w > 0 && lastSam.Bottom() < updates.y && updates.Bottom() < height - metric::kMargin,
              "settings: in a tall window the Graphics section's last row and Check for updates are in the box");
    }

    // The height the box is sized and scrolled by, counted before it is drawn, is the height drawn: in the smallest window
    // and a tall one, with the Renderer row and without. A row the count leaves out leaves the box that much short at the
    // bottom.
    for (const bool renderer : {false, true}) {
        ui.ShowRendererRow(renderer);
        for (const float tallHeight : {static_cast<float>(metric::kMinHeight), fits + 100}) {
            height = tallHeight;
            frames(1);
            const float counted = ui.SettingsBodyCounted(), drawn = ui.SettingsBodyDrawn();
            std::printf("settings at %.0fx%.0f points%s: the body counted %.0f points, drawn %.0f\n", width, height,
                        renderer ? " with the Renderer row" : "", counted, drawn);
            Check(drawn > 0 && counted - drawn > -0.5f && counted - drawn < 0.5f,
                  "settings: the box's height counts every row it draws");
        }
    }
}

// The Settings box's Language rows (launcher_ui.h LanguageKey, LanguageChoices): a row an edition, only the languages the
// data folder has whole (or with some speech short, said so), the edition's own by default, the choice kept in
// launcher.ini and read back, and Play handing it on.
void CheckLanguages(SDL_Renderer* renderer) {
    using State = assets::LanguageStatus::State;
    const std::vector<assets::LanguageStatus> folder = MixedLanguages();
    {
        std::vector<std::string> eur, us;
        for (const LanguageChoice& c : LanguageChoices(assets::kEditionEur, folder)) eur.push_back(c.name + "=" + c.shown);
        for (const LanguageChoice& c : LanguageChoices(assets::kEditionUs, folder)) us.push_back(c.name);
        std::string got;
        for (const std::string& e : eur) got += e + ";";
        CheckEq(got,
                "English=English;American=American English;French=Fran\xC3\xA7" "ais;German=Deutsch (some speech in English);"
                "Italian=Italiano;Dutch=Nederlands (speech in English);Korean=Korean;"
                "TraditionalChinese=Traditional Chinese;",
                "language: the European list, its own first, only what the data folder has");
        Check(us.size() == eur.size() && us[0] == "American" && us[1] == "English",
              "language: the US list, American (its own) first, then English");
        Check(folder.back().state == State::Absent, "language: an absent language is not offered");
        const std::vector<LanguageChoice> none = LanguageChoices(assets::kEditionEur, {});
        Check(none.size() == 1 && none[0].name == "English", "language: no language packs, only the edition's own");
        const std::vector<LanguageChoice> list = LanguageChoices(assets::kEditionEur, folder);
        Check(LanguageChoiceIndex(list, "") == 0 && LanguageChoiceIndex(list, "English") == 0 &&
                  LanguageChoiceIndex(list, "Spanish") == 0 && LanguageChoiceIndex(list, "Polish") == 0,
              "language: absent, the own name and a language not offered are the edition's own");
        Check(LanguageChoiceIndex(list, "Korean") == 6, "language: a kept language is found in the list");
        CheckEq(LanguageKey(assets::kEditionUs), "language_us", "language: the US key");
        CheckEq(LanguageKey(assets::kEditionEur), "language_eur", "language: the European key");
    }

    FakeBackend b;
    FillEverything(b);
    b.languages = folder;
    float width = 1100, height = 1600;   // the whole box in view, nothing scrolls
    auto frames = [&](LauncherUi& ui, int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto click = [&](LauncherUi& ui, const Rect& r) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(ui, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        frames(ui, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        frames(ui, 1);
    };
    {
        LauncherUi ui(renderer, b);
        frames(ui, 1);
        LaunchChoice choice;
        click(ui, ui.ReadyPlayRect(1));
        Check(ui.TakePlay(choice) && choice.language.empty(), "language: by default Play hands on no language");

        const int reads = b.languageReads;
        frames(ui, 5);
        Check(b.languageReads == reads, "language: the data folder's languages are not read every frame");
        ui.ShowSettings(true);
        frames(ui, 1);
        Check(b.languageReads == reads + 1, "language: opening Settings reads the languages again");
        Check(ui.LanguageRect(0).w > 0 && ui.LanguageRect(1).w > 0, "language: a Language row an edition");
        Check(ui.LanguageRect(0).Bottom() < ui.LanguageRect(1).y, "language: the US row above the European one");
        Check(ui.LanguageRect(1).Bottom() < ui.InterfaceSizeRect().y,
              "language: both language fields precede the display settings");
        Check(ui.LanguageListRow(0).w == 0, "language: no list before a click");

        click(ui, ui.LanguageRect(1));
        frames(ui, 1);
        const size_t offered = ui.LanguageChoicesFor(1).size();
        Check(offered == 8 && ui.LanguageListRow(static_cast<int>(offered) - 1).w > 0 &&
                  ui.LanguageListRow(static_cast<int>(offered)).w == 0,
              "language: the European list shows a row a choice");
        Check(ui.LanguageListRow(0).y > ui.LanguageRect(1).Bottom(), "language: the list opens below its field");
        // a press outside the list closes it and changes nothing
        click(ui, {20, 20, 10, 10});
        Check(ui.LanguageListRow(0).w == 0 && b.settings.count("language_eur") == 0,
              "language: a click outside the list closes it, nothing kept");
        Check(ui.LanguageRect(1).w > 0, "language: the click outside the list leaves Settings open");
        // Escape closes the list first, then the box
        ui.ShowLanguageList(1);
        frames(ui, 2);
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.key = SDLK_ESCAPE;
        ui.HandleEvent(escape);
        frames(ui, 1);
        Check(ui.LanguageListRow(0).w == 0 && ui.LanguageRect(1).w > 0, "language: Escape closes the list, not the box");

        click(ui, ui.LanguageRect(1));
        frames(ui, 1);
        click(ui, ui.LanguageListRow(2));   // Francais
        CheckEq(b.Setting("language_eur"), "French", "language: the European choice is kept as language_eur");
        Check(b.settings.count("language_us") == 0, "language: the US key is untouched");
        Check(ui.LanguageListRow(0).w == 0, "language: a choice closes the list");
        // the US row: Korean
        click(ui, ui.LanguageRect(0));
        frames(ui, 1);
        click(ui, ui.LanguageListRow(6));
        CheckEq(b.Setting("language_us"), "Korean", "language: the US choice is kept as language_us");
        ui.ShowSettings(false);
        frames(ui, 1);

        click(ui, ui.ReadyPlayRect(1));
        Check(ui.TakePlay(choice) && choice.language == "French", "language: the European Play hands on French");
        click(ui, ui.ReadyPlayRect(0));
        Check(ui.TakePlay(choice) && choice.language == "Korean", "language: the US Play hands on Korean");
    }
    {   // launcher.ini read back by a new window: the kept choices
        LauncherUi ui(renderer, b);
        frames(ui, 1);
        LaunchChoice choice;
        click(ui, ui.ReadyPlayRect(1));
        Check(ui.TakePlay(choice) && choice.language == "French", "language: launcher.ini's choice read back");
        // the own language chosen: kept by its name, and Play hands on nothing
        ui.ShowSettings(true);
        frames(ui, 1);
        click(ui, ui.LanguageRect(1));
        frames(ui, 1);
        click(ui, ui.LanguageListRow(0));
        CheckEq(b.Setting("language_eur"), "English", "language: the edition's own is kept by its name");
        ui.ShowSettings(false);
        frames(ui, 1);
        click(ui, ui.ReadyPlayRect(1));
        Check(ui.TakePlay(choice) && choice.language.empty(), "language: the edition's own, Play hands on no language");
    }
    {   // Korean no longer in the data folder: the US edition's own, the key kept for when it comes back
        b.languages.erase(std::remove_if(b.languages.begin(), b.languages.end(),
                                         [](const assets::LanguageStatus& l) { return l.name == "Korean"; }),
                          b.languages.end());
        LauncherUi ui(renderer, b);
        frames(ui, 1);
        LaunchChoice choice;
        click(ui, ui.ReadyPlayRect(0));
        Check(ui.TakePlay(choice) && choice.language.empty(), "language: a kept language now gone falls back to the own");
        CheckEq(b.Setting("language_us"), "Korean", "language: the gone language's key is kept");
    }
}

// One drop on a new window (FakeBackend script `finish`, run through LauncherUi::FinishImport): the result screen's text.
ResultText DropResult(SDL_Renderer* renderer, FakeBackend& b, std::function<void(FakeBackend&, ImportReport&)> finish) {
    LauncherUi ui(renderer, b);
    for (int i = 0; i < 2; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    FakeBackend::Script script;
    script.finish = std::move(finish);
    b.Queue(std::move(script));
    ui.OfferPaths({"/home/player/drop"});
    for (int i = 0; i < 4; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    Check(ui.CurrentScreen() == LauncherUi::Screen::Result, "import headline: the drop ends on the result");
    return ui.Result();
}

bool HasLine(const ResultText& r, const std::string& text) {
    for (const std::string& line : r.lines)
        if (line.find(text) != std::string::npos) return true;
    return false;
}

// A disc from before 2.0 and EA's 2.0 update (assets/update20.h), through the window: what is said of the disc alone, of
// the update alone, of both with files still missing, and of both with everything there.
void CheckUpdate20(SDL_Renderer* renderer) {
    const std::string ask = "To complete it, also drop EA's free 2.0 update, TPPatchTwoEUROAMER20000324a.exe. The "
                            "launcher reads it and never runs it.";
    const std::string kept = "EA's 2.0 update is kept. It needs the game's disc.";
    const std::string what = "This is EA's official 2.0 update, not the game. The launcher reads the new files out of it "
                             "and never runs it.";
    // The US Windows CD's files but for the `gone` last needed ones, each named as another version.
    auto olderDisc = [](size_t gone) {
        return [gone](FakeBackend& backend, ImportReport& report) {
            std::vector<bool> miss(assets::ManifestRecordCount(), false);
            size_t left = gone;
            const std::vector<size_t> pc = FileRecords(assets::kEditionUsPc, assets::kSourcePcCd);
            for (size_t k = pc.size(); k > 0 && left; --k) {
                const ManifestRecord& r = assets::ManifestRecords()[pc[k - 1]];
                if (std::string(r.dest).find("/init/") == std::string::npos) continue;
                miss[pc[k - 1]] = true;
                report.differentVersions.push_back(r.dest);
                --left;
            }
            Check(!left, "update 2.0: the disc has that many pictures");
            backend.Fill(assets::kEditionUsPc, [&](size_t i, const ManifestRecord&) { return !miss[i]; });
            report.matched = report.written = 700;
            report.update20.older = true;
        };
    };
    auto updateAlone = [](FakeBackend&, ImportReport& report) {
        report.update20.seen = report.update20.known = report.update20.waiting = true;
        report.unknownFiles = 1;
        report.programs = {"TPPatchTwoEUROAMER20000324a.exe"};
    };
    {
        FakeBackend b;
        ResultText r = DropResult(renderer, b, olderDisc(5));
        Check(r.headline.compare(0, 24, "Older than version 2.0, ") == 0, "update 2.0: an older disc alone: " + r.headline);
        Check(!r.good && HasLine(r, ask) &&
                  HasLine(r, "This disc has the game from before version 2.0. 5 files on it are an older version (not used)."),
              "update 2.0: an older disc alone asks for the update by name");
        Check(!HasLine(r, "of a different version") && !HasLine(r, "pressing"), "update 2.0: the versions are said once");
        // the update is there already, or comes with it: what is still missing is named, and the update not asked for
        for (const size_t gone : {size_t(1), size_t(3), size_t(5)}) {
            FakeBackend both;
            ResultText t = DropResult(renderer, both, [&](FakeBackend& backend, ImportReport& report) {
                olderDisc(gone)(backend, report);
                report.update20.known = true;
                report.update20.written = 15;
            });
            Check(t.headline.compare(0, 24, "Brought to version 2.0, ") == 0, "update 2.0: both, with a gap: " + t.headline);
            Check(!HasLine(t, "also drop") && HasLine(t, "Still missing: data/") &&
                      HasLine(t, "Neither the disc nor EA's 2.0 update has the version used.") &&
                      HasLine(t, "EA's 2.0 update: 15 files of these made with it") &&
                      HasLine(t, " and 2 more.") == (gone == 5),
                  "update 2.0: both, with a gap: the missing files are named (" + std::to_string(gone) + ")");
        }
    }
    // the update dropped after its disc, whose files fill part of the European edition too: the disc's own edition is
    // named, whichever gains more; with a game that plays already it is no news
    for (const bool ready : {false, true}) {
        FakeBackend b;
        ImportReport unused;
        olderDisc(8)(b, unused);
        b.Fill(assets::kEditionEurPc, [](size_t i, const ManifestRecord&) { return i % 2 == 0; });
        if (ready) b.FillAll(assets::kEditionUs);
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            olderDisc(2)(backend, report);
            backend.Fill(assets::kEditionEurPc, [](size_t i, const ManifestRecord&) { return i % 5 != 0; });
            report.differentVersions.clear();
            report.matched = 0;
            report.written = report.update20.written = 108;
            report.update20.older = false;
            report.update20.seen = report.update20.known = true;
        });
        const size_t needed = b.Status(assets::kEditionUsPc).needed;
        Check(ready ? r.headline.find("version 2.0") == std::string::npos
                    : r.headline == "Brought to version 2.0, " + std::to_string(needed - 2) + " of " +
                                        std::to_string(needed) + " needed files confirmed" &&
                          HasLine(r, "Neither the disc nor EA's 2.0 update has the version used."),
              "update 2.0: the update after its disc: " + r.headline);
    }
    {
        // everything there: the edition is ready as from a 2.0 disc
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            backend.FillAll(assets::kEditionUsPc);
            report.matched = report.written = 750;
            report.update20.older = report.update20.seen = report.update20.known = true;
            report.update20.written = 15;
        });
        Check(r.good && r.headline.find("2.0") == std::string::npos && HasLine(r, "EA's 2.0 update: 15 files of these"),
              "update 2.0: a completed disc is ready: " + r.headline);
    }
    {
        FakeBackend b;
        ResultText r = DropResult(renderer, b, updateAlone);
        CheckEq(r.headline, kept, "update 2.0: the update alone");
        Check(!r.good && r.lines.size() >= 2 && r.lines[0] == what &&
                  r.lines[1] == "Now drop your game disc. If it is older than version 2.0, the launcher brings it to 2.0.",
              "update 2.0: the update alone needs the disc");
        Check(!HasLine(r, "is a program"), "update 2.0: the update is not just called a program");
    }
    {
        // on a disc imported before the launcher kept its old files
        FakeBackend b;
        ImportReport unused;
        olderDisc(5)(b, unused);
        ResultText r = DropResult(renderer, b, updateAlone);
        CheckEq(r.headline, kept, "update 2.0: the update on an older import");
        Check(HasLine(r, "Now drop your game disc again: the update changes files that were not kept the last time."),
              "update 2.0: the update on an older import needs the disc again");
    }
    {
        // the files it waited for come in a second part of the same drop: it waits no more
        FakeBackend b;
        ImportReport unused;
        olderDisc(5)(b, unused);
        LauncherUi ui(renderer, b);
        for (int i = 0; i < 2; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        FakeBackend::Script first, second;
        first.finish = updateAlone;
        second.finish = [](FakeBackend&, ImportReport& report) {
            report.matched = report.written = 15;
            report.update20.known = true;
        };
        b.Queue(std::move(first));
        b.Queue(std::move(second));
        ui.OfferPaths({"/home/player/update"});
        ui.OfferPaths({"/home/player/some of the disc"});
        for (int i = 0; i < 8; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.CurrentScreen() == LauncherUi::Screen::Result && ui.Result().headline != kept,
              "update 2.0: the disc's files in a second part: " + ui.Result().headline);
    }
    {
        // on a game that is ready, the update is no news
        FakeBackend b;
        b.FillAll(assets::kEditionUsPc);
        ResultText r = DropResult(renderer, b, [](FakeBackend&, ImportReport& report) {
            report.update20.seen = report.update20.known = true;
            report.programs = {"TPPatchTwoEUROAMER20000324a.exe"};
        });
        Check(r.headline != "The launcher does not run programs" && !HasLine(r, "is a program"),
              "update 2.0: the update on a ready game is not just called a program: " + r.headline);
        Check(r.headline != kept && !HasLine(r, "drop your game disc"), "update 2.0: on a ready game: " + r.headline);
    }
    {
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            olderDisc(5)(backend, report);
            report.update20.seen = report.update20.known = true;
            report.update20.refused = {"data/a.wad", "data/b.wad", "data/c.wad", "data/d.wad"};
        });
        Check(HasLine(r, "EA's 2.0 update did not give the right file for data/a.wad, data/b.wad, data/c.wad and 1 more "
                         "(not used)"),
              "update 2.0: a result that is not the right file is named");
    }
    {
        // what a drop holds beside the game reaches the player through the window: a program, text that is no translation
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [](FakeBackend&, ImportReport& report) {
            report.unknownFiles = 1;
            report.programs = {"setup.exe"};
        });
        Check(r.headline == "The launcher does not run programs", "a program through the window: " + r.headline);
        FakeBackend c;
        r = DropResult(renderer, c, [](FakeBackend&, ImportReport& report) {
            report.unknownFiles = 1;
            report.notTranslations = {"The text files in Dutch are the game's own"};
        });
        Check(HasLine(r, "The text files in Dutch are the game's own."), "the game's own text through the window: " + r.headline);
    }
}

// Drops that are not a disc, or not the disc they look like (0.6.2): the result after the window's own round, never a
// disc headline for a translation pack, nor "older pressing" for a translated disc.
void CheckImportHeadlines(SDL_Renderer* renderer) {
    const std::string added = "Russian (unofficial translation) added: text, fonts, speech, interface pictures.";
    const std::string translated = "The translated files on it are not damage: the translation is added as a language of "
                                   "its own.";
    // A pack's few files of the game: some of the US Windows CD's, fewer European ones, as Russian.zip has.
    auto pack = [](FakeBackend& backend, ImportReport& report) {
        backend.Fill(assets::kEditionUsPc, [](size_t i, const ManifestRecord&) { return i % 15 == 0; });
        backend.Fill(assets::kEditionUs, [](size_t i, const ManifestRecord&) { return i % 20 == 0; });
        for (Edition e : {assets::kEditionEur, assets::kEditionEurPc})
            backend.Fill(e, [](size_t i, const ManifestRecord&) { return i % 50 == 0; });
        report.matched = 40;
        report.written = 250;
    };
    // A translated US Windows CD (the torr.ru disc): most files of both Windows editions, a few other versions.
    auto translatedDisc = [](FakeBackend& backend, ImportReport& report) {
        backend.Fill(assets::kEditionUsPc, [](size_t i, const ManifestRecord&) { return i % 10 != 0; });
        backend.Fill(assets::kEditionUs, [](size_t i, const ManifestRecord&) { return i % 10 > 1; });
        for (Edition e : {assets::kEditionEur, assets::kEditionEurPc})
            backend.Fill(e, [](size_t i, const ManifestRecord&) { return i % 10 > 2; });
        for (int k = 0; k < 15; ++k)
            report.differentVersions.push_back("data/Generic/early" + std::to_string(k) + ".wad");
        report.matched = 669;
        report.written = 2783;
        report.unknownFiles = 68;
        report.translations = {"Russian (unofficial translation, 2000) added: text, fonts, speech, interface pictures."};
    };

    {
        // a refused pack that still put some files in place (Russian.zip on 0.6.1: "Older pressing, 15 of 845")
        FakeBackend b;
        const std::string refused = std::string("Russian.zip: ") + kLanguagePackRefused + "datebig.bf4: damaged glyph";
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            pack(backend, report);
            for (int k = 0; k < 60; ++k)
                report.differentVersions.push_back("data/Language/English/t" + std::to_string(k) + ".str");
            report.errors = {refused};
        });
        CheckEq(r.headline, "Language not added", "import headline: a refused pack alone");
        Check(!r.lines.empty() && r.lines.front() == refused, "import headline: a refused pack says why first");
        Check(!HasLine(r, "pressing") && !HasLine(r, "still missing"), "import headline: a refused pack is no disc");
        std::printf("refused pack (scripted): %s\n", r.headline.c_str());
    }
    {
        // a pack taken: the window's round keeps its translation line (fix/ru128 showed a partial US Windows disc)
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            pack(backend, report);
            report.translations = {added};
        });
        CheckEq(r.headline, "Language added", "import headline: a pack alone");
        Check(r.good && HasLine(r, added) && !HasLine(r, "still missing"), "import headline: a pack alone is no disc");
    }
    {
        // a translated first-release US Windows CD alone (as torr.ru, "Older pressing, 601 of 817" on 0.6.1)
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            translatedDisc(backend, report);
            report.firstRelease = true;
        });
        Check(r.headline.compare(0, 24, "Older than version 2.0, ") == 0,
              "import headline: a translated first-release US disc: " + r.headline);
        Check(HasLine(r, translated) && HasLine(r, "This disc has the game from before version 2.0") &&
                  !HasLine(r, "older pressing"),
              "import headline: a translated first-release US disc says its translation is not damage");
        std::printf("translated first-release US disc (scripted): %s\n", r.headline.c_str());
    }
    {
        // the same disc on a European edition already in place: still the US disc
        FakeBackend b;
        b.FillAll(assets::kEditionEur);
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            translatedDisc(backend, report);
            report.firstRelease = true;
        });
        Check(r.headline.compare(0, 24, "Older than version 2.0, ") == 0,
              "import headline: a translated first-release US disc on a European base: " + r.headline);
    }
    {
        // a translated disc of no known release, partial: its missing files, never another pressing
        FakeBackend b;
        ResultText r = DropResult(renderer, b, translatedDisc);
        Check(r.headline.find("still missing") != std::string::npos && r.headline.find("pressing") == std::string::npos &&
                  HasLine(r, translated),
              "import headline: a translated partial disc: " + r.headline);
    }
    {
        // the older European pressing itself is still one, through the window too
        FakeBackend b;
        ResultText r = DropResult(renderer, b, DropOlderPressing);
        Check(r.headline.compare(0, 16, "Older pressing, ") == 0, "import headline: an older pressing: " + r.headline);
    }
    // An English disc whose fonts a translation check refused (the EN-NL-IT-PL pressing, the US 1.0 and 1.1 CDs): a
    // disc, never "Language not added", and nothing said of a translation it does not have.
    const std::string fonts = std::string("SIMTHEM.iso: ") + kLanguagePackRefused + "cashbig.bf4: damaged compressed glyph";
    {
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            DropOlderPressing(backend, report);
            report.errors = {fonts};
        });
        Check(r.headline.compare(0, 16, "Older pressing, ") == 0 && !HasLine(r, "translat"),
              "import headline: an older pressing with refused fonts: " + r.headline);
    }
    {
        FakeBackend b;
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            backend.Fill(assets::kEditionUsPc, [](size_t i, const ManifestRecord&) { return i % 30 != 0; });
            backend.Fill(assets::kEditionUs, [](size_t i, const ManifestRecord&) { return i % 10 > 1; });
            for (Edition e : {assets::kEditionEur, assets::kEditionEurPc})
                backend.Fill(e, [](size_t i, const ManifestRecord&) { return i % 10 > 1; });
            for (int k = 0; k < 27; ++k)
                report.differentVersions.push_back("data/Generic/v1_" + std::to_string(k) + ".wad");
            report.matched = 725;
            report.written = 3131;
            report.errors = {fonts};
        });
        Check(r.headline.find("still missing: they are on the US Windows CD") != std::string::npos &&
                  !HasLine(r, "translat") && !HasLine(r, "pressing"),
              "import headline: an early US disc with refused fonts: " + r.headline);
    }
    // A translated US Windows disc on a data folder whose US (Mac), European and Gold editions are ready (Мир SIM's
    // unpacked cab: "125 files still missing: they are on the US Windows CD" before): it fills only the US Windows
    // edition the US tile does not show, so nothing the player sees is missing.
    auto readyBase = [](FakeBackend& backend) {
        for (Edition e : {assets::kEditionUs, assets::kEditionEur, assets::kEditionGold}) backend.FillAll(e);
    };
    auto usWindowsPart = [](FakeBackend& backend, ImportReport& report) {
        backend.Fill(assets::kEditionUsPc, [](size_t i, const ManifestRecord&) { return i % 6 != 0; });
        report.matched = 700;
        report.written = 1538;
        report.alreadyThere = 1201;
    };
    {
        FakeBackend b;
        readyBase(b);
        ResultText r = DropResult(renderer, b, [&](FakeBackend& backend, ImportReport& report) {
            usWindowsPart(backend, report);
            report.translations = {"Russian (unofficial translation, 2000) added: text, fonts, speech, interface pictures"};
        });
        Check(r.good && r.headline == "Language added" && HasLine(r, translated) && !HasLine(r, "still missing"),
              "import headline: a translated disc on ready editions: " + r.headline);
        std::printf("translated disc on ready editions (scripted): %s\n", r.headline.c_str());
    }
    {
        // the same without a translation: what was put in place, not the hidden edition's gap
        FakeBackend b;
        readyBase(b);
        ResultText r = DropResult(renderer, b, usWindowsPart);
        CheckEq(r.headline, "1,538 files put in place", "import headline: a US Windows disc beside a ready US Mac edition");
    }
    {
        // the US tile not ready (its Mac edition partial): the US Windows disc's gap is still said
        FakeBackend b;
        b.FillAll(assets::kEditionEur);
        ResultText r = DropResult(renderer, b, usWindowsPart);
        Check(r.headline.find("still missing: they are on the US Windows CD") != std::string::npos,
              "import headline: a partial US Windows disc on a European base: " + r.headline);
    }
    // A US Windows disc translated in place (torr.ru's Tpworld.mdf: "111 files still missing: they are on the US
    // Windows CD" before): it holds its text folder only in translation, so those files are the translation's and only
    // what is really missing is said.
    auto inPlace = [](const ManifestRecord& r) { return std::string(r.dest).rfind("data/Language/American/", 0) == 0; };
    std::vector<std::string> inPlaceDests;
    {
        std::set<std::string> dests;
        const ManifestRecord* records = assets::ManifestRecords();
        for (size_t i = 0; i < assets::ManifestRecordCount(); ++i)
            if ((records[i].editions & assets::kEditionUsPc) && inPlace(records[i])) dests.insert(records[i].dest);
        inPlaceDests.assign(dests.begin(), dests.end());
    }
    auto translatedInPlace = [&](const std::string& alsoMissing) {
        return [&, alsoMissing](FakeBackend& backend, ImportReport& report) {
            backend.Fill(assets::kEditionUsPc, [&](size_t, const ManifestRecord& r) {
                return !inPlace(r) && alsoMissing != r.dest;
            });
            report.matched = 637;
            report.written = 2968;
            report.translations = {"Russian (unofficial translation, 2000) added: text, fonts, speech, interface pictures"};
            report.translatedOnly = inPlaceDests;
        };
    };
    {
        FakeBackend b;
        ResultText r = DropResult(renderer, b, translatedInPlace(""));
        CheckEq(r.headline, "Language added: no edition of the game is ready to play it yet",
                "import headline: a disc translated in place on an empty data folder");
        Check(!r.good && HasLine(r, translated) && HasLine(r, "here only in translation. An untranslated copy of the US "
                                                             "Windows CD has the game's own") &&
                  !HasLine(r, "still missing"),
              "a disc translated in place: its translated files are the translation's, not missing ones");
        std::printf("disc translated in place (scripted): %s\n", r.headline.c_str());
    }
    {
        FakeBackend b;
        b.FillAll(assets::kEditionEur);
        ResultText r = DropResult(renderer, b, translatedInPlace(""));
        Check(r.good && r.headline == "Language added",
              "import headline: a disc translated in place on a ready European edition: " + r.headline);
    }
    {
        // a file it really lacks is the headline, and only that one, on a copy that is not the one just dropped
        FakeBackend b;
        ResultText r = DropResult(renderer, b, translatedInPlace("data/ui.wad"));
        CheckEq(r.headline, "1 file still missing: it is on an untranslated copy of the US Windows CD",
                "import headline: a disc translated in place that lacks one more file");
        Check(HasLine(r, "here only in translation"), "a disc translated in place lacking a file: the translation's line");
    }
}

// The game inside an InstallShield setup (ImportReport::installers, the Мир SIM compilation): said as such, never the
// other games' archive errors as the headline.
void CheckInstallerHeadline(SDL_Renderer* renderer) {
    FakeBackend b;
    ResultText r = DropResult(renderer, b, [](FakeBackend&, ImportReport& report) {
        report.installers = {"Mir SIM.iso/ThemeParkWorld"};
        report.unknownFiles = 322;
        report.containers = 4;
        for (int k = 1; k <= 3; ++k)
            report.errors.push_back("Mir SIM.iso/RCT/part" + std::to_string(k) + ".cab: cab: unsupported compression");
    });
    CheckEq(r.headline, "The game is inside an installer the launcher cannot open", "installer headline");
    Check(!r.lines.empty() && r.lines[0].compare(0, 26, "Mir SIM.iso/ThemeParkWorld") == 0 &&
              HasLine(r, "then drag in the installed game folder") &&
              HasLine(r, "Problem 1 of 3: Mir SIM.iso/RCT/part1.cab") &&
              HasLine(r, "Problem 3 of 3: Mir SIM.iso/RCT/part3.cab") && !HasLine(r, "not shown"),
          "installer: the folder, what to do, and every one of the other games' errors below");
    std::printf("installer (scripted): %s\n", r.headline.c_str());
    // a disc that has its files besides a setup (the US 2.0 CD's USENGLIS/SETUP) is the disc
    FakeBackend d;
    ResultText disc = DropResult(renderer, d, [](FakeBackend& backend, ImportReport& report) {
        backend.FillAll(assets::kEditionUsPc);
        report.written = backend.CountFiles(assets::kEditionUsPc);
        report.matched = report.written;
        report.installers = {"TPWORLD.ISO/USENGLIS/SETUP"};
    });
    Check(disc.good && disc.headline.find("installer") == std::string::npos,
          "installer: a disc with a setup is the disc");
}

// Problems on the result screen: each its own line up to three, and the count of the rest (ruplay: "3 problems in all"
// with only one of them listed).
void CheckProblemLines() {
    EditionStatus before[6];
    FakeBackend b;
    b.AllStatuses(before);
    ImportReport report;
    b.AllStatuses(report.status);
    for (int k = 1; k <= 5; ++k) report.errors.push_back("drop/part" + std::to_string(k) + ".zip: zip: bad deflate data");
    ResultText r = DescribeResult(report, before);
    CheckEq(r.headline, "Some files could not be read", "problems: nothing written");
    Check(!r.lines.empty() && r.lines.front() == report.errors[0] &&
              HasLine(r, "Problem 2 of 5: " + report.errors[1]) && HasLine(r, "Problem 3 of 5: " + report.errors[2]) &&
              !HasLine(r, report.errors[3]) && HasLine(r, "2 more problems not shown (3 of 5 shown)"),
          "problems: the first as the reason, two more listed, the rest counted");
    report.written = 12;
    report.errors.resize(4);
    r = DescribeResult(report, before);
    Check(HasLine(r, "Problem 1 of 4: " + report.errors[0]) && HasLine(r, "Problem 3 of 4: " + report.errors[2]) &&
              HasLine(r, "1 more problem not shown (3 of 4 shown)"),
          "problems: below a result, three listed and the rest counted");
    report.errors.resize(1);
    r = DescribeResult(report, before);
    Check(HasLine(r, "1 problem: " + report.errors[0]) && !HasLine(r, "Problem 1 of"), "problems: a single one");
}

void CheckLanguageUnlocks(SDL_Renderer* renderer) {
    const float width = metric::kStartWidth, height = metric::kStartHeight;
    {
        // A translation's drop (unofficial_language.h) is said as such, never as a game's missing files.
        FakeBackend b;
        FillEverything(b);
        EditionStatus before[6];
        b.AllStatuses(before);
        ImportReport report;
        b.AllStatuses(report.status);
        report.written = 350;
        report.translations = {"Russian (unofficial translation, 2000) added: text, fonts, speech"};
        ResultText r = DescribeResult(report, before);
        Check(r.good && r.headline == "Language added" &&
                  std::find(r.lines.begin(), r.lines.end(), report.translations.front()) != r.lines.end(),
              "language result: an added translation is the headline and its line");
        report.written = 0;
        report.alreadyThere = 350;
        report.translations = {"Russian (unofficial translation, 2000) was already added"};
        CheckEq(DescribeResult(report, before).headline, "Nothing new: this language is already added",
                "language result: a second drop");
        report.alreadyThere = 0;
        report.translations.clear();
        report.errors = {std::string("ru.zip: ") + kLanguagePackRefused + "missing glyph fonts: MENUMED.bf4"};
        r = DescribeResult(report, before);
        Check(!r.good && r.headline == "Language not added" && !r.lines.empty() && r.lines.front() == report.errors.front(),
              "language result: a refused translation says why");
        // Text tables that are no translation are said, never passed over (tpw-port #128); a disc's own are not.
        report.errors.clear();
        report.unknownFiles = 62;
        report.notTranslations = {"Languages.zip: The text files in American are in English, the game's own language "
                                  "(another version of the game's text), so they are not a translation"};
        const std::string note = report.notTranslations.front() + ".";
        r = DescribeResult(report, before);
        Check(!r.good && r.headline == "No translation found" && HasLine(r, note),
              "language result: text tables that are no translation say why");
        report.written = 12;
        r = DescribeResult(report, before);
        Check(r.headline != "No translation found" && HasLine(r, note),
              "language result: with other files put in place, the text tables are still said");
        report.written = 0;
        report.alreadyThere = 500;
        report.matched = 100000;
        r = DescribeResult(report, before);
        Check(!HasLine(r, note), "language result: a disc's own text tables are not said");
        report.alreadyThere = report.matched = 0;
        report.notTranslations.clear();
        // A program, such as a translation's installer, is named and never run: the player is told to unpack it.
        report.unknownFiles = 1;
        report.programs = {"RussianSetup.exe"};
        r = DescribeResult(report, before);
        Check(!r.good && r.headline == "The launcher does not run programs" && r.lines.size() >= 2 &&
                  r.lines[0].rfind("RussianSetup.exe is a program", 0) == 0 && r.lines[1].rfind("Unpack it first", 0) == 0,
              "language result: a program is named and the player told to unpack it");
    }
    auto frames = [&](LauncherUi& ui, int n = 2) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto click = [&](LauncherUi& ui, const Rect& r) {
        Check(r.w > 0, "language unlock: a visible action");
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(ui, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        frames(ui, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        frames(ui, 1);
    };
    for (const bool unofficial : {false, true}) {
        FakeBackend b;
        FillEverything(b);
        assets::LanguageStatus language = Language(unofficial ? "Russian" : "French");
        language.unofficial = unofficial;
        language.description = unofficial ? "Russian (unofficial translation, 2000)" : "";
        language.changes = "text, fonts, speech";
        auto queue = [&] {
            FakeBackend::Script script;
            script.finish = [language](FakeBackend& backend, ImportReport& report) {
                backend.languages = {language};
                report.languages = backend.languages;
            };
            b.Queue(std::move(script));
        };
        LauncherUi ui(renderer, b);
        frames(ui);
        Check(!ui.LanguageOfferOpen(), "language unlock: no offer on startup");
        queue();
        ui.OfferPaths({"synthetic-language.zip"});
        frames(ui);
        Check(ui.LanguageOfferOpen(), "language unlock: a newly usable language offers a switch");
        Check(ui.LanguageSwitchRect().Bottom() < height && ui.LanguageNotNowRect().x >= 0,
              "language unlock: both actions fit in the starting window");
        const auto choices = ui.LanguageChoicesFor(1);
        Check((choices.back().shown.find(kUnofficialSuffix) != std::string::npos) == unofficial,
              "language unlock: unofficial label only on unofficial language");
        click(ui, ui.LanguageNotNowRect());
        Check(!ui.LanguageOfferOpen() && b.Setting(kLanguageUsKey).empty() && b.Setting(kLanguageEurKey).empty(),
              "language unlock: Not now preserves both choices");
        queue();
        ui.OfferPaths({"synthetic-language.zip"});
        frames(ui);
        Check(!ui.LanguageOfferOpen(), "language unlock: a repeated drop does not offer the same unlock");
        b.languages.clear();
        queue();
        ui.OfferPaths({"synthetic-language.zip"});
        frames(ui);
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.key = SDLK_ESCAPE;
        ui.HandleEvent(escape);
        frames(ui);
        Check(!ui.LanguageOfferOpen() && ui.CurrentScreen() == LauncherUi::Screen::Result && b.Setting(kLanguageEurKey).empty(),
              "language unlock: Escape dismisses the offer and leaves the result usable");
        b.languages.clear();
        queue();
        ui.OfferPaths({"synthetic-language.zip"});
        frames(ui);
        b.saveFailureKey = kLanguageEurKey;
        click(ui, ui.LanguageSwitchRect());
        Check(ui.LanguageOfferOpen() && b.Setting(kLanguageUsKey) == language.name && b.Setting(kLanguageEurKey).empty(),
              "language unlock: failed save keeps the offer open and preserves the unsaved edition");
        b.saveFailureKey.clear();
        click(ui, ui.LanguageSwitchRect());
        Check(!ui.LanguageOfferOpen() && b.Setting(kLanguageUsKey) == language.name &&
                  b.Setting(kLanguageEurKey) == language.name,
              "language unlock: Switch now keeps the choice for both editions");
        CheckEq(LanguageUnlockedText(language),
                unofficial ? "You unlocked Russian (Unofficial)! Switch now?" : "You unlocked French! Switch now?",
                "language unlock: prompt wording");
        assets::LanguageStatus french;
        french.name = "French";
        CheckEq(LanguageUnlockedText(french), "You unlocked French! Switch now?",
                "language unlock: an official language by its English name");
        assets::LanguageStatus american;
        american.name = "Unofficial-American";
        american.unofficial = true;
        CheckEq(LanguageUnlockedText(american), "You unlocked American English (Unofficial)! Switch now?",
                "language unlock: an unofficial edition language");
        Check(LanguageChangesText(language).find("text, fonts and speech") != std::string::npos &&
                  LanguageChangesText(language).find("game files are unchanged") != std::string::npos,
              "language unlock: warning explains the actual changes and game files");
    }
    for (const bool aborted : {false, true}) {
        FakeBackend b;
        LauncherUi ui(renderer, b);
        FakeBackend::Script script;
        script.holdOpen = !aborted;
        script.finish = [aborted](FakeBackend& backend, ImportReport& report) {
            backend.languages = {Language("French")};
            report.aborted = aborted;
        };
        b.Queue(std::move(script));
        ui.OfferPaths({"synthetic-language.zip"});
        ui.OfferPaths({"queued-language.zip"});
        if (!aborted) b.Cancel();
        frames(ui);
        Check(!ui.LanguageOfferOpen() && b.Started().size() == 1 && ui.CurrentScreen() == LauncherUi::Screen::Result,
              "language unlock: cancellation or abort drops queued imports and offers no switch");
    }
    {
        FakeBackend b;
        LauncherUi ui(renderer, b);
        FakeBackend::Script first;
        first.holdOpen = true;
        first.finish = [](FakeBackend& backend, ImportReport&) { backend.languages = {Language("French")}; };
        FakeBackend::Script second;
        second.finish = [](FakeBackend& backend, ImportReport&) { backend.languages.push_back(Language("German")); };
        b.Queue(std::move(first));
        b.Queue(std::move(second));
        ui.OfferPaths({"first-language.zip"});
        ui.OfferPaths({"second-language.zip"});
        frames(ui);
        Check(!ui.LanguageOfferOpen(), "language unlock: no prompt while a queued round is running");
        b.Release();
        frames(ui, 3);
        Check(ui.LanguageOfferOpen() && b.Started().size() == 2, "language unlock: queued round offers its first language");
        click(ui, ui.LanguageNotNowRect());
        Check(ui.LanguageOfferOpen(), "language unlock: the second language gets its own offer");
        click(ui, ui.LanguageSwitchRect());
        Check(!ui.LanguageOfferOpen() && b.Setting(kLanguageEurKey) == "German",
              "language unlock: the queued second offer selects the second language");
    }
    CheckEq(LanguageShownName("Unofficial-English"), "English", "language unlock: generic pack shows its language name");
}

// The Settings box's Stereo panning switch (tpw-port PR #19): off when launcher.ini has no key (the original's centred sounds),
// a click keeps "1", a second click "0", and a launcher.ini with "1" shows it on.
void CheckSoundPanSwitch(SDL_Renderer* renderer) {
    FakeBackend b;
    LauncherUi ui(renderer, b);
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto click = [&] {
        const Rect r = ui.SoundPanRect();
        const float x = r.CentreX(), y = r.CentreY();
        ui.HandleEvent(MotionEvent(x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(1);
    };
    ui.ShowSettings(true);
    frames(1);
    Check(ui.SoundPanRect().w > 0, "sound panning: the switch is in the Settings box");
    CheckEq(b.Setting(kSoundPanKey), "", "sound panning: nothing is kept until the player chooses");
    click();
    CheckEq(b.Setting(kSoundPanKey), "1", "sound panning: a click turns it on");
    click();
    CheckEq(b.Setting(kSoundPanKey), "0", "sound panning: a second click turns it off");
    b.settings[kSoundPanKey] = "1";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    const Rect r = again.SoundPanRect();
    again.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
    again.Frame(kDt, width, height, 1);
    again.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
    again.Frame(kDt, width, height, 1);
    again.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
    again.Frame(kDt, width, height, 1);
    CheckEq(b.Setting(kSoundPanKey), "0", "sound panning: a launcher.ini with 1 shows it on, so one click turns it off");
}

// The Settings box's Show Ride Badges switch (launcher_ui.h kRideBadgesKey): with the port's fixes, on when launcher.ini has
// no key (the maintainer's approved default), a click keeps "0" (no tags), a second click "1", and a launcher.ini with "0" shows it off;
// the OFF build has no such row, so its game never has a tag.
void CheckRideBadgesSwitch(SDL_Renderer* renderer) {
    FakeBackend b;
    LauncherUi ui(renderer, b);
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto frames = [&](LauncherUi& u, int n) {
        for (int i = 0; i < n; ++i) u.Frame(kDt, width, height, 1);
    };
    auto click = [&](LauncherUi& u) {
        const Rect r = u.RideBadgesRect();
        const float x = r.CentreX(), y = r.CentreY();
        u.HandleEvent(MotionEvent(x, y));
        frames(u, 1);
        u.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(u, 1);
        u.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(u, 1);
    };
    ui.ShowSettings(true);
    frames(ui, 1);
    if (!kRideBadgesRow) {
        Check(ui.RideBadgesRect().w == 0, "ride badges: the OFF build has no switch");
        CheckEq(b.Setting(kRideBadgesKey), "", "ride badges: the OFF build keeps nothing");
        return;
    }
    Check(ui.RideBadgesRect().w > 0, "ride badges: the switch is in the Settings box");
    CheckEq(b.Setting(kRideBadgesKey), "", "ride badges: nothing is kept until the player chooses");
    click(ui);
    CheckEq(b.Setting(kRideBadgesKey), "0", "ride badges: on by default, so a click turns it off");
    click(ui);
    CheckEq(b.Setting(kRideBadgesKey), "1", "ride badges: a second click turns it on");
    b.settings[kRideBadgesKey] = "0";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    frames(again, 1);
    click(again);
    CheckEq(b.Setting(kRideBadgesKey), "1", "ride badges: a launcher.ini with 0 shows it off, so one click turns it on");
}

// The Settings box's Hide lightning flash switch (launcher_ui.h kHideLightningFlashKey): with the port's fixes, off when
// launcher.ini has no key (the original's flash), below Show Ride Badges, a click keeps "1", a second click "0", the box's
// height counts the row, and a launcher.ini with "1" shows it on; the OFF build has no such row, so its game keeps the flash.
void CheckLightningFlashSwitch(SDL_Renderer* renderer) {
    FakeBackend b;
    LauncherUi ui(renderer, b);
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto frames = [&](LauncherUi& u, int n) {
        for (int i = 0; i < n; ++i) u.Frame(kDt, width, height, 1);
    };
    auto click = [&](LauncherUi& u) {
        const Rect r = u.LightningFlashRect();
        const float x = r.CentreX(), y = r.CentreY();
        u.HandleEvent(MotionEvent(x, y));
        frames(u, 1);
        u.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(u, 1);
        u.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(u, 1);
    };
    ui.ShowSettings(true);
    frames(ui, 1);
    if (!kLightningFlashRow) {
        Check(ui.LightningFlashRect().w == 0, "lightning flash: the OFF build has no switch");
        CheckEq(b.Setting(kHideLightningFlashKey), "", "lightning flash: the OFF build keeps nothing");
        return;
    }
    Check(ui.LightningFlashRect().w > 0, "lightning flash: the switch is in the Settings box");
    Check(ui.LightningFlashRect().y > ui.RideBadgesRect().y, "lightning flash: below Show Ride Badges");
    CheckEq(b.Setting(kHideLightningFlashKey), "", "lightning flash: nothing is kept until the player chooses");
    click(ui);
    CheckEq(b.Setting(kHideLightningFlashKey), "1", "lightning flash: off by default, so a click hides the flash");
    CheckEq(b.Setting(kRideBadgesKey), "", "lightning flash: the click is not Show Ride Badges'");
    click(ui);
    CheckEq(b.Setting(kHideLightningFlashKey), "0", "lightning flash: a second click shows it again");
    const float counted = ui.SettingsBodyCounted(), drawn = ui.SettingsBodyDrawn();
    std::printf("lightning flash: the body counted %.2f points, drawn %.2f\n", counted, drawn);
    Check(drawn > 0 && counted - drawn > -0.5f && counted - drawn < 0.5f, "lightning flash: the box's height counts the row");
    b.settings[kHideLightningFlashKey] = "1";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    frames(again, 1);
    click(again);
    CheckEq(b.Setting(kHideLightningFlashKey), "0", "lightning flash: a launcher.ini with 1 shows it on, so one click turns it off");
}

// The Settings box's Game options section (settings_game.cpp): none without the game's settings, every row of the Options
// panel with them, nothing written by opening it, a change in the file at once and in no launcher.ini key, the game's
// change shown when the window comes back, and nothing changed while the game holds the folder or of a file that does not read.
void CheckGameOptions(SDL_Renderer* renderer) {
    namespace fs = std::filesystem;
    const float width = 1100, height = 3400;   // tall enough for the whole box
    auto number = [](int got, int want, const std::string& what) { CheckEq(std::to_string(got), std::to_string(want), what); };

    {
        FakeBackend b;
        LauncherUi ui(renderer, b);
        ui.ShowSettings(true);
        ui.Frame(kDt, width, height, 1);
        Check(ui.GameOptionRect(GameOption::Advisor).w == 0, "game options: none without the game's settings (the original)");
        Check(ui.GameEditionRect().w == 0, "game options: no edition row without them");
    }

    GameOptionsFolder folder("box");
    FakeBackend b;
    LauncherUi ui(renderer, b);
    ui.SetGameSettings(folder.source);
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto clickAt = [&](float x, float y) {
        ui.HandleEvent(MotionEvent(x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(1);
    };
    auto click = [&](GameOption option) {
        const Rect r = ui.GameOptionRect(option);
        clickAt(r.CentreX(), r.CentreY());
    };
    // The choice'th of `count` side by side choices.
    auto choose = [&](const Rect& r, int choice, int count) {
        clickAt(r.x + r.w * (static_cast<float>(choice) + 0.5f) / static_cast<float>(count), r.CentreY());
    };
    auto drag = [&](GameOption option, float toFraction) {
        const Rect r = ui.GameOptionRect(option);
        const float y = r.CentreY(), fromX = r.CentreX(), toX = r.x + r.w * toFraction;
        ui.HandleEvent(MotionEvent(fromX, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, fromX, y));
        frames(1);
        ui.HandleEvent(MotionEvent(toX, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, toX, y));
        frames(1);
    };
    auto windowBack = [&] {
        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        ui.HandleEvent(event);
        frames(1);
    };

    // Opening: the defaults, and no file made.
    folder.AddPlayer(1, "1Ann");
    const std::vector<uint8_t> annBefore = GameOptionsFolder::Load(folder.Player(1, "1Ann"));
    ui.ShowSettings(true);
    frames(2);
    for (int option = 0; option < static_cast<int>(GameOption::Count); ++option)
        Check(ui.GameOptionRect(static_cast<GameOption>(option)).w > 0, "game options: row " + std::to_string(option) + " is in the box");
    Check(ui.GameEditionRect().w > 0 && ui.GameShapeRect().w > 0 && ui.GamePlayerRect().w > 0, "game options: edition, shape and player rows");
    number(ui.GameEdition(), 1, "game options: the edition chosen to play");
    Check(ui.GameView().configState == GameFileState::Missing, "game options: no Config.tcf yet");
    number(ui.GameView().config.soundQuality, 75, "game options: the game's first Audio quality");
    number(ui.GameView().player, 0, "game options: the only player");
    Check(!fs::exists(folder.Config(1)), "game options: opening the box makes no Config.tcf");
    Check(GameOptionsFolder::Load(folder.Player(1, "1Ann")) == annBefore, "game options: opening the box changes no player");
    std::printf("the box's height is the rows drawn: the body counted %.3f points, drawn %.3f\n", ui.SettingsBodyCounted(),
                ui.SettingsBodyDrawn());
    Check(ui.SettingsBodyDrawn() > 0 && std::fabs(ui.SettingsBodyCounted() - ui.SettingsBodyDrawn()) < 0.5f,
          "game options: the box's height is the rows drawn");
    const size_t keptKeys = b.settings.size();

    // A toggle of the player's: its byte, and only that; no Config.tcf for it.
    click(GameOption::Advisor);
    std::vector<uint8_t> ann = GameOptionsFolder::Load(folder.Player(1, "1Ann"));
    number(ann[25 + 32], 0, "game options: a click turns Advisor off in gms.dat");
    ann[25 + 32] = 1;
    Check(ann == annBefore, "game options: nothing else of gms.dat changed");
    Check(!ui.GameView().options.advisor, "game options: the box shows Advisor off");
    Check(!fs::exists(folder.Config(1)), "game options: a player's option makes no Config.tcf");

    // A choice of Config.tcf's: makes the game's file from its defaults, that one number changed.
    choose(ui.GameOptionRect(GameOption::GraphicsQuality), 0, 3);
    GameConfig config;
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: Graphics quality makes the file");
    number(config.detail, 0, "game options: Low kept");
    number(config.soundQuality, 75, "game options: the game's Audio quality in the new file");
    number(config.movie.volume, 100, "game options: the game's Movie volume in the new file");

    // The sliders: a volume, Audio quality, and the Screen resolution's stops and shapes.
    drag(GameOption::SfxVolume, 0.25f);
    const int sfx = ui.GameView().options.sfx.volume;
    Check(sfx > 15 && sfx < 35, "game options: Sound effects volume dragged to a quarter");
    PlayerOptions options;
    Check(ParsePlayerOptions(GameOptionsFolder::Load(folder.Player(1, "1Ann")), options), "game options: gms.dat still reads");
    number(options.sfx.volume, sfx, "game options: the file has it");
    click(GameOption::SfxOn);
    Check(ParsePlayerOptions(GameOptionsFolder::Load(folder.Player(1, "1Ann")), options) && !options.sfx.on, "game options: its switch");
    number(options.sfx.volume, sfx, "game options: the switch leaves the volume");
    drag(GameOption::AudioQuality, 1.5f);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.soundQuality, 100, "game options: Audio quality dragged past the end is its top");
    drag(GameOption::Resolution, -0.5f);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.resolution, 0x40000000 | 320 << 15 | 200, "game options: the first size at the screen's shape, as the game's number");
    choose(ui.GameShapeRect(), 2, 3);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.resolution, 0x40000000 | 355 << 15 | 200, "game options: the shape button keeps the height and changes the shape");
    choose(ui.GameShapeRect(), 1, 3);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.resolution, 0x40000000 | 320 << 15 | 200, "game options: and back");
    drag(GameOption::Resolution, 1.5f);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.resolution, 2, "game options: back at the size it opened at, the number the file held");

    // Rendering to Software: as the panel's button, Graphics quality comes down and High is off.
    choose(ui.GameOptionRect(GameOption::GraphicsQuality), 2, 3);
    choose(ui.GameOptionRect(GameOption::Rendering), 1, 2);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.renderer, 0, "game options: Software rendering");
    number(config.detail, 1, "game options: Graphics quality comes down with it");
    choose(ui.GameOptionRect(GameOption::GraphicsQuality), 2, 3);
    Check(ParseGameConfig(GameOptionsFolder::Load(folder.Config(1)), config), "game options: reads");
    number(config.detail, 1, "game options: no High with Software rendering");
    choose(ui.GameOptionRect(GameOption::Rendering), 0, 2);

    // Videocard is shown, and cannot be changed (the system gives the game one device).
    const std::vector<uint8_t> beforeCard = GameOptionsFolder::Load(folder.Config(1));
    choose(ui.GameOptionRect(GameOption::Videocard), 1, 2);
    Check(GameOptionsFolder::Load(folder.Config(1)) == beforeCard, "game options: Videocard does not change");
    number(static_cast<int>(b.settings.size()), static_cast<int>(keptKeys), "game options: no launcher.ini key for any of them");

    // The game writes its file while the window is away; the window coming back shows it.
    config.soundQuality = 11;
    GameOptionsFolder::Save(folder.Config(1), EncodeGameConfig(config));
    number(ui.GameView().config.soundQuality, 100, "game options: the box has what it last read");
    windowBack();
    number(ui.GameView().config.soundQuality, 11, "game options: the window back, the box has the game's");

    // A second player: the last one played first, the other chosen, its own values; a change goes to it alone.
    folder.AddPlayer(1, "2Bob");
    fs::last_write_time(folder.Player(1, "2Bob"), fs::file_time_type::clock::now() + std::chrono::hours(1));
    windowBack();
    number(static_cast<int>(ui.GameView().players.size()), 2, "game options: two players");
    CheckEq(ui.GameView().players[static_cast<size_t>(ui.GameView().player)].name, "Bob", "game options: the last one played");
    const Rect field = ui.GamePlayerRect();
    clickAt(field.CentreX(), field.CentreY());
    frames(1);
    const Rect row = ui.GamePlayerRow(0);
    Check(row.w > 0, "game options: the player list opens");
    clickAt(row.CentreX(), row.CentreY());
    CheckEq(ui.GameView().players[static_cast<size_t>(ui.GameView().player)].name, "Ann", "game options: the player chosen");
    Check(!ui.GameView().options.advisor, "game options: that player's own values");
    const std::vector<uint8_t> bobBefore = GameOptionsFolder::Load(folder.Player(1, "2Bob"));
    click(GameOption::Tutorial);
    Check(ParsePlayerOptions(GameOptionsFolder::Load(folder.Player(1, "1Ann")), options) && !options.tutorial, "game options: goes to that player");
    Check(GameOptionsFolder::Load(folder.Player(1, "2Bob")) == bobBefore, "game options: and not the other");
    windowBack();
    CheckEq(ui.GameView().players[static_cast<size_t>(ui.GameView().player)].name, "Ann", "game options: a player chosen in the box stays chosen");
    ui.ShowSettings(false);
    frames(1);
    ui.ShowSettings(true);
    frames(2);
    CheckEq(ui.GameView().players[static_cast<size_t>(ui.GameView().player)].name, "Bob", "game options: opened again, the last one played");
    clickAt(field.CentreX(), field.CentreY());
    frames(1);
    clickAt(ui.GamePlayerRow(0).CentreX(), ui.GamePlayerRow(0).CentreY());

    // While the game holds the folder: shown as running, and no row changes a file.
    {
        GameFileLock game;
        Check(game.Take(folder.source.userFolder(1)), "game options: the game's lock");
        windowBack();
        Check(ui.GameView().running, "game options: the box knows the game is running");
        const std::vector<uint8_t> annHeld = GameOptionsFolder::Load(folder.Player(1, "1Ann"));
        const std::vector<uint8_t> configHeld = GameOptionsFolder::Load(folder.Config(1));
        click(GameOption::Advisor);
        drag(GameOption::MusicVolume, 0.1f);
        drag(GameOption::AudioQuality, 0.1f);
        drag(GameOption::Resolution, 0.5f);
        choose(ui.GameOptionRect(GameOption::Rendering), 1, 2);
        Check(GameOptionsFolder::Load(folder.Player(1, "1Ann")) == annHeld, "game options: no player's file written while the game runs");
        Check(GameOptionsFolder::Load(folder.Config(1)) == configHeld, "game options: no Config.tcf written while the game runs");
    }
    windowBack();
    Check(!ui.GameView().running, "game options: the game gone, the rows work again");

    // A file that does not read: left as it is, and said so.
    std::vector<uint8_t> cut = GameOptionsFolder::Load(folder.Config(1));
    cut.resize(10);
    GameOptionsFolder::Save(folder.Config(1), cut);
    windowBack();
    Check(ui.GameView().configState == GameFileState::Damaged, "game options: a cut Config.tcf is seen");
    choose(ui.GameOptionRect(GameOption::GraphicsQuality), 0, 3);
    drag(GameOption::AudioQuality, 0.5f);
    Check(GameOptionsFolder::Load(folder.Config(1)) == cut, "game options: and left as it was");

    // The other edition: its own folder, its own defaults, its only state.
    choose(ui.GameEditionRect(), 0, 2);
    number(ui.GameEdition(), 0, "game options: the other edition");
    Check(ui.GameView().configState == GameFileState::Missing && ui.GameView().player == -1, "game options: its own files, none yet");
    click(GameOption::Advisor);
    Check(!fs::exists(folder.source.userFolder(0)), "game options: no player, so a player's option writes nothing");
    std::printf("the height again: the body counted %.3f points, drawn %.3f\n", ui.SettingsBodyCounted(),
                ui.SettingsBodyDrawn());
    Check(ui.SettingsBodyDrawn() > 0 && std::fabs(ui.SettingsBodyCounted() - ui.SettingsBodyDrawn()) < 0.5f,
          "game options: the height again");
}

// The Settings box's Several keys at once switch (reported by Addable13): off when launcher.ini has no key (the original's
// one key at a time), a click keeps "1", a second click "0", and a launcher.ini with "1" shows it on.
void CheckSeveralKeysSwitch(SDL_Renderer* renderer) {
    FakeBackend b;
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto click = [&](LauncherUi& ui) {
        const Rect r = ui.SeveralKeysRect();
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        ui.Frame(kDt, width, height, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, width, height, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, width, height, 1);
    };
    LauncherUi ui(renderer, b);
    ui.ShowSettings(true);
    ui.Frame(kDt, width, height, 1);
    Check(ui.SeveralKeysRect().w > 0, "several keys: the switch is in the Settings box");
    CheckEq(b.Setting(kSeveralKeysKey), "", "several keys: nothing is kept until the player chooses");
    click(ui);
    CheckEq(b.Setting(kSeveralKeysKey), "1", "several keys: a click turns it on");
    click(ui);
    CheckEq(b.Setting(kSeveralKeysKey), "0", "several keys: a second click turns it off");
    b.settings[kSeveralKeysKey] = "1";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    click(again);
    CheckEq(b.Setting(kSeveralKeysKey), "0", "several keys: a launcher.ini with 1 shows it on, so one click turns it off");
}

// The Settings box's Free camera switch (launcher_ui.h kFreeCameraKey): with the port's fixes, off when launcher.ini has no
// key and its settings hidden; a click keeps "1" and shows them (Two-finger swipe first: it zooms unless "move" is kept,
// its first choice keeps "move" and its second "zoom"),
// and the box's height counts them; a second click "0" hides them again. The OFF build has no such row. The sliders' values
// are kept as multipliers (FreeQuarters).
void CheckFreeCameraSwitch(SDL_Renderer* renderer) {
    Check(FreeSwipeZooms("") && FreeSwipeZooms("zoom") && !FreeSwipeZooms("move"),
          "free camera: Two-finger swipe zooms unless move is kept");
    CheckEq(std::to_string(FreeQuarters("")), "4", "free camera: an absent multiplier is 1x");
    CheckEq(std::to_string(FreeQuarters("0.25")), "1", "free camera: 0.25x is a quarter");
    CheckEq(std::to_string(FreeQuarters("4")), "16", "free camera: 4x is sixteen quarters");
    CheckEq(std::to_string(FreeQuarters("9")), "4", "free camera: a multiplier out of range is 1x");
    CheckEq(std::to_string(FreeQuarters("x")), "4", "free camera: no number is 1x");
    CheckEq(FreeQuartersText(5), "1.25", "free camera: five quarters are kept as 1.25");
    CheckEq(FreeQuartersText(16), "4", "free camera: sixteen as 4");
    FakeBackend b;
    const float width = 1100, height = 3000;   // tall enough for the whole box
    auto clickAt = [&](LauncherUi& ui, float x, float y) {
        ui.HandleEvent(MotionEvent(x, y));
        ui.Frame(kDt, width, height, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        ui.Frame(kDt, width, height, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        ui.Frame(kDt, width, height, 1);
    };
    // The box grows or shrinks with the settings and is centred again at the next frame: one more before reading it.
    auto click = [&](LauncherUi& ui) {
        clickAt(ui, ui.FreeCameraRect().CentreX(), ui.FreeCameraRect().CentreY());
        ui.Frame(kDt, width, height, 1);
    };
    auto bodyCounted = [](LauncherUi& ui, const char* what) {
        const float counted = ui.SettingsBodyCounted(), drawn = ui.SettingsBodyDrawn();
        std::printf("free camera (%s): the body counted %.2f points, drawn %.2f\n", what, counted, drawn);
        Check(drawn > 0 && counted - drawn > -0.5f && counted - drawn < 0.5f,
              std::string("free camera: the box's height counts its rows, ") + what);
    };
    LauncherUi ui(renderer, b);
    ui.ShowSettings(true);
    ui.Frame(kDt, width, height, 1);
    if (!kFreeCameraRow) {
        Check(ui.FreeCameraRect().w == 0, "free camera: the OFF build has no switch");
        return;
    }
    Check(ui.FreeCameraRect().w > 0, "free camera: the switch is in the Settings box");
    Check(ui.FreeSwipeRect().w == 0, "free camera: off, its settings are hidden");
    CheckEq(b.Setting(kFreeCameraKey), "", "free camera: nothing is kept until the player chooses");
    bodyCounted(ui, "off");
    click(ui);
    CheckEq(b.Setting(kFreeCameraKey), "1", "free camera: a click turns it on");
    Check(ui.FreeSwipeRect().w > 0 && ui.FreeSwipeRect().y > ui.FreeCameraRect().y,
          "free camera: on, its settings show below it");
    bodyCounted(ui, "on");
    const Rect swipe = ui.FreeSwipeRect();
    clickAt(ui, swipe.x + swipe.w * 0.25f, swipe.CentreY());
    CheckEq(b.Setting(kFreeSwipeKey), "move", "free camera: Two-finger swipe's first choice keeps move");
    clickAt(ui, swipe.x + swipe.w * 0.75f, swipe.CentreY());
    CheckEq(b.Setting(kFreeSwipeKey), "zoom", "free camera: and its second zoom");
    // Gamepad (kFreeGamepadKey, TPW_PORT_FIX gamepad): on with nothing kept, a click keeps "0", a second "1".
    Check(ui.FreeGamepadRect().w > 0 && ui.FreeGamepadRect().y > swipe.y, "free camera: its Gamepad switch shows below");
    CheckEq(b.Setting(kFreeGamepadKey), "", "free camera: Gamepad keeps nothing until the player chooses");
    clickAt(ui, ui.FreeGamepadRect().CentreX(), ui.FreeGamepadRect().CentreY());
    CheckEq(b.Setting(kFreeGamepadKey), "0", "free camera: Gamepad is on by default, a click turns it off");
    clickAt(ui, ui.FreeGamepadRect().CentreX(), ui.FreeGamepadRect().CentreY());
    CheckEq(b.Setting(kFreeGamepadKey), "1", "free camera: a second click on again");
    click(ui);
    CheckEq(b.Setting(kFreeCameraKey), "0", "free camera: a second click turns it off");
    Check(ui.FreeSwipeRect().w == 0 && ui.FreeGamepadRect().w == 0, "free camera: off again, its settings are hidden");
    b.settings[kFreeCameraKey] = "1";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    Check(again.FreeSwipeRect().w > 0, "free camera: a launcher.ini with 1 shows it on, with its settings");
}

// The Settings box's W A S D move the camera switch (launcher_ui.h kWasdCameraKey): off when launcher.ini has no key (the
// original's keys), a click keeps "1", a second click "0", and a launcher.ini with "1" shows it on.
void CheckWasdCameraSwitch(SDL_Renderer* renderer) {
    FakeBackend b;
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto click = [&](LauncherUi& ui) {
        const Rect r = ui.WasdCameraRect();
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        ui.Frame(kDt, width, height, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, width, height, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, width, height, 1);
    };
    LauncherUi ui(renderer, b);
    ui.ShowSettings(true);
    ui.Frame(kDt, width, height, 1);
    Check(ui.WasdCameraRect().w > 0, "wasd camera: the switch is in the Settings box");
    Check(ui.WasdCameraRect().y > ui.SeveralKeysRect().y, "wasd camera: below Several keys at once");
    CheckEq(b.Setting(kWasdCameraKey), "", "wasd camera: nothing is kept until the player chooses");
    click(ui);
    CheckEq(b.Setting(kWasdCameraKey), "1", "wasd camera: a click turns it on");
    CheckEq(b.Setting(kSeveralKeysKey), "", "wasd camera: the click is not Several keys at once's");
    click(ui);
    CheckEq(b.Setting(kWasdCameraKey), "0", "wasd camera: a second click turns it off");
    const float counted = ui.SettingsBodyCounted(), drawn = ui.SettingsBodyDrawn();
    std::printf("wasd camera: the body counted %.2f points, drawn %.2f\n", counted, drawn);
    Check(drawn > 0 && counted - drawn > -0.5f && counted - drawn < 0.5f, "wasd camera: the box's height counts the row");
    b.settings[kWasdCameraKey] = "1";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    click(again);
    CheckEq(b.Setting(kWasdCameraKey), "0", "wasd camera: a launcher.ini with 1 shows it on, so one click turns it off");
}

// The Settings box's Online server field (launcher_ui.h kOnlineServerKey, widgets.h TextField): empty by default with
// the automatic address as its hint (the found one when launcher.ini has it, else the built-in one); a click edits it,
// typed text is kept in launcher.ini as it changes, Backspace erases, only printable ASCII and 253 characters at most
// are taken, Return or a click elsewhere ends the editing, and Escape while editing ends it without closing the box.
void CheckOnlineServerField(SDL_Renderer* renderer) {
    FakeBackend b;
    LauncherUi ui(renderer, b);
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto click = [&](float x, float y) {
        ui.HandleEvent(MotionEvent(x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(1);
    };
    auto type = [&](const char* text) {
        SDL_Event e{};
        e.type = SDL_EVENT_TEXT_INPUT;
        e.text.text = text;
        ui.HandleEvent(e);
        frames(1);
    };
    auto key = [&](SDL_Keycode code) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = code;
        ui.HandleEvent(e);
        frames(1);
    };
    ui.ShowSettings(true);
    frames(1);
    const Rect field = ui.OnlineServerRect();
    Check(field.w > 0 && field.Bottom() < height, "online server: the field is in the Settings box");
    CheckEq(ui.OnlineServerHint(), "themedecompworld.net", "online server: the hint is the built-in address");
    type("192.0.2.1");
    Check(b.settings.count(kOnlineServerKey) == 0, "online server: typing before a click goes nowhere");

    click(field.CentreX(), field.CentreY());
    Check(ui.OnlineServerEditing(), "online server: a click edits the field");
    type("127.0.0.1");
    CheckEq(b.Setting(kOnlineServerKey), "127.0.0.1", "online server: typed text is kept");
    key(SDLK_BACKSPACE);
    CheckEq(b.Setting(kOnlineServerKey), "127.0.0.", "online server: Backspace erases");
    type("2\xc3\xa9\t");
    CheckEq(b.Setting(kOnlineServerKey), "127.0.0.2", "online server: only printable ASCII is taken");
    key(SDLK_RETURN);
    Check(!ui.OnlineServerEditing(), "online server: Return ends the editing");
    type("9");
    CheckEq(b.Setting(kOnlineServerKey), "127.0.0.2", "online server: typing after Return goes nowhere");

    click(field.CentreX(), field.CentreY());
    const std::string longest(300, 'a');
    type(longest.c_str());
    CheckEq(std::to_string(b.Setting(kOnlineServerKey).size()), "253", "online server: 253 characters at most");
    click(20, 20);
    Check(!ui.OnlineServerEditing(), "online server: a click elsewhere ends the editing");

    click(field.CentreX(), field.CentreY());
    for (int i = 0; i < 260; ++i) key(SDLK_BACKSPACE);
    CheckEq(b.Setting(kOnlineServerKey), "", "online server: erased, empty again (automatic)");
    key(SDLK_ESCAPE);
    Check(!ui.OnlineServerEditing() && ui.OnlineServerRect().w > 0,
          "online server: Escape ends the editing and leaves the box open");
    key(SDLK_ESCAPE);
    Check(ui.OnlineServerRect().w == 0, "online server: a second Escape closes the box");

    b.settings[kOnlineServerFoundKey] = "192.0.2.7";
    b.settings[kOnlineServerKey] = "my.own.server";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    CheckEq(again.OnlineServerHint(), "192.0.2.7", "online server: the hint is the address read from online.txt");
    CheckEq(b.Setting(kOnlineServerKey), "my.own.server", "online server: a launcher.ini value is shown, not changed");
}

// The Settings box's Frame rate limit slider: Monitor when launcher.ini has no key, nothing kept until the player lets go
// of it, its left end the lowest limit (30), its right end the monitor's refresh rate (60 here, with no window to ask),
// which is Monitor ("0"); a launcher.ini limit above the top is kept as it is until the slider moves; and what
// FrameRateSetting accepts.
void CheckFrameRateSlider(SDL_Renderer* renderer) {
    auto checkRate = [](int got, int want, const std::string& what) {
        CheckEq(std::to_string(got), std::to_string(want), what);
    };
    FakeBackend b;
    LauncherUi ui(renderer, b);
    const float width = 1100, height = 2400;   // tall enough for the whole box
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto drag = [&](float fromX, float toX) {
        const float y = ui.FrameRateRect().CentreY();
        const std::string kept = b.Setting(kFrameRateKey);
        ui.HandleEvent(MotionEvent(fromX, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, fromX, y));
        frames(1);
        ui.HandleEvent(MotionEvent(toX, y));
        frames(1);
        CheckEq(b.Setting(kFrameRateKey), kept, "frame rate: nothing is kept while the button is held");
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, toX, y));
        frames(1);
    };
    ui.ShowSettings(true);
    frames(1);
    const Rect r = ui.FrameRateRect();
    Check(r.w > 0, "frame rate: the slider is in the Settings box");
    checkRate(ui.FrameRateChoice(), 0, "frame rate: Monitor when launcher.ini has no key");
    checkRate(ui.FrameRateHighest(), 60, "frame rate: the top is 60 when the monitor's refresh rate is unknown");
    CheckEq(b.Setting(kFrameRateKey), "", "frame rate: nothing is kept until the player chooses");
    drag(r.Right() - 2, r.x - 40);
    CheckEq(b.Setting(kFrameRateKey), "30", "frame rate: dragged past the left end keeps the lowest limit");
    checkRate(ui.FrameRateChoice(), 30, "frame rate: the slider shows the lowest limit");
    drag(r.x + 2, r.CentreX());
    const int middle = ui.FrameRateChoice();
    Check(middle > kFrameRateLowest && middle < 60, "frame rate: dragged to the middle, a limit between the ends");
    CheckEq(b.Setting(kFrameRateKey), std::to_string(middle), "frame rate: the middle's limit is kept");
    drag(r.CentreX(), r.Right() + 40);
    CheckEq(b.Setting(kFrameRateKey), "0", "frame rate: dragged past the right end keeps Monitor");
    checkRate(ui.FrameRateChoice(), 0, "frame rate: the slider shows Monitor");

    b.settings[kFrameRateKey] = "240";
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    again.Frame(kDt, width, height, 1);
    checkRate(again.FrameRateChoice(), 240, "frame rate: a limit above the monitor's is kept as launcher.ini has it");
    CheckEq(b.Setting(kFrameRateKey), "240", "frame rate: showing it at the top writes nothing");

    checkRate(FrameRateSetting(""), 0, "frame rate: absent is Monitor");
    checkRate(FrameRateSetting("0"), 0, "frame rate: 0 is Monitor");
    checkRate(FrameRateSetting("29"), 0, "frame rate: below the lowest is Monitor");
    checkRate(FrameRateSetting("30"), 30, "frame rate: the lowest is a limit");
    checkRate(FrameRateSetting("144"), 144, "frame rate: 144 is a limit");
    checkRate(FrameRateSetting("-60"), 0, "frame rate: a sign is not a limit");
    checkRate(FrameRateSetting("60fps"), 0, "frame rate: words are not a limit");
    checkRate(FrameRateSetting("99999"), 0, "frame rate: five digits are not a limit");
}

// The Settings box's Renderer row, for the Vulkan renderer of tpw-port PR #83 by adds39939: on Linux only (kRendererRow;
// the test shows it on every system), OpenGL when launcher.ini has no key (the default, the original's API), nothing
// kept until the player chooses, a click on Vulkan keeps "vulkan", one on OpenGL "opengl", and a launcher.ini with
// "vulkan" shows Vulkan.
void CheckRendererRow(SDL_Renderer* renderer) {
    FakeBackend b;
    const float width = 1100, height = 2400;   // tall enough for the whole box
    {
        LauncherUi plain(renderer, b);
        plain.ShowSettings(true);
        plain.Frame(kDt, width, height, 1);
        Check((plain.RendererRect().w > 0) == kRendererRow, "renderer: the row is in the Settings box on Linux only");
    }
    LauncherUi ui(renderer, b);
    ui.ShowRendererRow(true);
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
    };
    auto click = [&](int segment) {   // 0 the OpenGL half, 1 the Vulkan half
        const Rect r = ui.RendererRect();
        const float x = r.x + r.w * (segment ? 0.75f : 0.25f), y = r.CentreY();
        ui.HandleEvent(MotionEvent(x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(1);
    };
    ui.ShowSettings(true);
    frames(1);
    Check(ui.RendererRect().w > 0, "renderer: the row is in the Settings box when shown");
    Check(ui.RendererChoice() == 0, "renderer: OpenGL by default");
    Check(ui.RendererRect().Bottom() <= ui.InterfaceSizeRect().y, "renderer: the row sits above Interface size");
    CheckEq(b.Setting(kRendererKey), "", "renderer: nothing is kept until the player chooses");
    click(1);
    CheckEq(b.Setting(kRendererKey), "vulkan", "renderer: a click on Vulkan keeps vulkan");
    click(0);
    CheckEq(b.Setting(kRendererKey), "opengl", "renderer: a click on OpenGL keeps opengl");
    ui.ShowSettings(false);
    frames(1);
    Check(ui.RendererRect().w == 0, "renderer: no switch while the box is closed");
    b.settings[kRendererKey] = "vulkan";
    LauncherUi again(renderer, b);
    again.ShowRendererRow(true);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    Check(again.RendererChoice() == 1, "renderer: a launcher.ini with vulkan shows Vulkan");
}

// The Settings box's Fill Around Camera row (tpw-port issue #131, djlongy): on a Mac only (kFillNotchRow; the test shows
// it on every system), off when launcher.ini has no key (full screen below the notch, as it has always been), nothing
// kept until the player chooses, a click keeps "1", a second "0", and a launcher.ini with "1" shows it on.
void CheckFillNotchRow(SDL_Renderer* renderer) {
    FakeBackend b;
    const float width = 1100, height = 2400;   // tall enough for the whole box
    {
        LauncherUi plain(renderer, b);
        plain.ShowSettings(true);
        plain.Frame(kDt, width, height, 1);
        Check((plain.FillNotchRect().w > 0) == kFillNotchRow, "fill notch: the row is in the Settings box on a Mac only");
    }
    LauncherUi ui(renderer, b);
    ui.ShowFillNotchRow(true);
    auto frames = [&](LauncherUi& u, int n) {
        for (int i = 0; i < n; ++i) u.Frame(kDt, width, height, 1);
    };
    auto click = [&](LauncherUi& u) {
        const Rect r = u.FillNotchRect();
        const float x = r.CentreX(), y = r.CentreY();
        u.HandleEvent(MotionEvent(x, y));
        frames(u, 1);
        u.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(u, 1);
        u.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(u, 1);
    };
    ui.ShowSettings(true);
    frames(ui, 1);
    Check(ui.FillNotchRect().w > 0, "fill notch: the row is in the Settings box when shown");
    Check(!ui.FillNotchOn(), "fill notch: off by default");
    Check(ui.FillNotchRect().Bottom() <= ui.InterfaceSizeRect().y, "fill notch: the row sits above Interface size");
    CheckEq(b.Setting(kFillNotchKey), "", "fill notch: nothing is kept until the player chooses");
    click(ui);
    CheckEq(b.Setting(kFillNotchKey), "1", "fill notch: a click turns it on");
    click(ui);
    CheckEq(b.Setting(kFillNotchKey), "0", "fill notch: a second click turns it off");
    ui.ShowSettings(false);
    frames(ui, 1);
    Check(ui.FillNotchRect().w == 0, "fill notch: no switch while the box is closed");
    b.settings[kFillNotchKey] = "1";
    LauncherUi again(renderer, b);
    again.ShowFillNotchRow(true);
    again.ShowSettings(true);
    frames(again, 1);
    Check(again.FillNotchOn(), "fill notch: a launcher.ini with 1 shows it on");
}

// The Graphics section's Visitor looks row (tpw-port PR #31 by samueleagle91): the original's NUMKIDS, slot 24 of the
// options table, with the files' four values shown as the looks the game loads for them. Default until changed, nothing
// written to launcher.ini until then; in the smallest window it scrolls into the box, a click on its last choice keeps
// "3", and a new window shows that choice again.
void CheckVisitorLooks(SDL_Renderer* renderer) {
    size_t index = SamOptions().size();
    for (size_t i = 0; i < SamOptions().size(); ++i)
        if (std::string(SamOptions()[i].key) == "sam_num_kids") index = i;
    Check(index < SamOptions().size(), "visitor looks: a Graphics row for sam_num_kids");
    if (index == SamOptions().size()) return;
    const SamOption& option = SamOptions()[index];
    Check(option.slot == 24, "visitor looks: slot 24 of the options table (NUMKIDS)");
    CheckEq(option.title, "Visitor looks", "visitor looks: the row's title");
    Check(option.shown == std::vector<std::string>{"2", "4", "6", "8"}, "visitor looks: shown as 2, 4, 6 and 8");
    Check(option.values == std::vector<int>{0, 1, 2, 3}, "visitor looks: the files' values 0 to 3");
    Check(SamChoice(option, "") < 0 && SamChoice(option, "default") < 0 && SamChoice(option, "4") < 0 &&
              SamChoice(option, "3") == 3,
          "visitor looks: absent, default or not a value keeps the detail level's own");

    FakeBackend b;
    const float width = metric::kMinWidth, height = metric::kMinHeight;
    {
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
        };
        ui.ShowSettings(true);
        frames(1);
        Check(ui.SamOptionChoice(index) == 0, "visitor looks: Default by default");
        const auto inBox = [&](const Rect& r) { return r.y > metric::kMargin && r.Bottom() <= height - metric::kMargin; };
        ui.HandleEvent(MotionEvent(width * 0.5f, height * 0.5f));
        for (int notch = 0; notch < 60 && !inBox(ui.SamOptionRect(index)); ++notch) {
            ui.HandleEvent(WheelEvent(-1));
            frames(1);
        }
        const Rect row = ui.SamOptionRect(index);
        Check(row.w > 0 && inBox(row), "visitor looks: the row scrolls into the box");
        CheckEq(b.Setting(option.key), "", "visitor looks: nothing written until changed");
        // a click on the last of its five choices (Default, 2, 4, 6, 8)
        const float x = row.Right() - row.w / 10, y = row.CentreY();
        ui.HandleEvent(MotionEvent(x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
        frames(1);
        CheckEq(b.Setting(option.key), "3", "visitor looks: a click on 8 keeps the files' 3");
        Check(ui.SamOptionChoice(index) == 4, "visitor looks: the row shows 8");
    }
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    Check(again.SamOptionChoice(index) == 4, "visitor looks: a new window shows the kept choice");
}

// The Settings box's Draw distance row (launcher_ui.h kDrawDistanceKey; TPW_PORT_FIX drawdist): only with the port's fixes,
// right below View distance, Farther (the first step above the original's) by default and when launcher.ini has nothing
// or an unknown value, a click on a choice keeps "original", "farther" or "whole", and a new window shows the kept one.
void CheckDrawDistance(SDL_Renderer* renderer) {
    Check(DrawDistanceSetting("") == 1 && DrawDistanceSetting("farther") == 1 && DrawDistanceSetting("bogus") == 1 &&
              DrawDistanceSetting("original") == 0 && DrawDistanceSetting("whole") == 2,
          "draw distance: absent or unknown is Farther; original and whole read as themselves");
    Check(kDrawDistanceDefault == 1, "draw distance: the default is the first step above Original");
    CheckEq(SamOptions()[0].key, "sam_view_distance", "draw distance: View distance is the Graphics section's first row");
    FakeBackend b;
    const float width = metric::kMinWidth, height = metric::kMinHeight;
    {
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, width, height, 1);
        };
        ui.ShowSettings(true);
        frames(1);
        Check(ui.DrawDistanceChoice() == 1, "draw distance: Farther by default");
        if (!kDrawDistanceRow) {
            Check(ui.DrawDistanceRect().w == 0, "draw distance: no row without the port's fixes");
            return;
        }
        const auto inBox = [&](const Rect& r) { return r.y > metric::kMargin && r.Bottom() <= height - metric::kMargin; };
        ui.HandleEvent(MotionEvent(width * 0.5f, height * 0.5f));
        for (int notch = 0; notch < 60 && !inBox(ui.DrawDistanceRect()); ++notch) {
            ui.HandleEvent(WheelEvent(-1));
            frames(1);
        }
        const Rect row = ui.DrawDistanceRect();
        Check(row.w > 0 && inBox(row), "draw distance: the row scrolls into the box");
        const Rect view = ui.SamOptionRect(0), next = ui.SamOptionRect(1);
        Check(view.Bottom() <= row.y && row.Bottom() <= next.y, "draw distance: the row sits between View distance and the next");
        CheckEq(b.Setting(kDrawDistanceKey), "", "draw distance: nothing written until changed");
        const auto click = [&](int choice) {
            const float x = row.x + row.w * (static_cast<float>(choice) + 0.5f) / 3.0f, y = row.CentreY();
            ui.HandleEvent(MotionEvent(x, y));
            frames(1);
            ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y));
            frames(1);
            ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y));
            frames(1);
        };
        click(2);
        CheckEq(b.Setting(kDrawDistanceKey), "whole", "draw distance: a click on Whole world keeps whole");
        click(0);
        CheckEq(b.Setting(kDrawDistanceKey), "original", "draw distance: a click on Original keeps original");
        Check(ui.DrawDistanceChoice() == 0, "draw distance: the row shows Original");
        ui.ShowSettings(false);
        frames(1);
        Check(ui.DrawDistanceRect().w == 0, "draw distance: no switch while the box is closed");
    }
    LauncherUi again(renderer, b);
    again.ShowSettings(true);
    again.Frame(kDt, width, height, 1);
    Check(again.DrawDistanceChoice() == 0, "draw distance: a new window shows the kept Original");
}

bool Overlaps(const Rect& a, const Rect& b) {
    return a.w > 0 && b.w > 0 && a.x < b.Right() && b.x < a.Right() && a.y < b.Bottom() && b.y < a.Bottom();
}

// The Mods box (SetMods): no Mods button in a build that gives no mods (one without the port's fixes); with them the
// button opens the box, a switch keeps launcher.ini's mod.<id> ("1" on, "0" off), the button says "1 mod on" while one
// is, the box fits the smallest window, and a switch is off and cannot be turned on for a mod with no edition in the
// data folder or one that conflicts with a mod that is on.
void CheckMods(SDL_Renderer* renderer) {
    auto press = [](LauncherUi& ui, const Rect& r, const std::function<void(int)>& frames) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        frames(1);
    };
    {
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.ModsButtonRect().w == 0, "mods: no Mods button without SetMods (a build without the port's fixes)");
    }
    for (int size = 0; size < 2; ++size) {
        const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
        const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
        const std::string what = "mods at " + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
        };
        ui.SetMods({EnableStrikes()});
        frames(1);
        const Rect button = ui.ModsButtonRect();
        Check(button.w > 0 && button.Right() <= w, what + ": the header has a Mods button");
        Check(!Overlaps(button, ui.TitleVersionRect()), what + ": the Mods button is clear of the title");
        Check(ui.ModsOnRect().w == 0 && ui.ModsOn() == 0, what + ": every mod is off by default, and no count is shown");
        Check(ui.ModsBoxRect().w == 0, what + ": the box is closed");
        press(ui, button, frames);
        frames(1);   // the box opened in the click's frame shows from the next
        const Rect box = ui.ModsBoxRect();
        Check(box.w > 0, what + ": the Mods button opens the box");
        Check(box.x >= 0 && box.y >= 0 && box.Right() <= w && box.Bottom() <= h, what + ": the box is in the window");
        Check(!ui.ModsScrolls(), what + ": one mod fits the box without scrolling");
        const Rect sw = ui.ModSwitchRect(0);
        Check(sw.w > 0 && sw.x >= box.x && sw.Right() <= box.Right() && sw.y >= box.y && sw.Bottom() <= box.Bottom(),
              what + ": the mod's switch is in the box");
        CheckEq(b.Setting(ModKey("enable-strikes")), "", what + ": nothing is kept until the player chooses");
        press(ui, sw, frames);
        CheckEq(b.Setting(ModKey("enable-strikes")), "1", what + ": a click turns the mod on and keeps it");
        Check(ui.ModOn(0) && ui.ModsOn() == 1, what + ": the mod is on");
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.key = SDLK_ESCAPE;
        ui.HandleEvent(escape);
        frames(1);
        Check(ui.ModsBoxRect().w == 0, what + ": Escape closes the box");
        const Rect on = ui.ModsOnRect();
        Check(on.w > 0 && on.x == ui.ModsButtonRect().x && on.Right() <= w && !Overlaps(on, ui.TitleVersionRect()),
              what + ": the Mods button says \"1 mod on\", clear of the title");
        LauncherUi again(renderer, b);
        again.SetMods({EnableStrikes()});
        again.ShowMods(true);
        again.Frame(kDt, w, h, 1);
        Check(again.ModOn(0), what + ": a launcher.ini with 1 shows the mod on");
        press(again, again.ModSwitchRect(0), [&](int n) {
            for (int i = 0; i < n; ++i) again.Frame(kDt, w, h, 1);
        });
        CheckEq(b.Setting(ModKey("enable-strikes")), "0", what + ": a second click turns it off");
        Check(again.ModsOn() == 0, what + ": no mod is on");
    }
    {   // no edition in the data folder: the switch cannot be turned on
        FakeBackend b;
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods({EnableStrikes()});
        ui.ShowMods(true);
        frames(1);
        press(ui, ui.ModSwitchRect(0), frames);
        CheckEq(b.Setting(ModKey("enable-strikes")), "", "mods: with no edition in the data folder the switch stays off");
    }
    {   // a conflict: with Enable strikes on, No strikes cannot be turned on
        FakeBackend b;
        FillEverything(b);
        b.settings[ModKey("enable-strikes")] = "1";
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kMinWidth, metric::kMinHeight, 1);
        };
        ui.SetMods({EnableStrikes(), NoStrikes()});
        ui.ShowMods(true);
        frames(1);
        Check(ui.ModsBoxRect().Bottom() <= metric::kMinHeight, "mods: two mods: the box is in the smallest window");
        press(ui, ui.ModSwitchRect(1), frames);
        CheckEq(b.Setting(ModKey("no-strikes")), "", "mods: a mod that conflicts with one that is on stays off");
        press(ui, ui.ModSwitchRect(0), frames);
        CheckEq(b.Setting(ModKey("enable-strikes")), "0", "mods: the mod that is on can be turned off");
        if (ui.ModsScrolls()) {   // the second switch may be under the view: scroll to it
            ui.HandleEvent(MotionEvent(90, metric::kMinHeight * 0.5f));
            ui.HandleEvent(WheelEvent(-10));
            frames(2);
        }
        press(ui, ui.ModSwitchRect(1), frames);
        CheckEq(b.Setting(ModKey("no-strikes")), "1", "mods: then the other one can be turned on");
    }
    {   // tpw-mods' two mods: no conflict, both can be on at once
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods({EnableStrikes(), StaffCrossBridges()});
        ui.ShowMods(true);
        frames(1);
        Check(!ui.ModsScrolls(), "mods: tpw-mods' two mods fit the box without scrolling");
        press(ui, ui.ModSwitchRect(1), frames);
        CheckEq(b.Setting(ModKey("staff-cross-bridges")), "1", "mods: Patrolling staff can cross bridges turns on");
        press(ui, ui.ModSwitchRect(0), frames);
        CheckEq(b.Setting(ModKey("enable-strikes")), "1", "mods: Enable strikes turns on beside it");
        Check(ui.ModOn(0) && ui.ModOn(1) && ui.ModsOn() == 2, "mods: both are on");
    }
    {   // a locked content mod: off whatever launcher.ini says, its switch cannot be turned on, and its key is kept
        FakeBackend b;
        FillEverything(b);
        b.settings[ModKey("ps1-rides")] = "1";
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods({EnableStrikes(), Ps1Rides()});
        ui.ShowMods(true);
        frames(1);
        Check(!ui.ModOn(1) && ui.ModsOn() == 0, "mods: a locked mod shows off, though launcher.ini has it on");
        press(ui, ui.ModSwitchRect(1), frames);
        Check(!ui.ModOn(1), "mods: a locked mod's switch cannot be turned on");
        CheckEq(b.Setting(ModKey("ps1-rides")), "1", "mods: a locked mod's key is kept for when it unlocks");
        press(ui, ui.ModSwitchRect(0), frames);
        CheckEq(b.Setting(ModKey("enable-strikes")), "1", "mods: a mod beside a locked one still turns on");
        LauncherUi unlocked(renderer, b);
        ModRow ready = Ps1Rides();
        ready.locked.clear();
        unlocked.SetMods({EnableStrikes(), ready});
        unlocked.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(unlocked.ModOn(1), "mods: unlocked, the kept key shows it on again");
        bool contentReady = false;
        ui.SetModsReader([&] {
            ModRow content = Ps1Rides();
            if (contentReady) content.locked.clear();
            return std::vector<ModRow>{EnableStrikes(), content};
        });
        FakeBackend::Script conversion;
        conversion.finish = [&](FakeBackend&, ImportReport& report) {
            contentReady = true;
            report.playStationConverted = true;
            report.playStation.push_back("PlayStation rides: 7 rides and the Tower converted.");
        };
        b.Queue(std::move(conversion));
        ui.OfferPaths({"disc.cue"});
        frames(3);
        Check(ui.ModOn(1), "mods: a completed disc drop unlocks content without restarting the launcher");
    }
    {   // the Theme Park Inc worlds the same: locked until a drop of the disc (or its installed folder) converts them
        FakeBackend b;
        FillEverything(b);
        b.settings[ModKey("tpi-worlds")] = "1";
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorlds()});
        ui.ShowMods(true);
        frames(1);
        Check(!ui.ModOn(2) && ui.ModsOn() == 0, "mods: the locked TPI mod shows off, though launcher.ini has it on");
        press(ui, ui.ModSwitchRect(2), frames);
        Check(!ui.ModOn(2), "mods: the locked TPI mod's switch cannot be turned on");
        CheckEq(b.Setting(ModKey("tpi-worlds")), "1", "mods: the locked TPI mod's key is kept for when it unlocks");
        bool contentReady = false;
        ui.SetModsReader([&] {
            ModRow content = contentReady ? TpiWorldsConverted() : TpiWorlds();
            return std::vector<ModRow>{EnableStrikes(), Ps1RidesConverted(), content};
        });
        FakeBackend::Script conversion;
        conversion.finish = [&](FakeBackend&, ImportReport& report) {
            contentReady = true;
            report.themeParkIncConverted = true;
            report.themeParkInc.push_back("SimCoaster AKA Theme Park Inc: 3 worlds converted.");
        };
        b.Queue(std::move(conversion));
        ui.OfferPaths({"/media/Theme Park Inc"});
        frames(3);
        Check(ui.ModOn(2), "mods: a completed Theme Park Inc drop unlocks the worlds without restarting the launcher");
        Check(ui.ModsOn() == 1, "mods: the unlocked TPI mod counts as on");
    }
    // The groups (the maintainer, 2026-11-18): each mod in its mod.json's category, Bonus Content above Gameplay, each row its name
    // and one short line, its text and details only when the player opens it.
    for (int size = 0; size < 2; ++size) {
        const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
        const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
        const std::string what = "mod groups at " + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
        };
        // tpw-mods' order (its mods.cmake): the two Gameplay mods first, so the groups are the launcher's, not the list's.
        const std::vector<ModRow> all = AllMods();
        ui.SetMods(all);
        ui.ShowMods(true);
        frames(1);
        const std::vector<std::string> headings = ui.ModHeadings();
        Check(headings == std::vector<std::string>({"Bonus Content", "Gameplay"}),
              what + ": two headed groups, Bonus Content first");
        Check(ui.ModHeadingRect(0).Bottom() <= ui.ModHeadingRect(1).y, what + ": Bonus Content's heading is above Gameplay's");
        for (size_t i = 0; i < all.size(); ++i) {
            const std::string name = what + ": " + all[i].id;
            CheckEq(ui.ModCategory(i), all[i].category, name + " is in its mod.json's group");
            const size_t group = all[i].category == "Bonus Content" ? 0 : 1;
            const Rect row = ui.ModRowRect(i);
            Check(row.y >= ui.ModHeadingRect(group).Bottom() &&
                      (group == 1 || row.Bottom() <= ui.ModHeadingRect(1).y),
                  name + "'s row is under its group's heading");
            CheckEq(ui.ModSummary(i), all[i].summary, name + "'s row shows its summary");
            Check(ui.ModSummary(i).size() <= 80, name + "'s summary is one short line");
            Check(!ui.ModExpanded(i), name + " is closed by default");
            const Rect open = ui.ModOpenRect(i), sw = ui.ModSwitchRect(i);
            // Who made it, on the closed row (the maintainer, 2026-12-31).
            const Rect credit = ui.ModCreditRect(i);
            CheckEq(ui.ModCredit(i), "By " + all[i].author, name + "'s closed row says who made it");
            Check(credit.w > 0 && credit.x > row.x && credit.y >= row.y && credit.Bottom() <= row.Bottom() &&
                      credit.Right() <= sw.x,
                  name + ": its credit is inside its row, clear of its switch");
            Check(open.w > 0 && !Overlaps(open, sw), name + ": its row opens apart from its switch");
        }
        Check(ui.ModRowRect(2).y < ui.ModRowRect(0).y && ui.ModRowRect(5).y < ui.ModRowRect(0).y,
              what + ": the content mods are drawn above the Gameplay mods, whatever their order in the list");
        Check(ui.ModRowRect(0).Bottom() <= ui.ModRowRect(1).y, what + ": each group keeps the list's order");
        // A closed row is about two lines: its name and its summary. A locked one keeps how to unlock it in view.
        const float closed = ui.ModRowRect(0).h;
        Check(closed < 70, what + ": a closed row is its name and one line (" + std::to_string(closed) + ")");
        Check(ui.ModRowRect(5).h > closed, what + ": the locked PS2 row keeps how to unlock it in view while closed");
        // Open Entertainers' second acts (the row, not the switch): its text shows, and the switch did not move.
        if (ui.ModsScrolls()) {   // the row may be under the view: scroll to it
            ui.HandleEvent(MotionEvent(w * 0.5f, h * 0.5f));
            ui.HandleEvent(WheelEvent(-10));
            frames(2);
        }
        const float before = ui.ModRowRect(4).h;
        press(ui, ui.ModOpenRect(4), frames);
        frames(1);
        Check(ui.ModExpanded(4), what + ": a click on a row opens it");
        Check(ui.ModRowRect(4).h > before + 40, what + ": the opened row shows its text");
        for (size_t i = 0; i < all.size(); ++i)
            if (i != 4) Check(!ui.ModExpanded(i), what + ": opening one row leaves the others closed (" + all[i].id + ")");
        CheckEq(b.Setting(ModKey("entertainer-second-acts")), "", what + ": opening a row does not turn its mod on");
        Check(ui.ModsScrolls() || ui.ModsBoxRect().Bottom() <= h, what + ": the opened row fits or the box scrolls");
        if (ui.ModsScrolls()) {
            ui.HandleEvent(MotionEvent(w * 0.5f, h * 0.5f));
            ui.HandleEvent(WheelEvent(10));
            frames(2);
            ui.HandleEvent(WheelEvent(-3));
            frames(2);
        }
        const Rect sw = ui.ModSwitchRect(4);
        Check(sw.y >= ui.ModsBoxRect().y && sw.Bottom() <= ui.ModsBoxRect().Bottom(), what + ": the opened row's switch is in view");
        press(ui, sw, frames);
        CheckEq(b.Setting(ModKey("entertainer-second-acts")), "1", what + ": an opened row's switch turns its mod on");
        Check(ui.ModExpanded(4), what + ": the switch leaves the row open");
        press(ui, ui.ModOpenRect(4), frames);
        frames(1);
        Check(!ui.ModExpanded(4), what + ": a second click closes it");
        Check(ui.ModRowRect(4).h < before + 1, what + ": closed again, the row is its two lines");
        CheckEq(b.Setting(ModKey("entertainer-second-acts")), "1", what + ": closing the row leaves the mod on");
        // A locked row opens like any other, and its switch still cannot be turned on.
        press(ui, ui.ModOpenRect(5), frames);
        frames(1);
        Check(ui.ModExpanded(5), what + ": the locked PS2 row opens");
        press(ui, ui.ModSwitchRect(5), frames);
        Check(!ui.ModOn(5) && b.Setting(ModKey("ps2-characters")).empty(), what + ": the locked PS2 row's switch stays off");
        // The box opens again with every row closed (which were open is not kept, the maintainer, 2026-11-18).
        ui.ShowMods(false);
        frames(1);
        ui.ShowMods(true);
        frames(1);
        Check(ui.ModsBoxRect().w > 0 && !ui.ModExpanded(5), what + ": the box opens again with its rows closed");
    }
    {   // an outside mod.json with no category or summary: in Gameplay, its row's line its text's first sentence
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        ModRow odd = StaffCrossBridges();
        odd.id = "made-up-category";
        odd.category = "Cheats";   // not one of the launcher's: in Gameplay too
        odd.summary.clear();
        ui.SetMods({NoStrikes(), SecondActs(), odd});
        ui.ShowMods(true);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        CheckEq(LauncherUi::ModCategories().front(), "Bonus Content", "mod groups: Bonus Content is the first group");
        CheckEq(ui.ModCategory(0), "Gameplay", "mod groups: a mod with no category is in Gameplay");
        CheckEq(ui.ModCategory(2), "Gameplay", "mod groups: a category the launcher does not know is Gameplay");
        CheckEq(ui.ModSummary(0), "Staff never strike.", "mod groups: with no summary and a one-sentence text, the row shows it");
        CheckEq(ui.ModSummary(2), "Staff walking their rounds can cross a footbridge, like the bridge over the stream in the Lost Kingdom.",
                "mod groups: with no summary the row shows the text's first sentence");
        Check(ui.ModHeadings() == std::vector<std::string>({"Bonus Content", "Gameplay"}),
              "mod groups: the mods without a category make the Gameplay group");
        ui.SetMods({NoStrikes()});
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.ModHeadings() == std::vector<std::string>({"Gameplay"}), "mod groups: an empty group has no heading");
    }
    // A name too long for its row gives way to the credit, at the smallest window too.
    for (const float w : {metric::kStartWidth, metric::kMinWidth}) {
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        ModRow shortName = EnableStrikes(), longName = EnableStrikes();
        shortName.author = longName.author = "CornyDonkeh";
        longName.id = "long-name";
        longName.name = "A mod whose name is far too long for one row of the box and has to be cut short somewhere before its end";
        ui.SetMods({shortName, longName});
        ui.ShowMods(true);
        ui.Frame(kDt, w, metric::kStartHeight, 1);
        const Rect a = ui.ModCreditRect(0), c = ui.ModCreditRect(1);
        const std::string what = "mod credit at " + std::to_string(static_cast<int>(w));
        CheckEq(ui.ModCredit(1), "By CornyDonkeh", what + ": it names the mod's maker");
        Check(a.w > 0 && c.w == a.w, what + ": a long name does not shorten the credit");
        Check(c.x > a.x && c.Right() <= ui.ModSwitchRect(1).x, what + ": a long name leaves the credit clear of the switch");
        Check(ui.ModRowRect(0).h == ui.ModRowRect(1).h, what + ": the credit adds no line to the row");
    }
    {   // the PS2 Guest Models: locked until a drop of the PlayStation 2 disc converts them, then on as launcher.ini says
        FakeBackend b;
        FillEverything(b);
        b.settings[ModKey("ps2-characters")] = "1";
        LauncherUi ui(renderer, b);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods(AllMods());
        ui.ShowMods(true);
        frames(1);
        Check(!ui.ModOn(5), "mods: the locked PS2 mod shows off, though launcher.ini has it on");
        bool contentReady = false;
        ui.SetModsReader([&] {
            std::vector<ModRow> mods = AllMods();
            if (contentReady) mods[5].locked.clear();
            return mods;
        });
        FakeBackend::Script conversion;
        conversion.finish = [&](FakeBackend&, ImportReport& report) {
            contentReady = true;
            report.playStation2Converted = true;
            report.playStation2.push_back("PS2 Guest Models: 24 characters converted.");
        };
        b.Queue(std::move(conversion));
        ui.OfferPaths({"ps2.iso"});
        frames(3);
        Check(ui.ModOn(5), "mods: a completed PlayStation 2 drop unlocks the PS2 Guest Models without restarting");
    }
    {   // a build with no mods folder: the box says so
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        ui.SetMods({});
        ui.ShowMods(true);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.ModsBoxRect().w > 0 && ui.ModsOn() == 0, "mods: a build with no mods opens an empty box");
    }
}

// What the Mods box asks before a switch moves: turning on a mod parks will need (ModSaves::kNeedsMod) or are changed by
// for good (kPermanent), and turning off one parks need. Until the player says yes nothing moves and nothing is kept; no,
// Escape or the switch again closes the question. The other levels, and a permanent mod going off, ask nothing.
void CheckModQuestions(SDL_Renderer* renderer) {
    auto escape = [] {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = SDLK_ESCAPE;
        return e;
    };
    struct Case {
        ModRow row;
        bool on;                // the switch goes on (from off), or off (from on)
        std::string question;   // empty: it asks nothing
    };
    ModRow drawn = Ps2Characters();
    drawn.locked.clear();
    const std::vector<Case> cases = {
        {drawn, true, ""},
        {drawn, false, ""},
        {EnableStrikes(), true, ""},
        {EnableStrikes(), false, ""},
        {Ps1RidesConverted(), true,
         "Turn on PlayStation rides? From now on, a saved park that uses anything from it will open only while it is on."},
        {Ps1RidesConverted(), false,
         "Turn off PlayStation rides? Saved parks that use anything from it will not open until it is on again. They are "
         "kept as they are."},
        {NewCapacities(), true,
         "Turn on New capacities? What it changes in a saved park cannot be undone, even by turning it off again."},
        {NewCapacities(), false, ""},
    };
    for (int size = 0; size < 2; ++size) {
        const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
        const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
        for (const Case& c : cases) {
            const std::string what = "mod questions at " + std::to_string(static_cast<int>(w)) + ": " + c.row.id +
                                     (c.on ? " on" : " off");
            const std::string key = ModKey(c.row.id), before = c.on ? "" : "1", after = c.on ? "1" : "0";
            FakeBackend b;
            FillEverything(b);
            if (!c.on) b.settings[key] = "1";
            LauncherUi ui(renderer, b);
            auto frames = [&](int n) {
                for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
            };
            // The last row of the box, so that its question has to be scrolled into view in the smallest window.
            std::vector<ModRow> mods;
            for (int i = 0; i < 6; ++i) {
                mods.push_back(StaffCrossBridges());
                mods.back().id += std::to_string(i);
                mods.back().category = c.row.category;
            }
            mods.push_back(c.row);
            const size_t at = mods.size() - 1;
            ui.SetMods(mods);
            ui.ShowMods(true);
            frames(1);
            if (ui.ModsScrolls()) {
                ui.HandleEvent(MotionEvent(w * 0.5f, h * 0.5f));
                ui.HandleEvent(WheelEvent(-40));
                frames(2);
            }
            const float closed = ui.ModRowRect(at).h;
            CheckEq(ui.ModQuestion(at, c.on), c.question, what + ": its question");
            ClickAt(ui, ui.ModSwitchRect(at), frames);
            frames(2);
            if (c.question.empty()) {
                CheckEq(b.Setting(key), after, what + ": switches at once");
                Check(ui.ModOn(at) == c.on && ui.ModAsked() < 0, what + ": without a question");
                continue;
            }
            Check(ui.ModAsked() == static_cast<int>(at), what + ": asks first");
            Check(ui.ModOn(at) != c.on, what + ": the switch does not move before the answer");
            CheckEq(b.Setting(key), before, what + ": nothing is kept before the answer");
            const Rect row = ui.ModRowRect(at), box = ui.ModsBoxRect(), yes = ui.ModAskYesRect(), no = ui.ModAskNoRect();
            Check(row.h > closed + 50, what + ": the row makes room for the question");
            for (const Rect& r : {yes, no})
                Check(r.w > 0 && r.x >= row.x && r.Right() <= row.Right() && r.y >= row.y + closed && r.Bottom() <= row.Bottom() &&
                          r.y >= box.y && r.Bottom() <= box.Bottom(),
                      what + ": its buttons are in the row and in view");
            Check(!Overlaps(yes, no), what + ": its buttons are apart");
            ClickAt(ui, no, frames);
            frames(2);
            Check(ui.ModAsked() < 0 && ui.ModOn(at) != c.on, what + ": the second button leaves the switch alone");
            CheckEq(b.Setting(key), before, what + ": and keeps nothing");
            Check(ui.ModRowRect(at).h == closed, what + ": and the row is its two lines again");
            ClickAt(ui, ui.ModSwitchRect(at), frames);
            frames(2);
            ui.HandleEvent(escape());
            frames(1);
            Check(ui.ModAsked() < 0 && ui.ModsBoxRect().w > 0, what + ": Escape closes the question, not the box");
            CheckEq(b.Setting(key), before, what + ": Escape keeps nothing");
            ClickAt(ui, ui.ModSwitchRect(at), frames);
            frames(2);
            ClickAt(ui, ui.ModSwitchRect(at), frames);
            frames(2);
            Check(ui.ModAsked() < 0 && ui.ModOn(at) != c.on, what + ": the switch pressed again closes the question");
            ClickAt(ui, ui.ModSwitchRect(at), frames);
            frames(2);
            ui.ShowMods(false);
            frames(1);
            ui.ShowMods(true);
            frames(1);
            Check(ui.ModAsked() < 0, what + ": the box opens again without the question");
            if (ui.ModsScrolls()) {
                ui.HandleEvent(MotionEvent(w * 0.5f, h * 0.5f));
                ui.HandleEvent(WheelEvent(-40));
                frames(2);
            }
            ClickAt(ui, ui.ModSwitchRect(at), frames);
            frames(2);
            ClickAt(ui, ui.ModAskYesRect(), frames);
            frames(2);
            Check(ui.ModAsked() < 0 && ui.ModOn(at) == c.on, what + ": yes moves the switch");
            CheckEq(b.Setting(key), after, what + ": and keeps it");
        }
    }
}

// The Game data box: both homes' Game data button opens it (not Settings), with the six rows in order, locked on a fresh
// download, unlocked with everything, and mixed; a drop made in it is checked and the box comes back with the rows
// refreshed; its Open Settings button opens Settings; it fits the smallest window, the button clear of the tiles. In a
// wide window the button is in the header, where its Play was (there is no Play there now), and not in the home's body.
void CheckGameData(SDL_Renderer* renderer) {
    auto press = [](LauncherUi& ui, const Rect& r, const std::function<void(int)>& frames) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        frames(1);
    };
    const std::vector<std::string> kNames = {"Sim Theme Park", "Theme Park World", "Gold Edition",
                                             "PlayStation rides mod", kTpiModName, "Languages"};
    const auto names = [](const std::vector<GameDataRow>& rows) {
        std::vector<std::string> out;
        for (const GameDataRow& r : rows) out.push_back(r.name);
        return out;
    };
    const auto starts = [](const std::string& s, const std::string& head) { return s.compare(0, head.size(), head) == 0; };

    // Where the button is: the header's About / Game Data, its rightmost, at every window size (the maintainer, 2026-11-16: every
    // button at the top, none in the home's body).
    const auto placed = [](LauncherUi& ui, const std::string& what) {
        const Rect button = ui.AboutButtonRect(), header = ui.HeaderButtonsRect();
        Check(button.w > 0, what + ": the home has the About / Game Data button");
        Check(button.Right() == header.Right() && button.y == header.y && button.h == header.h,
              what + ": the button is the header's rightmost");
        Check(header.x >= ui.TitleVersionRect().Right() + 16, what + ": the header's buttons clear the title's version");
        for (int i = 0; i < 3; ++i)
            Check(!Overlaps(button, ui.TileRect(i)), what + ": the button is clear of tile " + std::to_string(i));
    };
    // The box's About part: the logs and Licenses buttons in the box, above the rows, whatever the window's height.
    const auto aboutPart = [](LauncherUi& ui, const std::string& what) {
        const Rect box = ui.GameDataBoxRect(), licenses = ui.LicensesButtonRect();
        Check(licenses.w > 0 && box.Contains(licenses.CentreX(), licenses.CentreY()), what + ": Licenses is in the box");
        for (const Rect& r : {ui.ShowLogsRect(), ui.ExportLogsRect()}) {
            Check(r.w > 0 && box.Contains(r.CentreX(), r.CentreY()), what + ": Show logs and Export logs are in the box");
            Check(r.Right() <= licenses.x && r.y == licenses.y, what + ": the logs buttons share Licenses' row, left of it");
        }
        const Rect settings = ui.GameDataSettingsRect();
        Check(settings.y > licenses.Bottom() && settings.Bottom() <= box.Bottom(),
              what + ": Open Settings is at the bottom, below the logs");
    };

    const float sizes[3][2] = {{metric::kStartWidth, metric::kStartHeight}, {metric::kMinWidth, metric::kMinHeight},
                               {1600, 1000}};
    for (int size = 0; size < 3; ++size) {
        const float w = sizes[size][0], h = sizes[size][1];
        const std::string at = " at " + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));

        // A fresh download: the drop-field home, everything locked.
        {
            const std::string what = "game data, fresh" + at;
            FakeBackend b;
            LauncherUi ui(renderer, b);
            ui.SetMods({EnableStrikes(), Ps1Rides(), TpiWorlds()});
            ui.SetLogsFolder("/logs");
            ui.SetExportLogs(&FakeExportLogs);
            auto frames = [&](int n) {
                for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
            };
            frames(1);
            const Rect button = ui.AboutButtonRect();
            Check(ui.ReadyPlayRect(0).w == 0, what + ": the drop-field home");
            placed(ui, what);
            press(ui, button, frames);
            frames(1);   // the box opened in the click's frame shows from the next
            Check(ui.GameDataOpen() && ui.GameDataBoxRect().w > 0, what + ": the button opens the About / Game Data box");
            aboutPart(ui, what);
            Check(ui.SettingsBodyCounted() == 0 && ui.InterfaceSizeRect().w == 0, what + ": not Settings");
            const Rect box = ui.GameDataBoxRect();
            Check(box.y >= metric::kMargin - 1 && box.Bottom() <= h - metric::kMargin + 1 && box.x >= 0 && box.Right() <= w,
                  what + ": the box fits the window");
            const std::vector<GameDataRow> rows = ui.GameData();
            Check(names(rows) == kNames, what + ": the six rows, in order");
            for (const GameDataRow& r : rows) Check(!r.unlocked && r.fraction == 0, what + ": " + r.name + " is locked");
            CheckEq(rows[0].line, "Drag in the US Mac CD or the US Windows CD to unlock", what + ": Sim Theme Park's line");
            Check(starts(rows[1].line, "Drag in ") && starts(rows[2].line, "Drag in "), what + ": how to unlock the others");
            CheckEq(rows[3].line, "Unlock a game above first, then drag in your PlayStation disc", what + ": the PS1 line");
            CheckEq(rows[4].line, "Unlock a game above first, then drag in your SimCoaster AKA Theme Park Inc disc", what + ": the TPI line");
            CheckEq(rows[5].line, "Drag in a disc in another language, such as French or German, to unlock",
                    what + ": the Languages line");
            const Rect settings = ui.GameDataSettingsRect();
            Check(settings.w > 0 && box.Contains(settings.CentreX(), settings.CentreY()), what + ": Open Settings is in the box");
            SDL_Event escape{};
            escape.type = SDL_EVENT_KEY_DOWN;
            escape.key.key = SDLK_ESCAPE;
            ui.HandleEvent(escape);
            frames(1);
            Check(!ui.GameDataOpen() && ui.GameDataBoxRect().w == 0, what + ": Escape closes the box");

            // A drop made in the box: checked as anywhere, then the box again, its rows refreshed.
            ui.ShowGameData(true);
            frames(1);
            FakeBackend::Script s;
            s.finish = [](FakeBackend& fb, ImportReport&) { fb.FillAll(assets::kEditionUs); };
            b.Queue(std::move(s));
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, box.CentreX(), box.CentreY()));
            frames(1);
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_FILE, box.CentreX(), box.CentreY(), "/a/us.dmg"));
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
            frames(3);
            Check(b.Started().size() == 1 && b.Started()[0] == std::vector<std::string>{"/a/us.dmg"},
                  what + ": a drop on the box is imported");
            Check(ui.CurrentScreen() == LauncherUi::Screen::Result && !ui.GameDataOpen(),
                  what + ": the result shows, the box out of its way");
            ui.ShowScreen(LauncherUi::Screen::Home);
            frames(1);
            Check(ui.GameDataOpen(), what + ": back on the home, the box comes back");
            const std::vector<GameDataRow> after = ui.GameData();
            Check(after[0].unlocked && after[0].fraction == 1, what + ": after the drop, Sim Theme Park is unlocked");
            Check(starts(after[0].line, "Mac release, "), what + ": Sim Theme Park's line names the Mac release");
            CheckEq(after[3].line, "Drag in your PlayStation disc (US, European or Japanese) to unlock",
                    what + ": a game in, the PS1 line asks for the disc");

            // Its Open Settings button: Settings, the box closed.
            press(ui, ui.GameDataSettingsRect(), frames);
            frames(1);
            Check(!ui.GameDataOpen() && ui.SettingsBodyCounted() > 0, what + ": Open Settings opens Settings");
        }

        // Everything: the all-confirmed home, everything unlocked.
        {
            const std::string what = "game data, everything" + at;
            FakeBackend b;
            FillEverything(b);
            FillWindows(b);
            b.languages = {Language("English"), Language("American"), Language("French"), Language("German"),
                           Language("Danish"), Language("Swedish")};
            LauncherUi ui(renderer, b);
            ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsConverted()});
            auto frames = [&](int n) {
                for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
            };
            frames(1);
            Check(ui.ReadyPlayRect(0).w > 0, what + ": the all-confirmed home");
            placed(ui, what);
            // The tiles are below the header, and it keeps the button during a drag.
            Check(ui.TileRect(0).y > ui.AboutButtonRect().Bottom(), what + ": the tiles are below the header");
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, w * 0.5f, 20));
            frames(1);
            Check(ui.AboutButtonRect().w > 0 && !ui.GameDataOpen(), what + ": during a drag the header keeps the button");
            ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE));
            frames(1);
            press(ui, ui.AboutButtonRect(), frames);
            Check(ui.GameDataOpen() && ui.SettingsBodyCounted() == 0, what + ": Game data opens its box, not Settings");
            const std::vector<GameDataRow> rows = ui.GameData();
            Check(names(rows) == kNames, what + ": the six rows, in order");
            for (const GameDataRow& r : rows) Check(r.unlocked && r.fraction == 1, what + ": " + r.name + " is unlocked");
            Check(starts(rows[0].line, "Mac and Windows releases, ") && starts(rows[1].line, "Mac and Windows releases, "),
                  what + ": both releases of both games");
            Check(starts(rows[2].line, "From the PC Gold bonus CD, "), what + ": the Gold line");
            CheckEq(rows[3].line,
                    "8 from your PlayStation disc: Crazy Clown, Jumping Skulls, Eye Slide, Aztec Bounce, Diplo-Dip, Inca "
                    "Pot, Romper Stomper and Tower",
                    what + ": the PS1 line names its rides");
            CheckEq(rows[4].line, "3 worlds from your SimCoaster AKA Theme Park Inc disc: Arabian Nights, Polar Zone and Land of Invention",
                    what + ": the TPI line names its worlds");
            CheckEq(rows[5].line, "Fran\xC3\xA7" "ais, Deutsch, Dansk and Svenska, besides English",
                    what + ": the Languages line names them");
        }

        // Mixed: the US Mac edition, the European one partial, the Windows US one, some languages; PS1 not converted.
        {
            const std::string what = "game data, mixed" + at;
            FakeBackend b;
            PartialUsEur(b);
            b.FillAll(assets::kEditionUsPc);
            b.languages = MixedLanguages();
            LauncherUi ui(renderer, b);
            ui.SetMods({Ps1Rides(), TpiWorlds()});
            auto frames = [&](int n) {
                for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
            };
            frames(1);
            press(ui, ui.AboutButtonRect(), frames);
            Check(ui.GameDataOpen(), what + ": the box opens");
            const std::vector<GameDataRow> rows = ui.GameData();
            Check(names(rows) == kNames, what + ": the six rows, in order");
            Check(rows[0].unlocked && starts(rows[0].line, "Mac and Windows releases, "), what + ": Sim Theme Park unlocked");
            Check(!rows[1].unlocked && rows[1].fraction > 0 && rows[1].fraction < 1 &&
                      rows[1].line.find(" confirmed. Drag in ") != std::string::npos,
                  what + ": Theme Park World partly there, with how to unlock it");
            Check(!rows[2].unlocked && rows[2].fraction == 0, what + ": Gold locked");
            Check(!rows[3].unlocked && starts(rows[3].line, "Drag in your PlayStation disc"), what + ": PS1 locked");
            Check(!rows[4].unlocked && starts(rows[4].line, "Drag in your SimCoaster AKA Theme Park Inc disc or its installed folder"),
                  what + ": TPI locked");
            Check(rows[5].unlocked, what + ": Languages unlocked");
            for (const char* name : {"Fran\xC3\xA7" "ais", "Deutsch", "Italiano", "Korean"})
                Check(rows[5].line.find(name) != std::string::npos, what + ": Languages names " + name);
            for (const char* name : {"Dansk", "Espa\xC3\xB1" "ol"})
                Check(rows[5].line.find(name) == std::string::npos, what + ": Languages leaves out " + name);
        }
    }

    // A build without mods; partial languages only; the button clear of the update banner on the drop-field home.
    {
        FakeBackend b;
        b.languages = {Language("English"), Language("French", 0, 4)};
        EditionStatus all[6];
        b.AllStatuses(all);
        const std::vector<GameDataRow> rows = GameDataRows(all, b.languages, {});
        CheckEq(rows[3].line, "This build has no mods", "game data: a build without mods says so");
        CheckEq(rows[4].line, "This build has no mods", "game data: a build without mods says so for the TPI row too");
        Check(!rows[5].unlocked && rows[5].fraction > 0 && starts(rows[5].line, "Partly there: Fran"),
              "game data: a language partly there");
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "found");
        ui.SetUpdater(updater.get());
        ui.Frame(kDt, metric::kMinWidth, metric::kMinHeight, 1);
        Check(ui.AboutButtonRect().w > 0 && !Overlaps(ui.AboutButtonRect(), ui.UpdateBannerRect()),
              "game data: the button is clear of the update banner at the smallest size");
        for (int i = 0; i < 3; ++i)
            Check(!Overlaps(ui.AboutButtonRect(), ui.TileRect(i)),
                  "game data: under the update banner, the button is clear of tile " + std::to_string(i));
    }

    // Stale content (converted by an older version that the launcher could not convert again): the row is unlocked
    // with the stale line, and the home shows that content's notice until a drop converts it again.
    {
        FakeBackend b;
        FillEverything(b);
        EditionStatus all[6];
        b.AllStatuses(all);
        std::vector<GameDataRow> rows = GameDataRows(all, b.languages, {EnableStrikes(), Ps1RidesConverted(), TpiWorldsStale()});
        Check(rows[4].unlocked && rows[4].fraction == 1 && rows[4].line == kTpiStaleLine, "game data: stale TPI worlds say so");
        Check(rows[3].unlocked && starts(rows[3].line, "8 from your PlayStation disc"), "game data: the PS1 row is not touched");
        ModRow ps1Stale = Ps1RidesConverted();
        ps1Stale.stale = true;
        rows = GameDataRows(all, b.languages, {ps1Stale, TpiWorldsConverted()});
        Check(rows[3].line == kPs1StaleLine && starts(rows[4].line, "3 worlds from your SimCoaster AKA Theme Park Inc disc"),
              "game data: stale PS1 rides leave the TPI row alone");
        LauncherUi ui(renderer, b);
        ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsConverted()});
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(!ui.Ps1Stale() && ui.StaleContent() == nullptr, "stale notice: none while both contents are current");
        ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsStale()});
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.Ps1Stale() && ui.StaleContent() != nullptr && ui.StaleContent()->content == "tpi",
              "stale notice: the stale TPI worlds are found");
        Check(std::string(ContentStaleNotice(ui.StaleContent()->content)) == kTpiStaleNotice,
              "stale notice: the home's notice is the Theme Park Inc one");
        ui.SetMods({EnableStrikes(), ps1Stale, TpiWorldsConverted()});
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.StaleContent() != nullptr && ui.StaleContent()->content == "ps1" &&
                  std::string(ContentStaleNotice(ui.StaleContent()->content)) == kPs1StaleNotice,
              "stale notice: stale PlayStation rides give the PlayStation one");
        // A drop that converts the worlds again clears it: the mods are read again after the import.
        bool converted = false;
        ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsStale()});
        ui.SetModsReader([&] {
            return std::vector<ModRow>{EnableStrikes(), Ps1RidesConverted(), converted ? TpiWorldsConverted() : TpiWorldsStale()};
        });
        FakeBackend::Script conversion;
        conversion.finish = [&](FakeBackend&, ImportReport& report) {
            converted = true;
            report.themeParkIncConverted = true;
            report.themeParkInc.push_back("SimCoaster AKA Theme Park Inc: 3 worlds converted.");
        };
        b.Queue(std::move(conversion));
        ui.OfferPaths({"/media/Theme Park Inc"});
        for (int i = 0; i < 3; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.StaleContent() == nullptr, "stale notice: gone once a drop converts the worlds again");
    }

    // The stale notice wraps onto a second line rather than being cut, and the screen lays out above it (the maintainer,
    // 2026-11-16): on the home and the all-confirmed home, at the start size and the smallest, it is in the window and
    // clear of the tiles, their Play and Gold buttons and the Game data button. Under the Game data box it is not shown
    // (the box's row says so), and the box and its Open Settings button stay in the window.
    for (bool ready : {false, true}) {
        for (int size = 0; size < 2; ++size) {
            const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
            const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
            const std::string what = std::string("stale notice, ") + (ready ? "all-confirmed home" : "home") + " at " +
                                     (size == 0 ? "the start size" : "the smallest");
            FakeBackend b;
            if (ready) FillEverything(b);
            else PartialUsEur(b);
            LauncherUi ui(renderer, b);
            ui.SetMods({EnableStrikes(), Ps1RidesConverted(), TpiWorldsStale()});
            ui.Frame(kDt, w, h, 1);
            const Rect notice = ui.NoticeRect();
            Check(notice.w > 0 && notice.h >= 36, what + ": the notice shows");
            Check(notice.x >= 0 && notice.y >= 0 && notice.Right() <= w && notice.Bottom() <= h,
                  what + ": the notice is in the window");
            Check(ui.AboutButtonRect().w > 0 && !Overlaps(notice, ui.AboutButtonRect()),
                  what + ": the notice is clear of the About / Game data button");
            for (int i = 0; i < 3; ++i) {
                const std::string tile = what + ": the notice is clear of tile " + std::to_string(i);
                Check(!Overlaps(notice, ui.TileRect(i)) && !Overlaps(notice, ui.TilePlayRect(i)), tile);
                if (i < 2)
                    Check(!Overlaps(notice, ui.ReadyPlayRect(i)) && !Overlaps(notice, ui.ReadyGoldRect(i)),
                          tile + "'s Play and Gold buttons");
            }
            ui.ShowGameData(true);
            ui.Frame(kDt, w, h, 1);
            const Rect box = ui.GameDataBoxRect(), settings = ui.GameDataSettingsRect();
            Check(ui.NoticeRect().w == 0, what + ": no notice over the Game data box");
            Check(box.w > 0 && box.x >= 0 && box.y >= 0 && box.Right() <= w && box.Bottom() <= h,
                  what + ": the Game data box is in the window");
            Check(settings.w > 0 && box.Contains(settings.x, settings.y) &&
                      box.Contains(settings.Right() - 1, settings.Bottom() - 1),
                  what + ": Open Settings is in the Game data box");
        }
    }
    // A notice longer than the window is wide wraps rather than being cut, and stays in the window.
    for (int size = 0; size < 2; ++size) {
        const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
        const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
        const std::string what = std::string("long notice at ") + (size == 0 ? "the start size" : "the smallest");
        FakeBackend b;
        LauncherUi ui(renderer, b);
        ui.Frame(kDt, w, h, 1);
        Check(ui.NoticeRect().w == 0, what + ": no notice before one is shown");
        ui.ShowNotice("Could not copy the game data: the disk is full. Free some space on the disk that holds the data "
                      "folder and drop the disc again; the files copied so far were removed.",
                      true);
        ui.Frame(kDt, w, h, 1);
        const Rect notice = ui.NoticeRect();
        Check(notice.w > 0 && notice.h > 36, what + ": it wraps onto a second line");
        Check(notice.x >= 0 && notice.y >= 0 && notice.Right() <= w && notice.Bottom() <= h,
              what + ": it is in the window");
    }
}

// No footer on either home (the maintainer, 2026-11-08) and no row under the tiles (the maintainer, 2026-11-16): the tiles sit a margin above
// the window's bottom edge at the start size and the smallest, and the version is the one beside the title; and the
// About box's Show logs button, there only when the window has a logs folder.
void CheckVersionAndLogs(SDL_Renderer* renderer) {
    for (bool ready : {false, true}) {
        for (int size = 0; size < 2; ++size) {
            const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
            const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
            const std::string what = std::string(ready ? "all-confirmed home" : "home") + " at " +
                                     std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
            FakeBackend b;
            if (ready) FillEverything(b);
            LauncherUi ui(renderer, b);
            ui.Frame(kDt, w, h, 1);
            const Rect v = ui.TitleVersionRect();
            Check(v.w > 0 && v.h > 0 && v.Bottom() < h * 0.25f, what + ": the version is drawn beside the title");
            const float bottom = h - metric::kMargin;
            for (int i = 0; i < (ready ? 2 : 3); ++i)
                Check(std::abs(ui.TileRect(i).Bottom() - bottom) < 0.5f,
                      what + ": tile " + std::to_string(i) + " sits a margin above the bottom, no row under it");
            if (ready) Check(ui.ReadyPlayRect(0).w > 0, what + ": the Play buttons are drawn");
        }
    }
    FakeBackend b;
    LauncherUi ui(renderer, b);
    ui.ShowAbout(true);
    ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    Check(ui.ShowLogsRect().w == 0, "About: no Show logs without a logs folder");
    ui.SetLogsFolder("/Users/player/Library/Application Support/STP-TPW Launcher/logs");
    ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    const Rect logs = ui.ShowLogsRect();
    Check(logs.w > 0 && logs.Bottom() < metric::kStartHeight, "About: Show logs is drawn with a logs folder");
    ui.SetLogsFolder("/Users/player/Library/Application Support/STP-TPW Launcher/logs");
    ui.Frame(kDt, metric::kMinWidth, metric::kMinHeight, 1);
    Check(ui.ShowLogsRect().w > 0 && ui.ShowLogsRect().Bottom() < metric::kMinHeight,
          "About: Show logs fits the smallest window");
    ui.ShowAbout(false);
    ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    Check(ui.ShowLogsRect().w == 0, "About closed: no Show logs");

    // Export logs: there only with a logs folder and an export function, beside Show logs, and it calls the function once
    // per click with the logs folder; a saved copy shows Open Downloads (until the box closes), a refusal does not.
    FakeBackend eb;
    LauncherUi eui(renderer, eb);
    eui.ShowAbout(true);
    eui.SetLogsFolder("/Users/player/logs");
    eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    Check(eui.ExportLogsRect().w == 0, "About: no Export logs without an export function");
    eui.SetExportLogs(&FakeExportLogs);
    eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    const Rect exp = eui.ExportLogsRect();
    Check(exp.w > 0 && exp.Bottom() < metric::kStartHeight && exp.x >= eui.ShowLogsRect().Right() && exp.y == eui.ShowLogsRect().y,
          "About: Export logs is drawn beside Show logs");
    eui.Frame(kDt, metric::kMinWidth, metric::kMinHeight, 1);
    Check(eui.ExportLogsRect().w > 0 && eui.ExportLogsRect().Right() < metric::kMinWidth &&
              eui.ExportLogsRect().Bottom() < metric::kMinHeight,
          "About: Export logs fits the smallest window");
    eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    auto clickExport = [&] {
        const Rect r = eui.ExportLogsRect();
        eui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        eui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        eui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    // Show logs calls the reveal first, with the logs folder (when it works the folder is not opened as well).
    eui.SetShowLogs(&FakeShowLogs);
    {
        const Rect r = eui.ShowLogsRect();
        eui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        eui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        eui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(gShowCalls == 1 && gShowFolder == "/Users/player/logs", "About: a click on Show logs reveals the log file once");
    }
    gExportCalls = 0;
    gExportOk = false;
    clickExport();
    Check(gExportCalls == 1 && gExportFolder == "/Users/player/logs", "About: a click on Export logs exports once, from the logs folder");
    Check(eui.OpenDownloadsRect().w == 0, "About: a refused export shows no Open Downloads");
    gExportOk = true;
    clickExport();
    Check(gExportCalls == 2 && eui.OpenDownloadsRect().w > 0 && eui.OpenDownloadsRect().y > exp.Bottom(),
          "About: a saved export shows Open Downloads below");
    eui.ShowAbout(false);
    eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    eui.ShowAbout(true);
    eui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    Check(eui.OpenDownloadsRect().w == 0 && eui.ExportLogsRect().w > 0, "About: Open Downloads is gone once the box was closed");
}

// The launcher's layout for 0.5.7 (the maintainer, 2026-11-16): the window opens at 925 x 685 points (125 more each way than the
// 800 x 560 before) and is never smaller than 880 x 520; every button is in the header, from the left Mods, Settings and
// About / Game Data, clear of the title's version at every size, with as many mods on as a two-digit count; the Mods
// button has a diamond beside its label only while no mod is on, and says "N mods on" in yellow otherwise; the About /
// Game data box opens the Licenses box, and Escape closes Licenses before About.
void CheckHeaderAndSizes(SDL_Renderer* renderer) {
    Check(metric::kStartWidth == 925 && metric::kStartHeight == 685, "sizes: the window opens at 925 x 685");
    Check(metric::kMinWidth == 880 && metric::kMinHeight == 520, "sizes: the smallest window is 880 x 520");
    Check(metric::kStartWidth == 800 + 125 && metric::kStartHeight == 560 + 125, "sizes: 125 more each way than 800 x 560");

    // Twelve mods, as many as `on` of them on.
    const auto twelve = [](FakeBackend& b, int on) {
        std::vector<ModRow> mods;
        for (int i = 0; i < 12; ++i) {
            ModRow mod = EnableStrikes();
            mod.id += "-" + std::to_string(i);
            if (i < on) b.settings[ModKey(mod.id)] = "1";
            mods.push_back(mod);
        }
        return mods;
    };
    const float sizes[4][2] = {{metric::kMinWidth, metric::kMinHeight}, {metric::kStartWidth, metric::kStartHeight},
                               {1600, 1000}, {2560, 1440}};
    for (bool ready : {false, true})
        for (const auto& size : sizes)
            for (int on : {0, 1, 4, 12}) {
                const float w = size[0], h = size[1];
                const std::string what = std::string(ready ? "header, all-confirmed home" : "header, home") + " at " +
                                         std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h)) +
                                         ", " + std::to_string(on) + " mods on";
                FakeBackend b;
                if (ready) FillEverything(b);
                const std::vector<ModRow> mods = twelve(b, on);
                LauncherUi ui(renderer, b);
                ui.SetMods(mods);
                ui.Frame(kDt, w, h, 1);
                const Rect mb = ui.ModsButtonRect(), sb = ui.SettingsButtonRect(), ab = ui.AboutButtonRect();
                const Rect header = ui.HeaderButtonsRect(), version = ui.TitleVersionRect();
                Check(mb.w > 0 && sb.w > 0 && ab.w > 0, what + ": the three buttons are drawn");
                Check(mb.Right() + 10 == sb.x && sb.Right() + 10 == ab.x, what + ": Mods, Settings, About / Game Data, in order");
                Check(mb.y == sb.y && sb.y == ab.y && mb.h == ab.h, what + ": on one line");
                Check(header.x == mb.x && header.Right() == ab.Right(), what + ": the header's buttons are these three");
                Check(version.Right() + 10 <= mb.x, what + ": clear of the title's version");
                Check(ab.Right() == w - metric::kMargin, what + ": a margin from the window's right edge");
                Check((ui.ReadyPlayRect(0).w > 0) == ready, what + ": the home expected");
                const float tileTop = ui.TileRect(0).y;
                Check(tileTop > ab.Bottom(), what + ": the tiles are below the buttons");
                // Nothing below the tiles: they reach down to a margin above the window's bottom edge.
                for (int i = 0; i < (ready ? 2 : 3); ++i)
                    Check(std::abs(ui.TileRect(i).Bottom() - (h - metric::kMargin)) < 0.5f,
                          what + ": tile " + std::to_string(i) + " fills down to the bottom margin");
                const Rect diamond = ui.ModsDiamondRect();
                if (on == 0) {
                    Check(diamond.w > 0 && diamond.h > 0, what + ": the diamond is drawn");
                    Check(diamond.x >= mb.x + 8 && diamond.Right() <= mb.Right() - 8 && diamond.y >= mb.y + 4 &&
                              diamond.Bottom() <= mb.Bottom() - 4,
                          what + ": the diamond is inside the Mods button");
                    Check(ui.ModsOnRect().w == 0, what + ": no \"mods on\" label");
                } else {
                    Check(diamond.w == 0, what + ": no diamond while a mod is on");
                    Check(ui.ModsOnRect().w > 0 && ui.ModsOnRect().x == mb.x, what + ": the yellow \"mods on\" button");
                }
                if (on == 12 && (w == metric::kMinWidth || w == metric::kStartWidth))
                    std::printf("  %s: version ends %.0f, buttons %.0f..%.0f (Mods %.0f wide)\n", what.c_str(),
                                version.Right(), header.x, header.Right(), mb.w);
            }

    // The diamond in pixels: blue facets inside its rect at zero mods, none there once a mod is on.
    for (int on : {0, 1}) {
        const int w = metric::kStartWidth, h = metric::kStartHeight;
        SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888);
        SDL_Renderer* soft = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
        Check(soft != nullptr, std::string("diamond: software renderer: ") + SDL_GetError());
        if (soft) {
            FakeBackend b;
            FillEverything(b);
            if (on) b.settings[ModKey("enable-strikes")] = "1";
            Rect where;
            {
                LauncherUi ui(soft, b);
                ui.SetMods({EnableStrikes(), StaffCrossBridges()});
                for (int i = 0; i < 3; ++i) ui.Frame(kDt, w, h, 1);
                // With a mod on: inside the yellow button, clear of its round ends and outline (the sky shows there).
                const Rect mb = ui.ModsButtonRect();
                where = on ? Rect{mb.x + mb.h * 0.5f, mb.y + 5, mb.w - mb.h, mb.h - 10} : ui.ModsDiamondRect();
                SDL_FlushRenderer(soft);
            }
            int blue = 0;
            SDL_Surface* rgb = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGB24);
            if (rgb) {
                const uint8_t* px = static_cast<const uint8_t*>(rgb->pixels);
                for (int y = static_cast<int>(where.y); y < static_cast<int>(where.Bottom()); ++y)
                    for (int x = static_cast<int>(where.x); x < static_cast<int>(where.Right()); ++x) {
                        const uint8_t* p = px + static_cast<size_t>(y) * rgb->pitch + x * 3;
                        if (p[2] > p[0] + 60 && p[2] > 150) ++blue;
                    }
                SDL_DestroySurface(rgb);
            }
            if (on)
                Check(blue == 0, "diamond: none of its blue in the Mods button with a mod on");
            else
                Check(blue > static_cast<int>(where.w * where.h * 0.25f), "diamond: its blue facets fill it at zero mods (" +
                                                                                 std::to_string(blue) + " pixels)");
            SDL_DestroyRenderer(soft);
        }
        if (surface) SDL_DestroySurface(surface);
    }

    // The About / Game Data box's Licenses: opened from the box, every library's text in it, Escape closes it first.
    for (int size = 0; size < 2; ++size) {
        const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
        const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
        const std::string what = "licenses at " + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
        FakeBackend b;
        LauncherUi ui(renderer, b);
        ui.SetLogsFolder("/logs");
        ui.SetExportLogs(&FakeExportLogs);
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
        };
        frames(1);
        Check(ui.LicensesButtonRect().w == 0 && ui.LicensesBoxRect().w == 0, what + ": no Licenses with the box closed");
        ui.ShowAbout(true);
        frames(1);
        const Rect lb = ui.LicensesButtonRect();
        Check(lb.w > 0 && ui.GameDataBoxRect().Contains(lb.CentreX(), lb.CentreY()), what + ": Licenses in the box");
        ui.HandleEvent(MotionEvent(lb.CentreX(), lb.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, lb.CentreX(), lb.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, lb.CentreX(), lb.CentreY()));
        frames(2);
        const Rect box = ui.LicensesBoxRect();
        Check(ui.LicensesOpen() && box.w > 0, what + ": a click on Licenses opens its box");
        Check(box.x >= 0 && box.Right() <= w && box.y >= 0 && box.Bottom() <= h, what + ": the box fits the window");
        std::string all;
        for (const std::string& line : ui.LicensesLines()) all += line + "\n";
        for (const char* text : {"SDL", "zlib", "Independent JPEG Group", "libarchive", "liblzma", "stb_truetype",
                                 "Fredoka", "Nunito", "SIL OPEN FONT LICENSE", "GPL", "WARRANTY", "Electronic Arts"})
            Check(all.find(text) != std::string::npos, what + ": the box has " + text);
        Check(!ui.LicensesLines().empty() && ui.LicensesLines()[0].rfind(kProductName, 0) == 0,
              what + ": the port's own license comes first");
#if TPW_TEST_FFMPEG
        Check(all.find("GNU LESSER GENERAL PUBLIC LICENSE") != std::string::npos, what + ": the box has the LGPL's text");
#endif
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.key = SDLK_ESCAPE;
        ui.HandleEvent(escape);
        frames(1);
        Check(!ui.LicensesOpen() && ui.GameDataOpen(), what + ": Escape closes Licenses, About stays");
        ui.HandleEvent(escape);
        frames(1);
        Check(!ui.GameDataOpen(), what + ": a second Escape closes About");
    }
}

// The launcher's version beside the large title on both homes, at the smallest window, the start size and two large
// ones: drawn to the title's right with a small gap, much smaller than the title, on its line, and clear of the header's
// buttons. And the application's name as the window title and the menu bar give it: the product's name, " v", the
// version from launcher/VERSION.txt.
void CheckTitleVersion(SDL_Renderer* renderer) {
    CheckEq(std::string(kProductNameWithVersion), std::string(kProductName) + " v" + kLauncherVersion,
            "the application's name carries the version");
    CheckEq(std::string(kVersionLabel), std::string("v") + kLauncherVersion, "the version label");
    Check(std::string(kLauncherVersion) != "unknown", "the version comes from launcher/VERSION.txt");
    const float sizes[4][2] = {{metric::kMinWidth, metric::kMinHeight}, {metric::kStartWidth, metric::kStartHeight},
                               {1600, 1000}, {2560, 1440}};
    for (bool ready : {false, true}) {
        for (const auto& size : sizes) {
            const float w = size[0], h = size[1];
            const std::string what = std::string(ready ? "all-confirmed home" : "home") + " at " +
                                     std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
            FakeBackend b;
            if (ready) FillEverything(b);
            LauncherUi ui(renderer, b);
            ui.Frame(kDt, w, h, 1);
            const Rect t = ui.TitleRect(), v = ui.TitleVersionRect(), buttons = ui.HeaderButtonsRect();
            Check(t.w > 0 && v.w > 0 && v.h > 0, what + ": the title and its version are drawn");
            Check(v.x >= t.Right() + 6 && v.x <= t.Right() + 16, what + ": the version is just right of the title");
            Check(v.h < t.h * 0.7f, what + ": the version is much smaller than the title");
            Check(v.y >= t.y && v.Bottom() <= t.Bottom(), what + ": the version is on the title's line");
            Check(buttons.w > 0, what + ": the header's buttons are drawn");
            Check(v.Right() + 10 <= buttons.x, what + ": the version is clear of the header's buttons");
            Check(buttons.Right() <= w, what + ": the header's buttons fit the window");
            std::printf("  %s: title %.0f..%.0f, version %.0f..%.0f (y %.0f..%.0f), buttons %.0f..%.0f\n", what.c_str(),
                        t.x, t.Right(), v.x, v.Right(), v.y, v.Bottom(), buttons.x, buttons.Right());
        }
    }
}

// The Customized settings badge and box (tpw-port #94): no badge without edited .sam files; with them, a badge on the
// edition's tile (above the Gold Edition switch on the all-confirmed home, at the bottom of a small tile, which grows to
// hold it) that opens the list; the list warns of a line the game cannot read; Restore original puts a file back and
// leaves the list, only where an original is kept; Play works as normal with the edits; Escape closes the box.
void CheckEdited(SDL_Renderer* renderer) {
    auto click = [](LauncherUi& ui, const Rect& r) {
        ui.HandleEvent(MotionEvent(r.CentreX(), r.CentreY()));
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, r.CentreX(), r.CentreY()));
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    auto frames = [](LauncherUi& ui, int n) {
        for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
    };
    {
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        frames(ui, 2);
        Check(ui.EditedBadgeRect(0).w == 0 && ui.EditedBadgeRect(1).w == 0, "customized: no badge without edited files");
        EditUsSettings(b);
        frames(ui, 2);
        Rect badge = ui.EditedBadgeRect(0), us = ui.TileRect(0);
        Check(badge.w > 0 && us.Contains(badge.x, badge.y) && us.Contains(badge.Right(), badge.Bottom()),
              "customized: the US tile has the badge, inside it");
        Check(badge.Bottom() < ui.ReadyGoldRect(0).y, "customized: the badge is above the Gold Edition switch");
        Check(ui.EditedBadgeRect(1).w == 0, "customized: the European tile has none");
        Check(ui.EditedOpen() < 0 && ui.RestoreRect(0).w == 0, "customized: the box is closed before a click");

        // it does not block: Play starts the edition as before
        LaunchChoice choice;
        click(ui, ui.ReadyPlayRect(0));
        Check(ui.TakePlay(choice) && choice.edition == assets::kEditionUs, "customized: Play works with the edits");

        click(ui, badge);
        Check(ui.EditedOpen() == 0, "customized: the badge opens the US box");
        frames(ui, 1);
        Check(ui.RestoreRect(0).w > 0 && ui.RestoreRect(1).w > 0 && ui.RestoreRect(2).w > 0 && ui.RestoreRect(3).w == 0,
              "customized: a Restore original button a file");
        Check(ui.ReadyPlayRect(0).w == 0, "customized: the box covers the tiles");
        SDL_Event escape{};
        escape.type = SDL_EVENT_KEY_DOWN;
        escape.key.key = SDLK_ESCAPE;
        ui.HandleEvent(escape);
        frames(ui, 1);
        Check(ui.EditedOpen() < 0, "customized: Escape closes the box");

        ui.ShowEdited(0);
        frames(ui, 2);
        click(ui, ui.RestoreRect(2));   // med.sam: no original kept, the button is off
        Check(b.restored.empty() && b.edited[assets::kEditionUs].size() == 3,
              "customized: no restore without a kept original");
        click(ui, ui.RestoreRect(1));
        Check(b.restored == std::vector<std::string>{"data/levels/Online_Standard.sam"},
              "customized: Restore original puts back that file");
        frames(ui, 1);
        Check(ui.EditedOpen() == 0 && ui.RestoreRect(1).w > 0 && ui.RestoreRect(2).w == 0,
              "customized: the restored file leaves the list, the box stays open");
        click(ui, ui.RestoreRect(0));
        Check(b.restored.size() == 2 && b.restored[1] == "data/levels/Standard.sam", "customized: the second restore");
        // the last one cannot be restored here: the box stays, the badge too
        Check(ui.EditedOpen() == 0 && ui.RestoreRect(0).w > 0, "customized: the box stays while a file is left");
        b.edited[assets::kEditionUs].clear();   // as if the player deleted it and dropped the disc
        ui.ShowEdited(-1);
        frames(ui, 2);
        Check(ui.EditedBadgeRect(0).w == 0, "customized: with no edited file left, no badge");
    }
    {   // the small tiles: a badge at the bottom of the European one, the row taller, the field shorter
        FakeBackend plain;
        PartialUsEur(plain);
        LauncherUi before(renderer, plain);
        frames(before, 2);
        FakeBackend b;
        PartialUsEur(b);
        b.edited[assets::kEditionEur] = {{"data/med.sam", "/x/data/med.sam", true, 0}};
        LauncherUi ui(renderer, b);
        frames(ui, 2);
        Rect badge = ui.EditedBadgeRect(1), eu = ui.TileRect(1);
        Check(badge.w > 0 && eu.Contains(badge.x, badge.y) && eu.Contains(badge.Right(), badge.Bottom()),
              "customized: the small European tile has the badge, inside it");
        Check(ui.EditedBadgeRect(0).w == 0 && ui.EditedBadgeRect(2).w == 0, "customized: the other small tiles have none");
        Check(eu.h > before.TileRect(1).h && ui.TileRect(0).h == eu.h, "customized: the small tiles grow to hold it");
        click(ui, badge);
        Check(ui.EditedOpen() == 1, "customized: the small tile's badge opens the European box");
        frames(ui, 1);
        click(ui, ui.RestoreRect(0));
        Check(b.restored == std::vector<std::string>{"data/med.sam"} && ui.EditedOpen() < 0,
              "customized: restoring the only file closes the box");
        frames(ui, 2);
        Check(ui.EditedBadgeRect(1).w == 0 && ui.TileRect(1).h == before.TileRect(1).h,
              "customized: the badge goes and the tiles are as before");
    }
}

// The update banner (updater.h) in each of its states, on both homes, in the smallest window and the start size: under
// the title's row and clear of it, above the tiles, inside the window. The Settings box's "Check for updates": on by
// default, a click turns it off, keeps check_updates=0 and hides the banner. The first launch: no line about
// the check (the maintainer, 2026-10-25), no banner when nothing was found.
void CheckUpdateBanner(SDL_Renderer* renderer) {
    for (const char* state : {"found", "offline", "staging", "staged", "failed"}) {
        for (bool ready : {false, true}) {
            for (int size = 0; size < 2; ++size) {
                const float w = size == 0 ? metric::kStartWidth : metric::kMinWidth;
                const float h = size == 0 ? metric::kStartHeight : metric::kMinHeight;
                const std::string what = std::string("update banner ") + state + (ready ? ", all-confirmed home" : ", home") +
                                         " at " + std::to_string(static_cast<int>(w)) + "x" +
                                         std::to_string(static_cast<int>(h));
                FakeBackend b;
                if (ready) FillEverything(b);
                LauncherUi ui(renderer, b);
                std::unique_ptr<Updater> updater = MakeUpdater(b, state);
                ui.SetUpdater(updater.get());
                ui.Frame(kDt, w, h, 1);
                const Rect banner = ui.UpdateBannerRect();
                Check(banner.w > 0, what + ": shown");
                Check(banner.y >= ui.HeaderButtonsRect().Bottom() + 4 && banner.y >= ui.TitleRect().Bottom(),
                      what + ": below the title's row");
                Check(banner.x >= 0 && banner.Right() <= w, what + ": inside the window");
                for (int i = 0; i < 3; ++i)
                    Check(!Overlaps(banner, ui.TileRect(i)), what + ": clear of tile " + std::to_string(i));
                if (ready) Check(ui.ReadyPlayRect(0).y > banner.Bottom() + 100, what + ": the tiles keep their room");
            }
        }
    }
    {
        FakeBackend b;
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "found");
        ui.SetUpdater(updater.get());
        const float w = metric::kMinWidth, h = metric::kMinHeight;
        auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
        };
        ui.ShowSettings(true);
        frames(1);
        const auto inBox = [&](const Rect& r) { return r.y > metric::kMargin && r.Bottom() <= h - metric::kMargin; };
        ui.HandleEvent(MotionEvent(w * 0.5f, h * 0.5f));
        for (int notch = 0; notch < 60 && !inBox(ui.CheckUpdatesRect()); ++notch) {
            ui.HandleEvent(WheelEvent(-1));
            frames(1);
        }
        const Rect toggle = ui.CheckUpdatesRect();
        Check(toggle.w > 0 && inBox(toggle), "settings: the Check for updates row scrolls into the box");
        CheckEq(b.Setting(kCheckUpdatesKey), "", "settings: Check for updates is not written until changed");
        Check(updater->Enabled(), "settings: Check for updates is on by default");
        ui.HandleEvent(MotionEvent(toggle.CentreX(), toggle.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, toggle.CentreX(), toggle.CentreY()));
        frames(1);
        ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, toggle.CentreX(), toggle.CentreY()));
        frames(1);
        CheckEq(b.Setting(kCheckUpdatesKey), "0", "settings: a click turns Check for updates off and keeps it");
        Check(!updater->Enabled(), "settings: the updater hears of it");
        ui.ShowSettings(false);
        frames(1);
        Check(ui.UpdateBannerRect().w == 0, "settings: turned off, the banner goes");
    }
    {
        FakeBackend b;
        LauncherUi first(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "first");
        first.SetUpdater(updater.get());
        first.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(!first.Animating(), "first launch: no line about the check");
        Check(first.UpdateBannerRect().w == 0, "first launch: no banner when nothing was found");
        CheckEq(b.Setting(kCheckUpdatesKey), "", "first launch: nothing written about the check");
    }
}

// A file for an AppImage's update to replace, in `dir`.
std::string TestAppImage(const std::string& dir) {
    const std::filesystem::path file = std::filesystem::path(dir) / "relaunch.AppImage";
    std::ofstream(file) << "the old one";
    return file.u8string();
}

// "Update and Relaunch": one press builds the update, then the launcher starts the switch once and asks to quit once, and
// never while something is under way in it: it says what it waits for, and goes when that is over.
// `image`: the same of a Linux AppImage of this file, which waits for the same things; empty: of an install of the
// install script.
void CheckUpdateAndRelaunch(SDL_Renderer* renderer, const std::string& image) {
    const std::string kind = image.empty() ? "relaunch, " : "relaunch of an AppImage, ";
    const float w = metric::kMinWidth, h = metric::kMinHeight;
    // Only what the launcher does is looked at, not its pictures: a one-pixel viewport saves the drawing (Render).
    const SDL_Rect pixel{0, 0, 1, 1};
    SDL_SetRenderViewport(renderer, &pixel);
    // Runs `ui` for `seconds`, in the window's longest steps (window.cpp), or `n` short frames: how many times it asked
    // to quit.
    const auto steps = [&](LauncherUi& ui, float dt, int n) {
        int quits = 0;
        for (int i = 0; i < n; ++i) {
            ui.Frame(dt, w, h, 1);
            quits += ui.TakeQuit();
        }
        return quits;
    };
    const auto run = [&](LauncherUi& ui, float seconds) { return steps(ui, 0.1f, static_cast<int>(std::lround(seconds * 10))); };
    const auto cut = [](const std::string& text) { return text.size() < 3 || text.compare(text.size() - 3, 3, "...") == 0; };
    gSwitchStarts = true;

    for (bool ready : {false, true}) {   // the whole of it from the one press, on both homes
        const std::string what = kind + (ready ? "all-confirmed home: " : "home: ");
        FakeBackend b;
        if (ready) FillEverything(b);
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "found", true, image);
        ui.SetUpdater(updater.get());
        gSwitches = 0;
        Check(run(ui, 3) == 0 && gSwitches == 0, what + "nothing without the press");
        CheckEq(updater->ButtonText(), "Update and Relaunch", what + "the button's words");
        CheckEq(ui.UpdateBannerText(), "Version 0.0.9 is out", what + "the banner's words fit beside the button");
        const Rect button = ui.UpdateButtonRect(), banner = ui.UpdateBannerRect();
        Check(button.w > 0 && button.x > banner.x && button.Right() < banner.Right(), what + "the button is in the banner");
        int quits = 0;
        ClickAt(ui, button, [&](int n) { quits += steps(ui, kDt, n); });
        for (int i = 0; i < 2000 && updater->CurrentPhase() != Updater::Phase::Staged; ++i) {
            SDL_Delay(2);
            quits += steps(ui, 0, 1);
        }
        Check(updater->CurrentPhase() == Updater::Phase::Staged && quits == 0, what + "built");
        Check(run(ui, 0.5f) == 0 && gSwitches == 0, what + "the banner can be read first");
        CheckEq(ui.UpdateBannerText(), "Version 0.0.9 is ready. Relaunching", what + "the banner says so");
        Check(ui.UpdateButtonRect().w == 0, what + "no second button");
        Check(ui.Animating(), what + "the window keeps drawing until it goes");
        Check(run(ui, 5) == 1 && gSwitches == 1, what + "one switch, one quit");
    }

    {   // where the installer's CI clicks (PRESS_AT in .github/installer-ci/common.sh, $PressAt in win.ps1; 1000x720)
        FakeBackend b;
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "found", true, image);
        ui.SetUpdater(updater.get());
        ui.Frame(kDt, 1000, 720, 1);
        const Rect button = ui.UpdateButtonRect();
        Check(button.Contains(850, 92) && button.Contains(910, 108), kind + "the installer's CI presses the button: it is at " +
                  std::to_string(button.x) + "," + std::to_string(button.y) + " " + std::to_string(button.w) + "x" +
                  std::to_string(button.h));
    }
    {   // the switch does not start: the launcher stays and says why
        FakeBackend b;
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "staged", true, image);
        ui.SetUpdater(updater.get());
        gSwitches = 0;
        gSwitchStarts = false;
        Check(run(ui, 5) == 0 && gSwitches == 1, kind + "no switch: tried once, the launcher stays open");
        Check(ui.UpdateBannerText().rfind(image.empty() ? "Not updated: Could not start the switch"
                                                        : "Not updated: The launcher's file could not be replaced", 0) == 0,
              kind + "no switch: the banner says why: " + ui.UpdateBannerText());
        gSwitchStarts = true;
    }
    {   // the update fails: nothing is switched
        FakeBackend b;
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "failed", true, image);
        ui.SetUpdater(updater.get());
        gSwitches = 0;
        Check(run(ui, 5) == 0 && gSwitches == 0, kind + "the build failed: the launcher stays open");
    }
    {   // not an install of the install script
        FakeBackend b;
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "found", false);
        ui.SetUpdater(updater.get());
        ui.Frame(kDt, w, h, 1);
        CheckEq(updater->ButtonText(), "Update", kind + "another install: the button promises none");
        Check(ui.UpdateButtonRect().w > 0, kind + "another install: the button is there");
    }
    if (!image.empty())   // every reason fits beside its buttons
        for (const char* failure : appimage::kFailures) {
            SDL_setenv_unsafe("TPW_APPIMAGE_NOT_UPDATED", failure, 1);
            FakeBackend b;
            LauncherUi ui(renderer, b);
            ui.SetLogsFolder("/home/player/logs");
            std::unique_ptr<Updater> updater = MakeUpdater(b, "found", true, image);
            ui.SetUpdater(updater.get());
            ui.Frame(kDt, w, h, 1);
            CheckEq(ui.UpdateBannerText(), std::string("Not updated: ") + failure, kind + "a reason fits the smallest window");
        }
    // The Flatpak: how to update it, with the release page where that is the way. The same with an AppImage's place beside
    // it (`image`): a Flatpak never takes the AppImage's way.
    for (bool command : {true, false}) {
        const std::string what = command ? "the Flatpak with the themepark command: " : "the Flatpak without it: ";
        FakeBackend b;
        LauncherUi ui(renderer, b);
        ui.SetOpenUrl(FakeOpenUrl);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "found", false, image, {update::kFlatpakId, command});
        ui.SetUpdater(updater.get());
        Check(updater->InFlatpak() && !updater->AppImage() && !updater->UpdatesItself(), what + "the Flatpak, not an AppImage");
        ui.Frame(kDt, w, h, 1);
        CheckEq(updater->ButtonText(), "Update", what + "the button promises no relaunch");
        CheckEq(ui.NoticeText(), "", what + "nothing said before the press");
        gOpened.clear();
        gSwitches = 0;
        ClickAt(ui, ui.UpdateButtonRect(), [&](int n) { steps(ui, kDt, n); });
        CheckEq(ui.NoticeText(), command ? "To update, open a terminal and type: themepark update"
                                         : "To update, download the new Flatpak from the release page", what + "the notice");
        CheckEq(gOpened, command ? std::string() : updater->WhatsNewUrl(), what + "the page");
        Check(run(ui, 3) == 0 && gSwitches == 0 && updater->CurrentPhase() == Updater::Phase::Idle,
              what + "the launcher stays as it was");
    }

    // Each thing the player can be in the middle of: begun with the update just built, it holds the relaunch for as long
    // as it lasts, the banner (`banner`, on the home with nothing over it) or a notice says so, and its end lets it go.
    static const GameOptionsFolder folder("relaunch");
    GameFileLock game;
    struct Busy {
        std::string name, banner;
        std::function<void(LauncherUi&, FakeBackend&)> begin, end;
    };
    const auto check = [](FakeBackend& b) {   // a check of discs that runs until Release()
        FakeBackend::Script s;
        s.holdOpen = true;
        b.Queue(s);
    };
    const auto home = [](LauncherUi& ui, FakeBackend&) { ui.ShowScreen(LauncherUi::Screen::Home); };
    const Busy kBusy[] = {
        {"discs checked", "",
         [&](LauncherUi& ui, FakeBackend& b) {
             check(b);
             ui.OfferPaths({"/a/one.iso"});
         },
         [&](LauncherUi& ui, FakeBackend& b) {
             CheckEq(ui.RelaunchWaitsFor(), "the discs are checked", kind + "discs checked: what it waits for");
             b.Release();
             Check(run(ui, 3) == 0 && ui.CurrentScreen() == LauncherUi::Screen::Result && gSwitches == 0,
                   kind + "discs checked: their result can be read");
             ui.ShowScreen(LauncherUi::Screen::Home);
         }},
        {"files held over the window", "Version 0.0.9 is ready. The launcher relaunches when the drop is done",
         [](LauncherUi& ui, FakeBackend&) {
             ui.HandleEvent(DropEvent(SDL_EVENT_DROP_BEGIN));
             ui.HandleEvent(DropEvent(SDL_EVENT_DROP_POSITION, 300, 200));
         },
         [](LauncherUi& ui, FakeBackend&) { ui.HandleEvent(DropEvent(SDL_EVENT_DROP_COMPLETE)); }},
        {"a file window", "Version 0.0.9 is ready. The launcher relaunches when the file window is closed",
         [](LauncherUi& ui, FakeBackend&) { ui.CountFileDialog(true); },
         [](LauncherUi& ui, FakeBackend&) { ui.CountFileDialog(false); }},
        {"Settings", "", [](LauncherUi& ui, FakeBackend&) { ui.ShowSettings(true); },
         [](LauncherUi& ui, FakeBackend&) { ui.ShowSettings(false); }},
        {"an edition's check, Settings closed again",
         "Version 0.0.9 is ready. The launcher relaunches when the check of an edition is done",
         [&](LauncherUi& ui, FakeBackend& b) {
             b.FillAll(assets::kEditionUs);
             b.holdVerify = true;
             ui.ShowSettings(true);
             steps(ui, kDt, 2);
             ClickAt(ui, ui.VerifyButtonRect(0), [&](int n) { steps(ui, kDt, n); });
             ui.ShowSettings(false);
             run(ui, 5);   // the notice that it waits, read
         },
         [&](LauncherUi&, FakeBackend& b) {
             b.holdVerify = false;
             SDL_Delay(50);
         }},
        {"About", "", [](LauncherUi& ui, FakeBackend&) { ui.ShowAbout(true); },
         [](LauncherUi& ui, FakeBackend&) { ui.ShowAbout(false); }},
        {"Mods", "",
         [](LauncherUi& ui, FakeBackend&) {
             ui.SetMods({EnableStrikes()});
             ui.ShowMods(true);
         },
         [](LauncherUi& ui, FakeBackend&) { ui.ShowMods(false); }},
        {"the missing files", "", [](LauncherUi& ui, FakeBackend&) { ui.ShowMissing(0); },
         [](LauncherUi& ui, FakeBackend&) { ui.ShowMissing(-1); }},
        {"the customized settings", "", [](LauncherUi& ui, FakeBackend&) { ui.ShowEdited(0); },
         [](LauncherUi& ui, FakeBackend&) { ui.ShowEdited(-1); }},
        {"choosing what to play", "",
         [](LauncherUi& ui, FakeBackend& b) {
             FillEverything(b);
             ui.ShowScreen(LauncherUi::Screen::Play);
         },
         home},
        {"the button held", "Version 0.0.9 is ready. The launcher relaunches when you are done here",
         [](LauncherUi& ui, FakeBackend&) {
             ui.HandleEvent(MotionEvent(4, 4));
             ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, 4, 4));
         },
         [](LauncherUi& ui, FakeBackend&) { ui.HandleEvent(ButtonEvent(SDL_EVENT_MOUSE_BUTTON_UP, 4, 4)); }},
        {"a game playing", "Version 0.0.9 is ready. The launcher relaunches when the game has quit",
         [&](LauncherUi& ui, FakeBackend&) {
             ui.SetGameSettings(folder.source);
             Check(game.Take(folder.source.userFolder(1)), kind + "a game playing: the test's game has its folder");
         },
         [&](LauncherUi&, FakeBackend&) { game.Release(); }},
    };
    for (const Busy& busy : kBusy) {
        const std::string what = kind + busy.name + ": ";
        FakeBackend b;
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "staged", true, image);
        ui.SetUpdater(updater.get());
        gSwitches = 0;
        Check(run(ui, 0.5f) == 0, what + "not gone yet");
        busy.begin(ui, b);
        ui.Frame(kDt, w, h, 1);
        ui.Frame(kDt, w, h, 1);
        if (busy.banner.empty())
            Check(ui.NoticeRect().w > 0, what + "a notice says the update is ready");
        else
            CheckEq(ui.UpdateBannerText(), busy.banner, what + "the banner says what it waits for");
        Check(run(ui, 6) == 0 && gSwitches == 0, what + "the launcher stays open");
        Check(!ui.RelaunchWaitsFor().empty() && updater->CurrentPhase() == Updater::Phase::Staged, what + "it waits");
        busy.end(ui, b);
        Check(run(ui, 0.5f) == 0, what + "not under the player's hand");
        Check(run(ui, 8) == 1 && gSwitches == 1, what + "over: one switch, one quit");
        Check(!cut(ui.UpdateBannerText()), what + "the banner's words fit");
    }

    {   // Play pressed before it goes: the game plays, nothing is switched (the update waits built for another press)
        FakeBackend b;
        FillEverything(b);
        LauncherUi ui(renderer, b);
        std::unique_ptr<Updater> updater = MakeUpdater(b, "staged", true, image);
        ui.SetUpdater(updater.get());
        gSwitches = 0;
        int quits = run(ui, 0.5f);
        ClickAt(ui, ui.ReadyPlayRect(0), [&](int n) { quits += steps(ui, kDt, n); });
        quits += run(ui, 5);
        LaunchChoice choice;
        Check(quits == 0 && gSwitches == 0 && ui.TakePlay(choice), kind + "Play pressed: Play wins");
    }
    SDL_SetRenderViewport(renderer, nullptr);
}

// The real backend over an empty data folder: neither edition asks for a program of the game, so each edition is
// counted exactly as the importer counts it and the program's record is optional. The folder is made under the screens
// folder and removed again.
void CheckNoProgram(const std::string& screens) {
    namespace fs = std::filesystem;
    const fs::path pref = fs::path(screens) / "no-program";
    std::error_code ec;
    fs::remove_all(pref, ec);
    fs::create_directories(pref, ec);
    {
        ImporterBackend backend(pref.string());
        std::string err;
        Check(backend.Open(err), "no program: the data folder opens: " + err);
        if (backend.importer()) {
            for (Edition edition : {assets::kEditionUs, assets::kEditionEur}) {
                const EditionStatus raw = backend.importer()->Status(edition);
                const EditionStatus status = backend.Status(edition);
                Check(status.required == raw.required, "no program: an edition is counted as the importer counts it");
                Check(status.missingFiles[assets::kSourceMacCd] == raw.missingFiles[assets::kSourceMacCd],
                      "no program: nothing more is missing from the US Mac CD");
            }
            for (size_t i = 0; i < assets::ManifestRecordCount(); ++i)
                if (assets::ManifestRecords()[i].group == assets::kGroupProgram)
                    Check((assets::ManifestRecords()[i].flags & assets::kFlagRequired) == 0,
                          "no program: the program's record is optional");
        }
    }
    fs::remove_all(pref, ec);
}

// The launcher's settings kept over the importer's write of launcher.ini on Play (KeepSettings): the Play saves the
// edition chosen with the importer's older copy of the file, which drops what the window saved since it opened (the
// Mods box's switches came back off after a game, 0.3.2). The real backend over an empty data folder, made under the
// screens folder and removed again.
void CheckKeepSettings(const std::string& screens) {
    namespace fs = std::filesystem;
    const fs::path pref = fs::path(screens) / "keep-settings";
    std::error_code ec;
    fs::remove_all(pref, ec);
    fs::create_directories(pref, ec);
    const auto saved = [&](const std::string& key) {
        assets::LauncherIni ini;
        std::string err;
        if (!assets::LoadLauncherIni((pref / "launcher.ini").string(), ini, err)) return std::string("(no file)");
        for (const auto& kv : ini.extra)
            if (kv.first == key) return kv.second;
        return std::string("(absent)");
    };
    {
        ImporterBackend backend(pref.string());
        std::string err;
        Check(backend.Open(err), "keep settings: the data folder opens: " + err);
        Check(backend.SaveSetting("mod.test-on", "1", err), "keep settings: a mod switched on is saved: " + err);
        Check(backend.SaveSetting("mod.test-off", "0", err), "keep settings: a mod switched off is saved: " + err);
        Check(backend.SaveSetting(kSkipIntroKey, "1", err), "keep settings: Skip the intro films is saved: " + err);
        Check(backend.SaveSetting(kFarZoomKey, "1", err), "keep settings: Zoom out further is saved: " + err);
        Check(backend.SaveSetting(kFreeCameraKey, "1", err), "keep settings: Free camera is saved: " + err);
        Check(backend.SaveSetting(kFreeFlySpeedKey, "2.5", err), "keep settings: the fly speed is saved: " + err);
        Check(backend.SaveSetting(kDrawDistanceKey, "whole", err), "keep settings: Draw distance is saved: " + err);
        Check(backend.SaveSetting(kHideLightningFlashKey, "1", err), "keep settings: Hide lightning flash is saved: " + err);
        Check(backend.SaveSetting("mod.test-unlisted", "1", err), "keep settings: another key is saved: " + err);
        CheckEq(saved("mod.test-on"), "1", "keep settings: the switch is in the file before Play");
        backend.SetLastChoice(assets::EditionName(assets::kEditionUs), err);   // what Play does
        KeepSettings(backend, pref.string(), {"mod.test-on", "mod.test-off"});
        CheckEq(saved("mod.test-on"), "1", "keep settings: a mod switched on stays on after Play");
        CheckEq(saved("mod.test-off"), "0", "keep settings: a mod switched off stays off after Play");
        CheckEq(saved(kSkipIntroKey), "1", "keep settings: Skip the intro films stays after Play");
        CheckEq(saved(kFarZoomKey), "1", "keep settings: Zoom out further stays after Play");
        CheckEq(saved(kFreeCameraKey), "1", "keep settings: Free camera stays after Play");
        CheckEq(saved(kFreeFlySpeedKey), "2.5", "keep settings: the fly speed stays after Play");
        CheckEq(saved(kDrawDistanceKey), "whole", "keep settings: Draw distance stays after Play");
        CheckEq(saved(kHideLightningFlashKey), "1", "keep settings: Hide lightning flash stays after Play");
        CheckEq(saved("mod.test-unlisted"), "(absent)", "keep settings: only the keys named are written again");
        CheckEq(saved("mod.test-never"), "(absent)", "keep settings: a key never saved is not written");
    }
    fs::remove_all(pref, ec);
}

}  // namespace

// What a card and a result say of an edition's files, in every case: the optional ones (a manifest record that is neither
// required nor a film, such as the start pictures of data/Init/400 and 512) never make "all ... matched" false beside
// "of a different version", nor a count that reads as more missing than Play waits for. A Mac font is its resource fork (the
// file itself is empty): one without it is a needed file still missing, never "741 of 741 needed files" on a locked card.
void CheckNeededCounts() {
    const ManifestRecord* records = assets::ManifestRecords();
    enum What { None, One, Half, All, Owners };
    struct Case {
        const char* name;
        What optional;      // the optional files the drop lacks
        bool differ;        // they, and the needed ones it lacks, are there in another version
        What needed;        // the needed files it lacks (All: every second one)
        bool film;          // it lacks an intro film
        What forks = None;  // the Mac fonts' resource forks it lacks (Owners: all of them, and the fonts too)
    };
    const Case cases[] = {
        {"all matched", None, false, None, false},
        {"optional differ", All, true, None, false},
        {"optional absent", All, false, None, false},
        {"one optional absent", One, false, None, false},
        {"one needed missing", None, false, One, false},
        {"one needed differs", None, true, One, false},
        {"many missing", None, false, All, false},
        {"optional differ, one needed missing", All, true, One, false},
        {"optional absent, one needed missing", All, false, One, false},
        {"optional absent, many missing", All, false, All, false},
        {"a film missing", None, false, None, true},
        {"optional differ, a film missing", All, true, None, true},
        {"a film and one needed missing", None, false, One, true},
        {"one font's fork missing", None, false, None, false, One},
        {"half the fonts' forks missing", None, false, None, false, Half},
        {"all the fonts' forks missing", None, false, None, false, All},
        {"all the fonts' forks differ", None, true, None, false, All},
        {"the fonts and their forks missing", None, false, None, false, Owners},
        {"all the fonts' forks and one needed missing", None, false, One, false, All},
        {"optional absent, all the fonts' forks missing", All, false, None, false, All},
        {"a film and all the fonts' forks missing", None, false, None, true, All},
    };
    for (Edition e : {assets::kEditionUs, assets::kEditionEur, assets::kEditionUsPc, assets::kEditionEurPc}) {
        std::vector<size_t> needed, optional, films, forks;
        std::map<std::string, size_t> forkOf;   // a font to its fork's record
        for (size_t i = 0; i < assets::ManifestRecordCount(); ++i) {
            const ManifestRecord& r = records[i];
            if (!(r.editions & e)) continue;
            if (SideFile(r)) {
                if (!(r.flags & assets::kFlagRequired)) continue;
                const std::string dest = r.dest;
                forks.push_back(i);
                forkOf[dest.substr(0, dest.rfind('.'))] = i;
                continue;
            }
            if (r.group == assets::kGroupMovies) films.push_back(i);
            else (r.flags & assets::kFlagRequired ? needed : optional).push_back(i);
        }
        const bool windows = assets::IsWindowsEdition(e);
        CheckEq(FormatCount(forks.size()), windows ? "0" : "17", std::string("the fonts' forks: ") + assets::EditionName(e));
        for (const Case& c : cases) {
            if (c.forks != None && forks.empty()) continue;
            const std::string at = std::string(assets::EditionName(e)) + ", " + c.name;
            std::set<size_t> lack;
            ImportReport report;
            auto drop = [&](size_t i) {
                lack.insert(i);
                if (c.differ && records[i].group != assets::kGroupMovies) report.differentVersions.push_back(records[i].dest);
            };
            for (size_t k = 0; k < optional.size() && c.optional != None; ++k)
                if (c.optional == All || k == 0) drop(optional[k]);
            for (size_t k = 0; k < needed.size() && c.needed != None; ++k)
                if (c.needed == All ? k % 2 == 0 : k == 0) drop(needed[k]);
            for (size_t k = 0; k < forks.size() && c.forks != None; ++k)
                if (c.forks == One ? k == 0 : c.forks != Half || k % 2 == 0) drop(forks[k]);
            size_t missing = 0, onPc = 0;   // onPc: of them, those the European PC CD has
            for (size_t i : needed) {
                onPc += lack.count(i) && records[i].source == assets::kSourcePcCd;
                const auto fork = forkOf.find(records[i].dest);
                if (c.forks == Owners && fork != forkOf.end()) drop(i);
                missing += lack.count(i) || (fork != forkOf.end() && lack.count(fork->second));
            }
            if (c.film)
                for (size_t i : films)
                    if (std::string(records[i].dest).find("/jug.") != std::string::npos) drop(i);
            FakeBackend b;
            EditionStatus before[6];
            b.AllStatuses(before);
            b.Fill(e, [&](size_t i, const ManifestRecord&) { return !lack.count(i); });
            b.AllStatuses(report.status);
            report.written = b.CountFiles(e);
            const EditionStatus& s = report.status[StatusIndex(e)];
            const TileText tile = DescribeTile(s);
            const ResultText result = DescribeResult(report, before);
            Check(s.needed == needed.size() && s.neededPresent == needed.size() - missing, "needed files counted: " + at);
            Check(s.unlocked == (missing == 0) && s.unlocked == (NeededShare(s) == 1.0f), "ready when none is missing: " + at);
            Check(s.unlocked == (s.neededPresent == s.needed), "every needed file there is ready, and only that: " + at);
            Check(s.missingFiles[assets::kSourceMacCd] + s.missingFiles[assets::kSourcePcCd] == missing + c.film,
                  "the files still missing are those the count lacks: " + at);
            const std::string count = FormatCount(needed.size() - missing) + " of " + FormatCount(needed.size()) +
                                      " needed files";
            const std::string ready = c.film ? "eady to play (files missing, minimal effect)"
                                             : "eady to play (all needed files matched)";
            CheckEq(tile.state, missing ? count : "R" + ready, "tile: " + at);
            if (!missing)
                Check(tile.detail.find(Files(s.filesPresent) + " confirmed") == 0, "tile detail: " + at + ": " + tile.detail);
            const GameDataRow row =
                GameDataRows(report.status, {}, {})[e == assets::kEditionEur || e == assets::kEditionEurPc ? 1 : 0];
            Check(row.unlocked == (missing == 0) && row.fraction == NeededShare(s), "the About box's bar: " + at);
            if (missing) CheckEq(row.line, count + " confirmed. " + tile.detail, "the About box's line: " + at);
            else Check(row.line.find(Files(s.filesPresent) + " confirmed") != std::string::npos,
                       "the About box's line: " + at + ": " + row.line);
            const std::string label = std::string(EditionTitle(e)) + (windows ? " (Windows disc)" : "");
            std::string all = result.headline;
            for (const std::string& line : result.lines) all += "\n" + line;
            Check(all.find("\n" + label + ": " + (missing ? count + " confirmed" : "r" + ready) + "\n") != std::string::npos,
                  "result line: " + at + ":\n" + all);
            Check(result.good == (missing == 0) && all.find("all files matched") == std::string::npos, "result: " + at);
            if (c.forks != None) {
                const std::string pc = "the European PC CD", mac = "the US Mac CD";
                const std::string where = onPc ? FormatCount(onPc) + " on " + pc + " and " + FormatCount(missing + c.film - onPc)
                                          : missing + c.film == 1 ? "it is" : "they are";
                CheckEq(tile.detail, "Drag in " + (onPc ? pc + " and " : "") + mac + " to unlock",
                        "the disc that has the forks: " + at);
                CheckEq(result.headline, Files(missing + c.film) + " still missing: " + where + " on " + mac,
                        "result headline: " + at);
            }
            const size_t others = report.differentVersions.size();
            if (result.headline.find("Older pressing, ") == 0)
                CheckEq(result.headline, "Older pressing, " + count + " confirmed", "older pressing headline: " + at);
            else
                Check((all.find("\n" + Files(others) + " of a different version (not used)\n") != std::string::npos) ==
                          (others > 0), "the other versions: " + at + ":\n" + all);
            std::printf("  %-52s %s | %s\n", at.c_str(), tile.state.c_str(), result.headline.c_str());
        }
        if (forks.empty()) continue;
        // A drop that brings forks alone, first some and then the rest: no file of its own is new, and the edition's line
        // still says how far it is.
        const std::string at = std::string(assets::EditionName(e)) + ", forks alone";
        FakeBackend b;
        EditionStatus before[6];
        b.Fill(e, [&](size_t i, const ManifestRecord&) { return std::find(forks.begin(), forks.end(), i) == forks.end(); });
        b.AllStatuses(before);
        for (const size_t left : {size_t(8), size_t(0)}) {
            ImportReport report;
            b.Fill(e, [&](size_t i, const ManifestRecord&) {
                const auto fork = std::find(forks.begin(), forks.end(), i);
                return fork != forks.end() && static_cast<size_t>(forks.end() - fork) > left;
            });
            b.AllStatuses(report.status);
            report.written = left ? forks.size() - left : 8;
            const ResultText result = DescribeResult(report, before);
            const std::string line = std::string(EditionTitle(e)) + ": " +
                                     (left ? FormatCount(needed.size() - left) + " of " + FormatCount(needed.size()) +
                                                 " needed files confirmed"
                                           : "ready to play (all needed files matched)");
            Check(std::find(result.lines.begin(), result.lines.end(), line) != result.lines.end(),
                  at + ", " + FormatCount(left) + " left: no line \"" + line + "\" under \"" + result.headline + "\"");
            std::copy(std::begin(report.status), std::end(report.status), std::begin(before));
        }
    }
}

// What an opened row says of saved parks, for each level: in red where parks will need the mod or stay changed.
void CheckModLevels(SDL_Renderer* renderer) {
    const std::vector<std::pair<ModRow, std::string>> levels = {
        {Ps2Characters(), "Saved games: unchanged"},
        {EnableStrikes(), "Saved games: a park saved with it on opens and plays with it off; some values in it differ"},
        {Ps1RidesConverted(), "Saved games: a park that uses anything from it opens only while it is on"},
        {NewCapacities(), "Saved games: what it changes in a park cannot be undone"},
    };
    for (const bool smallest : {false, true}) {
        for (const auto& [row, line] : levels) {
            const std::string what = "mod levels" + std::string(smallest ? " at the smallest size" : "") + ": " + row.id;
            FakeBackend b;
            FillEverything(b);
            LauncherUi ui(renderer, b);
            const auto frames = [&](int n) {
                for (int i = 0; i < n; ++i)
                    ui.Frame(kDt, smallest ? metric::kMinWidth : metric::kStartWidth, smallest ? metric::kMinHeight : metric::kStartHeight, 1);
            };
            ui.SetMods({row});
            ui.ShowMods(true);
            frames(2);
            CheckEq(ui.ModFactsShown(0, false), "", what + ": a closed row says nothing of it");
            ClickAt(ui, ui.ModOpenRect(0), frames);
            frames(2);
            const std::string all = ui.ModFactsShown(0, false), red = ui.ModFactsShown(0, true);
            Check(all.find(line + " Conflicts") != std::string::npos, what + ": the opened row says \"" + line + "\", got \"" + all + "\"");
            const bool warns = row.saves == ModSaves::kNeedsMod || row.saves == ModSaves::kPermanent;
            CheckEq(red, warns ? line : "", what + ": red where it is a warning");
        }
    }
}

// The box for a park the game did not open for its mods (held_park.h): it offers to turn them on only where that opens the
// park, asks what the Mods box asks, and otherwise says what stands in the way; the note goes with the answer.
void CheckHeldPark(SDL_Renderer* renderer) {
    struct Case {
        const char* what;
        std::string note;
        std::vector<ModRow> mods;
        std::string title;                // empty: no box
        std::vector<std::string> lines;
        bool offer = false;
    };
    const std::string ps1 = "Turn on PlayStation rides? From now on, a saved park that uses anything from it will open only while it is on.";
    const std::string tpi = "Turn on " + std::string(kTpiModName) + "? From now on, a saved park that uses anything from it will open only while it is on.";
    const std::string one = "A park needs a mod that is off", more = "A park needs mods that are off", cannot = "A park could not be opened";
    const auto absent = [](const std::string& name) { return "It needs " + name + ", a mod this copy of the game does not have."; };
    ModRow strikesOut = NoStrikes();
    strikesOut.editions[0] = true;
    const std::vector<Case> cases = {
        {"no note", "", {Ps1RidesConverted()}, "", {}},
        {"one mod", "ps1-rides;;0;0", {Ps1RidesConverted(), EnableStrikes()}, one, {ps1}, true},
        {"two mods", "ps1-rides|tpi-worlds;;0;0", {Ps1RidesConverted(), TpiWorldsConverted()}, more, {ps1, tpi}, true},
        {"a mod that asks nothing", "enable-strikes;;0;0", {EnableStrikes()}, one, {"Turn on Enable strikes?"}, true},
        {"a permanent mod", "new-capacities;;0;0", {NewCapacities()}, one,
         {"Turn on New capacities? What it changes in a saved park cannot be undone, even by turning it off again."}, true},
        {"Gold rides too", "ps1-rides;;1;0", {Ps1RidesConverted()}, one, {ps1, "It also needs 1 ride of the Gold Edition."}, true},
        {"a mod without its files", "ps1-rides;;0;0", {Ps1Rides()}, cannot,
         {"It needs PlayStation rides, which cannot be turned on yet. " + ContentModLockedText("ps1")}},
        {"one of two without its files", "ps1-rides|tpi-worlds;;2;0", {Ps1Rides(), TpiWorldsConverted()}, cannot,
         {"It needs PlayStation rides, which cannot be turned on yet. " + ContentModLockedText("ps1"),
          "It needs " + std::string(kTpiModName) + ", which is off.", "It also needs 2 rides of the Gold Edition."}},
        {"a mod not in this copy", ";Luxury spas;0;0", {Ps1RidesConverted()}, cannot, {absent("Luxury spas")}},
        {"a mod gone since", "luxury-spas;;0;0", {Ps1RidesConverted()}, cannot, {absent("luxury-spas")}},
        {"one here, one not", "ps1-rides;Luxury spas;0;0", {Ps1RidesConverted()}, cannot,
         {absent("Luxury spas"), "It needs PlayStation rides, which is off."}},
        {"six not in this copy", ";A|B|C|D|E|F;0;0", {Ps1RidesConverted()}, cannot,
         {absent("A"), absent("B"), absent("C"), "It needs 3 more mods this copy of the game does not have."}},
        {"rides of no mod too", "ps1-rides;;0;1", {Ps1RidesConverted()}, cannot,
         {"It needs PlayStation rides, which is off.", "It also needs rides this copy of the game does not have."}},
        {"nonsense", "|||;;;;;;||;x", {Ps1RidesConverted()}, "", {}},
    };
    SDL_Event escape{};
    escape.type = SDL_EVENT_KEY_DOWN;
    escape.key.key = SDLK_ESCAPE;
    for (const bool smallest : {false, true}) {
        const float w = smallest ? metric::kMinWidth : metric::kStartWidth, h = smallest ? metric::kMinHeight : metric::kStartHeight;
        for (const Case& c : cases) {
            const std::string what = "held park" + std::string(smallest ? " at the smallest size: " : ": ") + c.what;
            // how it is answered: the first button, the second, Escape
            for (int answer = 0; answer < 3; ++answer) {
                if (answer == 0 && !c.offer && !c.title.empty()) continue;
                FakeBackend b;
                FillEverything(b);
                b.settings[launcher::kHeldParkKey] = c.note;
                LauncherUi ui(renderer, b);
                const auto frames = [&](int n) {
                    for (int i = 0; i < n; ++i) ui.Frame(kDt, w, h, 1);
                };
                ui.SetMods(c.mods);
                frames(2);
                CheckEq(ui.HeldParkTitle(), c.title, what + ": its title");
                Check(ui.HeldParkLines() == c.lines, what + ": its lines");
                const Rect yes = ui.HeldParkYesRect(), no = ui.HeldParkNoRect();
                Check((yes.w > 0) == c.offer, what + ": offers to turn on only what opens the park");
                if (c.title.empty()) {
                    Check(no.w == 0, what + ": no box");
                    break;
                }
                for (const Rect& r : {yes, no})
                    Check(r.w == 0 || (r.x >= 0 && r.Right() <= w && r.y >= 0 && r.Bottom() <= h - 20), what + ": its buttons are in the window");
                Check(no.w > 0 && !Overlaps(yes, no), what + ": its buttons are apart");
                CheckEq(b.Setting(launcher::kHeldParkKey), c.note, what + ": the note stays until the answer");
                for (size_t i = 0; i < c.mods.size(); ++i) Check(!ui.ModOn(i), what + ": nothing is on before the answer");
                if (answer == 0) ClickAt(ui, yes, frames);
                else if (answer == 1) ClickAt(ui, no, frames);
                else ui.HandleEvent(escape);
                frames(2);
                Check(ui.HeldParkTitle().empty() && ui.HeldParkNoRect().w == 0, what + ": the answer closes the box");
                CheckEq(b.Setting(launcher::kHeldParkKey), "", what + ": and the note goes");
                const launcher::HeldPark park = launcher::ReadHeldPark(c.note);
                for (size_t i = 0; i < c.mods.size(); ++i) {
                    const bool on = answer == 0 && std::find(park.mods.begin(), park.mods.end(), c.mods[i].id) != park.mods.end();
                    Check(ui.ModOn(i) == on, what + ": " + c.mods[i].id + (on ? " is on" : " stays off"));
                    CheckEq(b.Setting(ModKey(c.mods[i].id)), on ? "1" : "", what + ": " + c.mods[i].id + " is kept so");
                }
            }
        }
    }

    const auto start = [&](FakeBackend& b, const std::string& note) {
        FillEverything(b);
        b.settings[launcher::kHeldParkKey] = note;
    };
    {   // a mod already on: no box, and the note goes by itself
        FakeBackend b;
        start(b, "ps1-rides;;0;0");
        b.settings[ModKey("ps1-rides")] = "1";
        LauncherUi ui(renderer, b);
        ui.SetMods({Ps1RidesConverted()});
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.HeldParkTitle().empty() && b.Setting(launcher::kHeldParkKey).empty(), "held park: a mod that is on asks nothing, and the note goes");
    }
    {   // the setting cannot be kept: the box stays, nothing is on
        FakeBackend b;
        start(b, "ps1-rides;;0;0");
        b.saveFailureKey = ModKey("ps1-rides");
        LauncherUi ui(renderer, b);
        const auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods({Ps1RidesConverted()});
        frames(2);
        ClickAt(ui, ui.HeldParkYesRect(), frames);
        frames(2);
        Check(!ui.ModOn(0) && ui.HeldParkTitle() == one, "held park: a setting that cannot be kept leaves the box open");
        CheckEq(b.Setting(launcher::kHeldParkKey), "ps1-rides;;0;0", "held park: and the note");
    }
    {   // two that cannot be on together: never both on
        FakeBackend b;
        start(b, "enable-strikes|no-strikes;;0;0");
        LauncherUi ui(renderer, b);
        const auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        };
        ui.SetMods({EnableStrikes(), strikesOut});
        frames(2);
        ClickAt(ui, ui.HeldParkYesRect(), frames);
        frames(2);
        Check(ui.ModOn(0) && !ui.ModOn(1) && ui.HeldParkTitle() == cannot &&
                  ui.HeldParkLines() == std::vector<std::string>{"It needs No strikes, which cannot be turned on yet. It cannot be on with Enable strikes, which is on."},
              "held park: two mods that cannot be on together are not turned on together");
    }
    {   // behind another box it waits
        FakeBackend b;
        start(b, "ps1-rides;;0;0");
        LauncherUi ui(renderer, b);
        ui.SetMods({Ps1RidesConverted()});
        ui.ShowMods(true);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        Check(ui.HeldParkTitle().empty(), "held park: waits while the Mods box is open");
        ui.ShowMods(false);
        ui.Frame(kDt, metric::kStartWidth, metric::kStartHeight, 1);
        CheckEq(ui.HeldParkTitle(), one, "held park: and asks once it is closed");
    }
}

int main(int argc, char** argv) {
    bool languageOnly = false, headlinesOnly = false, relaunchOnly = false, modsOnly = false;
    std::string dir;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--language-only") languageOnly = true;
        else if (std::string(argv[i]) == "--headlines-only") headlinesOnly = true;
        else if (std::string(argv[i]) == "--counts-only") {   // the file counts' texts alone, likewise
            CheckNeededCounts();
            std::printf("%d checks, %d failures\n", g_checks, g_failures);
            return g_failures ? 1 : 0;
        }
        else if (std::string(argv[i]) == "--relaunch-only") relaunchOnly = true;
        else if (std::string(argv[i]) == "--mods-only") modsOnly = true;
        else if (dir.empty()) dir = argv[i];
        else {
            std::fprintf(stderr, "usage: %s [--language-only | --headlines-only | --counts-only | --relaunch-only | --mods-only] [screens-directory]\n", argv[0]);
            return 1;
        }
    }
    if (dir.empty()) {
        const char* env = std::getenv("TPW_UI_SCREENS_DIR");
        dir = env && *env ? env : TPW_UI_SCREENS_DEFAULT;
    }
    if (!SDL_CreateDirectory(dir.c_str())) {
        std::fprintf(stderr, "cannot create %s: %s\n", dir.c_str(), SDL_GetError());
        return 1;
    }

    if (!languageOnly && !headlinesOnly && !relaunchOnly && !modsOnly) {
        CheckTexts();
        CheckNeededCounts();
        CheckNoProgram(dir);
        CheckKeepSettings(dir);
    }

    SDL_Surface* scratch = SDL_CreateSurface(320, 240, SDL_PIXELFORMAT_XRGB8888);
    SDL_Renderer* renderer = scratch ? SDL_CreateSoftwareRenderer(scratch) : nullptr;
    Check(renderer != nullptr, std::string("software renderer: ") + SDL_GetError());
    if (renderer && headlinesOnly) {   // the import headlines alone, to run them many times by themselves
        CheckImportHeadlines(renderer);
        CheckUpdate20(renderer);
        CheckInstallerHeadline(renderer);
        CheckProblemLines();
    } else if (renderer && relaunchOnly) {   // "Update and Relaunch" alone, likewise
        for (const std::string& image : {std::string(), TestAppImage(dir)}) CheckUpdateAndRelaunch(renderer, image);
    } else if (renderer && modsOnly) {   // what the Mods box says and asks of saved parks alone, likewise
        CheckModQuestions(renderer);
        CheckModLevels(renderer);
        CheckHeldPark(renderer);
    } else if (renderer) {
        CheckLanguages(renderer);
        CheckLanguageUnlocks(renderer);
        if (!languageOnly) {
            CheckButton(renderer);
            CheckDrops(renderer);
            CheckImportHeadlines(renderer);
            CheckUpdate20(renderer);
            CheckInstallerHeadline(renderer);
            CheckProblemLines();
            CheckReady(renderer);
            CheckDropOverlay(renderer);
            CheckWindowsReady(renderer);
            CheckTilePlay(renderer);
            CheckScroll(renderer);
            CheckSettingsScroll(renderer);
            CheckVisitorLooks(renderer);
            CheckDrawDistance(renderer);
            CheckSoundPanSwitch(renderer);
            CheckRideBadgesSwitch(renderer);
            CheckLightningFlashSwitch(renderer);
            CheckGameOptions(renderer);
            CheckSeveralKeysSwitch(renderer);
            CheckWasdCameraSwitch(renderer);
            CheckFreeCameraSwitch(renderer);
            CheckOnlineServerField(renderer);
            CheckFrameRateSlider(renderer);
            CheckRendererRow(renderer);
            CheckFillNotchRow(renderer);
            CheckMods(renderer);
            CheckModQuestions(renderer);
            CheckModLevels(renderer);
            CheckHeldPark(renderer);
            CheckGameData(renderer);
            CheckVersionAndLogs(renderer);
            CheckTitleVersion(renderer);
            CheckHeaderAndSizes(renderer);
            CheckUpdateBanner(renderer);
            for (const std::string& image : {std::string(), TestAppImage(dir)}) CheckUpdateAndRelaunch(renderer, image);
            CheckEdited(renderer);
        }
    }
    if (renderer) SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(scratch);

    // TPW_UI_SHOTS: draw only the pictures whose names hold one of its comma-separated parts (a quicker run while
    // working on a screen; the ctest draws them all).
    const char* only = std::getenv("TPW_UI_SHOTS");
    const auto wanted = [&](const std::string& name) {
        if (headlinesOnly || relaunchOnly || modsOnly) return false;
        if (languageOnly) return name == "80-language-official-unlocked" || name == "81-language-unofficial-unlocked";
        if (only == nullptr || *only == 0) return true;
        std::string parts = only;
        for (size_t at = 0; at <= parts.size();) {
            const size_t end = std::min(parts.find(',', at), parts.size());
            const std::string part = parts.substr(at, end - at);
            if (!part.empty() && name.find(part) != std::string::npos) return true;
            at = end + 1;
        }
        return false;
    };
    for (const Shot& shot : Shots())
        if (wanted(shot.name))
            for (int scale : {1, 2}) Render(dir, shot, scale);

    for (const std::string& path : g_written) std::printf("wrote %s\n", path.c_str());
    std::printf("launcher_ui: %d checks, %d failed, %zu pictures\n", g_checks, g_failures, g_written.size());
    SDL_Quit();
    return g_failures ? 1 : 0;
}
