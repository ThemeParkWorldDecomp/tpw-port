// appimage_update_tests.cpp: "Update and Relaunch" of the Linux AppImage (launcher/ui/appimage_update.h), with no internet
// and no AppImage: the "AppImages" are small files the test makes, the release is two strings, and a started launcher is
// what the test says it does. Every way an update can fail is made to happen once, and after each one the launcher's file
// is looked at: it has to be a whole launcher, the old or the new. On macOS and Linux the last part starts real programs
// (shell scripts). The real thing, on a real AppImage: .github/installer-ci/appimage_e2e.py.
#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#ifndef _WIN32
#include <signal.h>
#include <unistd.h>
#endif

#include "appimage_update.h"
#include "sha256.h"
#include "updater.h"

namespace fs = std::filesystem;
using namespace tpw;
namespace ai = tpw::ui::appimage;

namespace {

int gFailures = 0, gChecks = 0;

void Check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) {
        ++gFailures;
        std::fprintf(stderr, "FAILED: %s\n", what.c_str());
    }
}
void CheckEq(const std::string& got, const std::string& want, const std::string& what) {
    Check(got == want, what + ": \"" + got + "\", not \"" + want + "\"");
}

std::string Read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
void Write(const fs::path& file, const std::string& text) {
    std::ofstream(file, std::ios::binary) << text;
    std::error_code ec;
    fs::permissions(file, fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read, ec);
}
// A launcher of a version, as far as these tests go: what it prints when it is run.
std::string Launcher(const std::string& version) {
    return "#!/bin/sh\necho 'STP/TPW Launcher v" + version + "'\necho 'build: test'\n";
}
std::string Sum(const std::string& text) {
    assets::Sha256 hash;
    hash.Update(text.data(), text.size());
    return hash.Final().Hex();
}

// What the launcher of NAME in a folder of its own has around it, and the release it is offered.
struct World {
    fs::path folder;
    ai::Place place;
    ai::Tools tools;
    std::string release = "0.9.1", asset = Launcher("0.9.1"), sums;
    net::Download::Problem textProblem = net::Download::Problem::None, fileProblem = net::Download::Problem::None;
    int downloads = 0, tries = 0;
    std::vector<int> steps;
    std::function<void()> during;   // while the download is under way
    std::atomic<bool> cancel{false};

    fs::path File() const { return folder / "My launcher.AppImage"; }
    fs::path Download() const { return folder / ".My launcher.AppImage.new"; }
    fs::path Backup() const { return folder / "My launcher.AppImage.before-update"; }

    explicit World(const fs::path& root) {
        static int number = 0;
        folder = root / ("world " + std::to_string(++number));
        fs::create_directories(folder / "mount" / "usr" / "bin");
        Write(File(), Launcher("0.9.0"));
        // Older than what comes in its place, as in life: here both could be written within one tick of the file system.
        fs::last_write_time(File(), fs::last_write_time(File()) - std::chrono::hours(1));
        place = ai::FindPlace(File().u8string(), (folder / "mount").u8string(), (folder / "mount" / "usr" / "bin").u8string());
        sums = Sum("other") + "  install.sh\n" + Sum(asset) + "  " + ai::AssetName(release) + "\n";
        tools.text = [this](const std::string& version, const std::string& name, const net::Limits&) {
            net::Download d;
            d.ok = textProblem == net::Download::Problem::None && version == release && name == "SHA256SUMS.txt";
            d.problem = textProblem;
            d.why = d.ok ? "" : "the test says so";
            if (d.ok) d.body = sums;
            return d;
        };
        tools.file = [this](const std::string& version, const std::string& name, const std::string& to, const net::Limits&) {
            ++downloads;
            net::Download d;
            d.ok = fileProblem == net::Download::Problem::None && version == release && name == ai::AssetName(release);
            d.problem = fileProblem;
            d.why = d.ok ? "" : "the test says so";
            std::ofstream(fs::u8path(to), std::ios::binary) << (d.ok ? asset : asset.substr(0, 10));
            if (during) during();
            return d;
        };
        tools.run = [this](const proc::Options& o) {   // what the file would print
            ++tries;
            proc::Result r;
            const std::string text = Read(fs::u8path(o.argv[0]));
            const size_t at = text.find("echo '"), end = text.find('\'', at + 6);
            r.started = at != std::string::npos && o.argv.size() == 2 && o.argv[1] == "--version";
            r.exitCode = r.started ? 0 : 1;
            if (r.started) r.output = text.substr(at + 6, end - at - 6) + "\nbuild: test\n";
            return r;
        };
    }
    void Stage(ai::Update& update, const std::string& current = "0.9.0") {
        ai::Stage(place, current, release, tools, &cancel, [this](int n, const char*) { steps.push_back(n); }, update);
    }
    // The version NAME is; what else of ours is in the folder.
    std::string Is() const {
        const std::string text = Read(File());
        for (const char* v : {"0.9.0", "0.9.1", "0.9.2"})
            if (text == Launcher(v)) return v;
        return text.empty() ? "nothing" : "broken";
    }
    std::string Left() const {
        return std::string(fs::exists(Download()) ? "download " : "") + (fs::exists(Backup()) ? "backup " : "");
    }
    void StillOld(const std::string& what) const {
        CheckEq(Is(), "0.9.0", what + ": the launcher is the old one");
        CheckEq(Left(), "", what + ": nothing is left beside it");
    }
};

void TestWords() {
    CheckEq(ai::AssetName("0.9.1"), "STP-TPW-Launcher-0.9.1-x86_64.AppImage", "the release's file");
    const std::string a(64, 'a'), b(64, 'b'), name = "x.AppImage";
    CheckEq(ai::SumOf(a + "  other\n" + b + "  " + name + "\n", name), b, "its line");
    CheckEq(ai::SumOf(b + " *" + name + "\r\n", name), b, "sha256sum's binary form, Windows line end");
    CheckEq(ai::SumOf(b + "  " + name, name), b, "no line end");
    for (const std::string& bad : {b + "  not-" + name, b + "  " + name + ".zsync", b + " " + name, b.substr(1) + "  " + name,
                                   std::string(64, 'B') + "  " + name, std::string(64, 'g') + "  " + name, std::string()})
        CheckEq(ai::SumOf(bad + "\n", name), "", "no line of this file: " + bad);
    CheckEq(ai::PrintedVersion("STP/TPW Launcher v0.9.1\nbuild: x\n"), "0.9.1", "what --version prints");
    CheckEq(ai::PrintedVersion("Another Name v1.0.0-dev\r\n"), "1.0.0-dev", "a launcher of another name, a dev build");
    CheckEq(ai::PrintedVersion("A very new Name v2.0.0 (build: v1.0.0)\n"), "2.0.0", "more after the version");
    for (const char* bad : {"", "v0.9.1", "STP/TPW Launcher", "STP/TPW Launcher v0.9", "error\nSTP/TPW Launcher v0.9.1\n"})
        CheckEq(ai::PrintedVersion(bad), "", std::string("no version: ") + bad);
    CheckEq(ai::DownloadFile("/a b/c.AppImage"), (fs::path("/a b") / ".c.AppImage.new").u8string(), "the download's name");
    CheckEq(ai::BackupFile("/a b/c.AppImage"), "/a b/c.AppImage.before-update", "the old one's name");
}

void TestPlace(const fs::path& root) {
    World w(root);
    Check(w.place.appImage && w.place.canUpdate && !w.place.extracted && !w.place.readOnly && w.place.identity.there,
          "an AppImage in the player's own folder: " + w.place.why);
    CheckEq(w.place.file, fs::canonical(w.File()).u8string(), "its file");
    const std::string mount = (w.folder / "mount").u8string(), bin = (w.folder / "mount/usr/bin").u8string();
    Check(!ai::FindPlace("", mount, bin).appImage, "APPIMAGE is not set");
    Check(!ai::FindPlace(w.File().u8string(), "", bin).appImage, "APPDIR is not set");
    Check(!ai::FindPlace(w.File().u8string(), mount, w.folder.u8string()).appImage,
          "another AppImage's variables (a program outside APPDIR, started from it)");
    Check(!ai::FindPlace(w.File().u8string(), (w.folder / "mou").u8string(), bin).appImage, "an APPDIR that is not there");
    const ai::Place gone = ai::FindPlace((w.folder / "gone").u8string(), mount, bin);
    Check(gone.appImage && !gone.canUpdate && !gone.readOnly && !gone.why.empty(), "a file that is not there");
    Check(!ai::FindPlace(w.folder.u8string(), mount, bin).canUpdate, "a folder is no AppImage");
    const fs::path extracted = w.folder / "appimage_extracted_0123";
    fs::create_directories(extracted / "usr/bin");
    Check(ai::FindPlace(w.File().u8string(), extracted.u8string(), (extracted / "usr/bin").u8string()).extracted,
          "started without FUSE");
    for (bool extract : {false, true}) {
        ai::Place p = w.place;
        p.extracted = extract;
        std::map<std::string, std::string> env;
        for (const auto& [name, value] : ai::ChildEnvironment(p)) env[name] = value;
        Check(env.count("TARGET_APPIMAGE") && env["TARGET_APPIMAGE"].empty() && env.count("APPIMAGE") && env["APPIMAGE"].empty() &&
                  env["APPIMAGE_EXTRACT_AND_RUN"] == (extract ? "1" : "") && env["APPIMAGELAUNCHER_DISABLE"] == "1",
              "the next launcher's environment");
    }
#ifndef _WIN32
    const fs::path link = w.folder / "link";
    fs::create_symlink(w.File(), link);
    CheckEq(ai::FindPlace(link.u8string(), mount, bin).file, w.place.file, "APPIMAGE is a link: the file it leads to");
    if (geteuid() != 0) {   // (root can write anywhere)
        fs::permissions(w.folder, fs::perms::owner_read | fs::perms::owner_exec);
        const ai::Place shut = ai::FindPlace(w.File().u8string(), mount, bin);
        Check(shut.appImage && !shut.canUpdate && shut.readOnly, "a folder that cannot be written to");
        {
            ai::Update update;   // the folder was shut after the launcher started
            w.Stage(update);
            CheckEq(update.failure, "The launcher's folder cannot be written to", "shut later");
            Check(!update.ready && w.downloads == 0, "shut later: nothing is downloaded");
        }
        fs::permissions(w.folder, fs::perms::owner_all);
        w.StillOld("a folder that cannot be written to");
        fs::permissions(w.File(), fs::perms::owner_read | fs::perms::owner_exec);
        Check(ai::FindPlace(w.File().u8string(), mount, bin).readOnly, "a file that cannot be written to");
    }
#endif
}

void TestStageAndSwap(const fs::path& root) {
    {   // all is well
        World w(root);
        ai::Update update;
        w.during = [&] { CheckEq(w.Is(), "0.9.0", "the old one is untouched during the download"); };
        w.Stage(update);
        Check(update.ready && update.swap && update.version == "0.9.1" && update.failure.empty(), "staged: " + update.failure);
        Check(w.steps == std::vector<int>{1, 2, 3} && w.tries == 1, "three steps, tried once");
        CheckEq(w.Is() + " " + w.Left(), "0.9.0 download ", "staged: the old one is there still");
#ifndef _WIN32
        Check(access(w.Download().c_str(), X_OK) == 0, "the download can be run");
        {   // another launcher of the same file presses now
            World second(root);
            second.place = w.place;
            ai::Update other;
            second.Stage(other);
            CheckEq(other.failure, "Another launcher is updating it already", "two launchers");
            Check(second.downloads == 0, "two launchers: the second downloads nothing");
            CheckEq(w.Is() + " " + w.Left(), "0.9.0 download ", "two launchers: the first one's files are as they were");
        }
        for (const bool file : {true, false}) {   // each of its two locks by itself: on NAME, and on the download
            World third(root);
            if (!file) Write(third.Download(), "half a");
            ai::Lock held;
            Check(held.Take((file ? third.File() : third.Download()).u8string()) == ai::Lock::Result::Taken, "a lock");
            ai::Update busy;
            third.Stage(busy);
            const std::string what = file ? "the launcher's file is locked" : "the download is locked";
            CheckEq(busy.failure, "Another launcher is updating it already", what);
            Check(third.downloads == 0 && third.Is() == "0.9.0", what + ": nothing is done");
            CheckEq(third.Left(), file ? "" : "download ", what + ": what is beside it stays");
        }
#endif
        Check(ai::Swap(w.place, w.tools, update), "swapped: " + update.failure);
        CheckEq(w.Is() + " " + w.Left(), "0.9.1 backup ", "swapped: the new one under the old one's name");
        CheckEq(Read(w.Backup()), Launcher("0.9.0"), "swapped: the old one is kept");
        CheckEq(ai::Shown(w.place), "", "the old launcher, still open, does not take the old file away");
        CheckEq(w.Left(), "backup ", "the old launcher, still open, leaves the backup");
        const ai::Place now = ai::FindPlace(w.File().u8string(), (w.folder / "mount").u8string(),
                                            (w.folder / "mount/usr/bin").u8string());
        Check(!ai::Shown(now).empty() && w.Left().empty(), "the new one has opened: the old one goes");
        CheckEq(ai::Shown(now), "", "the next start has nothing to do");
    }
    struct Case {
        const char *name, *failure;
        std::function<void(World&)> with;
        int downloads;
        const char* current = "0.9.0";
    };
    using Problem = net::Download::Problem;
    const Case kCases[] = {
        {"no network for the checksums", "The download did not finish. Try again later",
         [](World& w) { w.textProblem = Problem::Network; }, 0},
        {"a release without checksums", "This release has no AppImage yet. Try again later",
         [](World& w) { w.textProblem = Problem::NotThere; }, 0},
        {"a release without an AppImage", "This release has no AppImage yet. Try again later",
         [](World& w) { w.sums = Sum("other") + "  install.sh\n"; }, 0},
        {"an AppImage that is listed but not there", "This release has no AppImage yet. Try again later",
         [](World& w) { w.fileProblem = Problem::NotThere; }, 1},
        {"cut off during the download", "The download did not finish. Try again later",
         [](World& w) { w.fileProblem = Problem::Network; }, 1},
        {"a full disk", "The new version could not be saved. Is the disk full?",
         [](World& w) { w.fileProblem = Problem::Disk; }, 1},
        {"another file than the release lists", "The download does not match the release. Try again later",
         [](World& w) { w.asset += "#"; }, 1},
        {"half a file", "The download does not match the release. Try again later",
         [](World& w) { w.asset.resize(20); }, 1},
        {"a file that does not run", "The new version does not start on this computer",
         [](World& w) { w.asset = "junk"; w.sums = Sum("junk") + "  " + ai::AssetName(w.release); }, 1},
        {"an older launcher under the new one's name", "The new version does not start on this computer",
         [](World& w) { w.asset = Launcher("0.8.0"); w.sums = Sum(w.asset) + "  " + ai::AssetName(w.release); }, 1},
        {"a release that is not newer", "The launcher's file was changed. Close the launcher and open it again",
         [](World&) {}, 0, "0.9.1"},
        {"a release older than this dev build", "The launcher's file was changed. Close the launcher and open it again",
         [](World&) {}, 0, "0.9.2-dev"},
        {"a launcher that cannot be replaced", "The launcher's folder cannot be written to",
         [](World& w) { w.place.canUpdate = false; w.place.why = "the test says so"; }, 0},
        {"stopped (the window closed)", "The update was stopped",
         [](World& w) { w.during = [&w] { w.cancel = true; }; }, 1},
    };
    for (const Case& c : kCases) {
        World w(root);
        c.with(w);
        ai::Update update;
        w.Stage(update, c.current);
        CheckEq(update.failure, c.failure, c.name);
        Check(!update.ready && !update.log.empty() && w.downloads == c.downloads, std::string(c.name) + ": nothing is ready, and the log says why");
        Check(!ai::Swap(w.place, w.tools, update), std::string(c.name) + ": nothing to swap");
        w.StillOld(c.name);
    }
    {   // the file was moved or renamed while this launcher was open (AppImageLauncher, Gear Lever, the player)
        for (bool late : {false, true}) {
            World w(root);
            ai::Update update;
            const auto move = [&] { fs::rename(w.File(), w.folder / "elsewhere"); };
            if (!late) move();
            w.Stage(update);
            if (late) {
                Check(update.ready, "moved after the download");
                move();
                Check(!ai::Swap(w.place, w.tools, update), "moved after the download: not swapped");
            }
            CheckEq(update.failure, "The launcher's file was moved. Close the launcher and open it again", "moved");
            CheckEq(w.Is() + " " + w.Left(), "nothing ", "moved: nothing is put in its old place");
            CheckEq(Read(w.folder / "elsewhere"), Launcher("0.9.0"), "moved: it is whole where it went");
        }
    }
    {   // another program changed it after the download
        World w(root);
        ai::Update update;
        w.Stage(update);
        Write(w.File(), Launcher("0.9.2"));
        fs::last_write_time(w.File(), fs::last_write_time(w.File()) + std::chrono::seconds(5));
        Check(!ai::Swap(w.place, w.tools, update), "changed after the download: not swapped");
        CheckEq(update.failure, "The launcher's file was changed. Close the launcher and open it again", "changed after the download");
        CheckEq(w.Is() + " " + w.Left(), "0.9.2 ", "changed after the download: the changed one stays");
    }
    for (const char* there : {"0.9.1", "0.9.2", "0.9.0", "junk"}) {   // it was replaced before the press
        World w(root);
        fs::remove(w.File());
        Write(w.File(), there == std::string("junk") ? there : Launcher(there));
        fs::last_write_time(w.File(), fs::last_write_time(w.File()) + std::chrono::seconds(5));
        const bool newer = there == std::string("0.9.1") || there == std::string("0.9.2");
        ai::Update update;
        w.Stage(update);
        const std::string what = std::string("replaced by ") + there + " before the press";
        Check(update.ready == newer && !update.swap && w.downloads == 0, what + ": nothing is downloaded");
        if (newer) CheckEq(update.version, there, what + ": that one is opened");
        else CheckEq(update.failure, "The launcher's file was changed. Close the launcher and open it again", what);
        Check(ai::Swap(w.place, w.tools, update) == newer, what + ": opened only when it is newer");
        CheckEq(Read(w.File()), there == std::string("junk") ? there : Launcher(there), what + ": it is left alone");
        CheckEq(w.Left(), "", what + ": nothing beside it");
    }
    for (const char* which : {"link", "rename"}) {   // the swap itself fails
        World w(root);
        const auto no = [](const std::string&, const std::string&, std::string& err) {
            err = "the test says so";
            return false;
        };
        if (which == std::string("link")) w.tools.link = no;
        else w.tools.rename = no;
        ai::Update update;
        w.Stage(update);
        Check(!ai::Swap(w.place, w.tools, update), std::string("no ") + which);
        CheckEq(update.failure, "The launcher's file could not be replaced", std::string("no ") + which);
        w.StillOld(std::string("no ") + which);
    }
    {   // cut off (power, a crash) at each point: what the next start finds, and leaves
        World w(root);
        const auto start = [&] {
            return ai::FindPlace(w.File().u8string(), (w.folder / "mount").u8string(), (w.folder / "mount/usr/bin").u8string());
        };
        Write(w.Download(), "half a");
        ai::Shown(start());
        w.StillOld("cut off during the download");
        Write(w.Download(), "half a");
        ai::Update update;
        w.place = start();
        w.Stage(update);
        Check(update.ready && ai::Swap(w.place, w.tools, update), "cut off, then pressed again: " + update.failure);
        CheckEq(w.Is(), "0.9.1", "cut off, then pressed again");
        ai::Shown(start());
        World v(root);   // between the old one's second name and the swap
        fs::create_hard_link(v.File(), v.Backup());
        Write(v.Download(), v.asset);
        ai::Shown(v.place);
        v.StillOld("cut off just before the swap");
    }
    {   // the window closed with the download ready
        World w(root);
        ai::Update update;
        w.Stage(update);
        ai::Discard(w.place, update);
        w.StillOld("closed before the relaunch");
    }
}

// The launcher that has swapped the file starts the new one and watches it.
void TestFinish(const fs::path& root) {
    struct Case {
        const char* name;
        bool starts, shows, ends, touched, swapped = true;   // what the new launcher does
        const char* is;                                       // the version NAME is then
        bool reopened;                                        // the old one is opened again
    };
    const Case kCases[] = {
        {"it opens", true, true, false, false, true, "0.9.1", false},
        {"it opens and is closed at once", true, true, true, false, true, "0.9.1", false},
        {"it cannot be started", false, false, false, false, true, "0.9.0", true},
        {"it ends before its window", true, false, true, false, true, "0.9.0", true},
        {"it never has a window", true, false, false, false, true, "0.9.0", true},
        {"it never has a window, and the file is another one by then", true, false, false, true, true, "0.9.2", false},
        {"nothing was swapped", true, false, false, false, false, "0.9.1", false},
    };
    for (const Case& c : kCases) {
        World w(root);
        ai::Update update;
        w.Stage(update);
        ai::Swap(w.place, w.tools, update);
        if (!c.swapped) fs::remove(w.Backup());
        ai::Starter starter;
        int waited = 0;
        bool stopped = false;
        std::string reopened, log;
        std::vector<std::string> started;
        starter.start = [&](const std::vector<std::string>& argv, std::string& err) {
            started = argv;
            err = "the test says so";
            return c.starts;
        };
        starter.wait = [&](int ms) {
            waited += ms;
            if (waited == 1000 && c.shows) fs::remove(w.Backup());
            if (waited == 2000 && c.touched) {
                fs::remove(w.File());
                Write(w.File(), Launcher("0.9.2"));
                fs::last_write_time(w.File(), fs::last_write_time(w.File()) + std::chrono::seconds(5));
            }
        };
        starter.ended = [&](int& code) {
            code = 7;
            return c.ends && waited >= (c.shows ? 1000 : 500);
        };
        starter.stop = [&] { stopped = true; };
        starter.reopen = [&](const std::vector<std::string>& argv, const std::string& why, std::string&) {
            reopened = why;
            CheckEq(w.Is(), "0.9.0", std::string(c.name) + ": the old one is back before it is opened");
            Check(argv == started, std::string(c.name) + ": with the same arguments");
            return true;
        };
        const bool ok = ai::Finish({w.place, c.swapped, "0.9.1", nullptr}, {"--data", "/a b"}, starter,
                                   [&](const std::string& line) { log += line + "\n"; });
        Check(ok == (c.is == std::string("0.9.1")), std::string(c.name) + ": the answer");
        Check(started == std::vector<std::string>{w.place.file, "--data", "/a b"}, std::string(c.name) + ": what is started");
        CheckEq(w.Is(), c.is, std::string(c.name) + ": NAME");
        CheckEq(w.Left(), c.touched ? "backup " : "", std::string(c.name) + ": beside it");
        CheckEq(reopened, c.reopened ? "The new version did not open, so the old one was put back" : "", std::string(c.name) + ": opened again");
        Check(stopped == (c.starts && !c.shows && !c.ends && c.swapped), std::string(c.name) + ": stopped only when it hangs");
        Check(waited <= ai::kOpenSeconds * 1000 && !log.empty(), std::string(c.name) + ": in time, and the log says it");
    }
    char a0[] = "launcher", a1[] = "--frames", a2[] = "3", a3[] = "--data", a4[] = "/a b", a5[] = "--data";
    char* argv[] = {a0, a1, a2, a3, a4, a5, nullptr};
    Check(ai::KeptArguments(5, argv) == std::vector<std::string>{"--data", "/a b"}, "the data folder is kept, nothing else");
    Check(ai::KeptArguments(3, argv).empty(), "no data folder named");
}

class Settings : public ui::ImportBackend {
public:
    std::map<std::string, std::string> keys;
    bool Start(const std::vector<std::string>&, std::string&) override { return false; }
    bool Running() const override { return false; }
    void Cancel() override {}
    std::vector<assets::ImportProgress> Drain() override { return {}; }
    assets::ImportProgress Latest() const override { return {}; }
    assets::ImportReport Wait() override { return {}; }
    assets::EditionStatus Status(assets::Edition) const override { return {}; }
    std::string DataFolder() const override { return ""; }
    bool ChangeDataFolder(const std::string&, std::string&) override { return false; }
    long VerifyEdition(assets::Edition, std::string&) override { return 0; }
    bool RemoveEdition(assets::Edition, std::string&) override { return false; }
    std::string LastChoice() const override { return ""; }
    bool SetLastChoice(const std::string&, std::string&) override { return true; }
    std::string Setting(const std::string& key) const override {
        auto it = keys.find(key);
        return it == keys.end() ? std::string() : it->second;
    }
    bool SaveSetting(const std::string& key, const std::string& value, std::string&) override {
        keys[key] = value;
        return true;
    }
};

// The same through the button (updater.h), up to what main takes.
void TestUpdater(const fs::path& root) {
    using Phase = ui::Updater::Phase;
    const auto settle = [](ui::Updater& updater) {
        for (int i = 0; i < 2000; ++i) {
            updater.Poll();
            if (updater.CurrentPhase() != Phase::Checking && !updater.Moving()) return;
            SDL_Delay(5);
        }
    };
    const auto updaterOf = [](World& w, Settings& settings) {
        ui::update::Current current;
        current.version = "0.9.0";
        current.image = w.place;
        ui::UpdaterHooks hooks;
        hooks.image = w.tools;
        hooks.questions.latestRelease = [&w](const net::Limits&) {
            net::Release r;
            r.answered = true;
            r.version = w.release;
            return r;
        };
        hooks.questions.onlinePointer = [](const net::Limits&) { return net::OnlinePointer(); };
        hooks.run = [](const proc::Options&) {
            Check(false, "an AppImage never runs the install script");
            return proc::Result();
        };
        hooks.spawn = [](const std::vector<std::string>&, const std::string&, std::string&) {
            Check(false, "an AppImage never starts the script's switch");
            return false;
        };
        return std::make_unique<ui::Updater>(settings, current, nullptr, hooks);
    };
    ai::Relaunch next;
    Check(!ai::TakeRelaunch(next), "nothing to start before");
    {
        World w(root);
        Settings settings;
        auto updater = updaterOf(w, settings);
        updater->StartupCheck(1);
        settle(*updater);
        CheckEq(updater->ButtonText(), "Update and Relaunch", "an AppImage's button");
        Check(updater->AppImage() && updater->UpdatesItself() && updater->Found() == "0.9.1", "an AppImage is offered the release");
        updater->Restart();
        Check(updater->CurrentPhase() == Phase::Idle && !updater->TakeQuit(), "not pressed yet: there is nothing to relaunch");
        updater->Update();
        updater->Restart();
        Check(updater->Moving() && !updater->Switching() && !updater->TakeQuit(), "not ready yet: the launcher stays");
        settle(*updater);
        Check(updater->CurrentPhase() == Phase::Staged && updater->StagedVersion() == "0.9.1", "pressed: ready " + updater->FailReason());
        CheckEq(w.Is(), "0.9.0", "pressed: nothing is replaced before the launcher is idle");
        Check(!updater->TakeQuit() && !ai::TakeRelaunch(next), "pressed: the launcher stays");
        updater->Restart();
        Check(updater->Switching() && updater->TakeQuit() && !updater->TakeQuit(), "the launcher closes, once");
        CheckEq(w.Is() + " " + w.Left(), "0.9.1 backup ", "the relaunch: the file is the new one");
        updater.reset();
        CheckEq(w.Is() + " " + w.Left(), "0.9.1 backup ", "the window gone: the files stay");
        Check(ai::TakeRelaunch(next) && next.swapped && next.version == "0.9.1" && next.place.file == w.place.file && next.update,
              "main starts the new one, with the update's locks");
        Check(!ai::TakeRelaunch(next), "once");
        next = {};
    }
    {   // closed before the relaunch
        World w(root);
        Settings settings;
        auto updater = updaterOf(w, settings);
        updater->Update();
        settle(*updater);
        Check(updater->CurrentPhase() == Phase::Staged, "ready");
        updater.reset();
        w.StillOld("the window closed before the relaunch");
        Check(!ai::TakeRelaunch(next), "the window closed before the relaunch: nothing is started");
    }
    {   // a failure is said, and another press tries again
        World w(root);
        w.fileProblem = net::Download::Problem::Network;
        Settings settings;
        auto updater = updaterOf(w, settings);
        updater->Update();
        settle(*updater);
        Check(updater->CurrentPhase() == Phase::Failed, "a failed download: said");
        CheckEq(updater->FailReason(), "The download did not finish. Try again later", "a failed download");
        updater->Dismiss();
        w.fileProblem = net::Download::Problem::None;
        updater->Update();
        settle(*updater);
        Check(updater->CurrentPhase() == Phase::Staged, "pressed again: ready");
        fs::rename(w.File(), w.folder / "elsewhere");
        updater->Restart();
        Check(updater->CurrentPhase() == Phase::Failed && !updater->TakeQuit() && !ai::TakeRelaunch(next),
              "moved before the relaunch: the launcher stays and says so");
    }
    {   // where it cannot be replaced
        World w(root);
        w.place.canUpdate = false;
        Settings settings;
        auto updater = updaterOf(w, settings);
        CheckEq(updater->ButtonText(), "Update", "an AppImage that cannot be replaced: the button");
        CheckEq(updater->DownloadNotice(), "To update, download the new AppImage from the release page", "its notice");
        w.place.readOnly = true;
        CheckEq(updaterOf(w, settings)->DownloadNotice(),
                "The launcher cannot update itself in this folder. Download the new AppImage from the release page", "read-only: its notice");
        updater->Update();
        Check(updater->CurrentPhase() == Phase::Idle && w.downloads == 0, "it does nothing by itself");
    }
    {   // the launcher that was put back says why, once
        World w(root);
        SDL_setenv_unsafe("TPW_APPIMAGE_NOT_UPDATED", "The new version did not open, so the old one was put back", 1);
        Settings settings;
        auto updater = updaterOf(w, settings);
        updater->StartupCheck(1);
        settle(*updater);
        Check(updater->CurrentPhase() == Phase::Failed, "put back: said");
        CheckEq(updater->FailReason(), "The new version did not open, so the old one was put back", "put back");
        CheckEq(ai::TakeFailure(), "", "put back: once");
    }
}

#ifndef _WIN32
// The same with programs that really run: the environment they get, the process group, the lock.
void TestReal(const fs::path& root) {
    for (const char* kind : {"opens", "ends", "hangs"}) {
        World w(root);
        w.tools.run = [](const proc::Options& o) { return proc::Run(o); };
        const fs::path said = w.folder / "said";
        const std::string file = w.place.file;
        std::string body = "#!/bin/sh\nif [ \"$1\" = --version ]; then echo \"STP/TPW Launcher v0.9.1\"; exit 0; fi\n"
                           "echo \"$*;$TARGET_APPIMAGE;$APPIMAGE;$APPIMAGELAUNCHER_DISABLE;$TPW_APPIMAGE_NOT_UPDATED\" > \"" + said.string() + "\"\n";
        if (kind == std::string("opens")) body += "rm \"" + file + ".before-update\"\nsleep 1\n";
        if (kind == std::string("ends")) body += "exit 3\n";
        if (kind == std::string("hangs")) body += "sleep 300 &\necho $! > \"" + (w.folder / "child").string() + "\"\nsleep 300\n";
        w.asset = body;
        w.sums = Sum(body) + "  " + ai::AssetName(w.release);
        // (the old one, when it is opened again)
        const std::string old = "#!/bin/sh\necho \"old;$TPW_APPIMAGE_NOT_UPDATED\" > \"" + (w.folder / "old said").string() + "\"\n";
        Write(w.File(), old);
        w.place.identity = ai::Identify(file);
        SDL_setenv_unsafe("TARGET_APPIMAGE", file.c_str(), 1);
        SDL_setenv_unsafe("APPIMAGE", file.c_str(), 1);
        ai::Update update;
        w.Stage(update);
        Check(update.ready && ai::Swap(w.place, w.tools, update), std::string("real, ") + kind + ": " + update.failure);
        ai::Starter starter = ai::ProcessStarter(w.place);
        const auto wait = starter.wait;
        if (kind == std::string("hangs"))   // two minutes in a few seconds, once the program is under way
            starter.wait = [&w, wait](int) { wait(Read(w.folder / "child").empty() ? 100 : 1); };
        const bool ok = ai::Finish({w.place, true, "0.9.1", nullptr}, {"--data", "/a b"}, starter, [](const std::string&) {});
        SDL_unsetenv_unsafe("TARGET_APPIMAGE");
        SDL_unsetenv_unsafe("APPIMAGE");
        CheckEq(Read(said), "--data /a b;;;1;\n", std::string("real, ") + kind + ": its arguments and environment");
        Check(ok == (kind == std::string("opens")), std::string("real, ") + kind + ": the answer");
        CheckEq(Read(w.File()) == old ? "old" : Read(w.File()) == body ? "new" : "broken", ok ? "new" : "old", std::string("real, ") + kind + ": NAME");
        for (int i = 0; !ok && i < 200 && Read(w.folder / "old said").empty(); ++i) SDL_Delay(50);
        CheckEq(Read(w.folder / "old said"), ok ? "" : "old;The new version did not open, so the old one was put back\n",
                std::string("real, ") + kind + ": the old one is opened again, and told why");
        if (kind == std::string("hangs")) {
            const int child = std::atoi(Read(w.folder / "child").c_str());
            bool gone = false;
            for (int i = 0; i < 100 && !(gone = kill(child, 0) != 0); ++i) SDL_Delay(50);
            Check(child > 0 && gone, "real, hangs: what it started is stopped too");
        }
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
    (void)argc;
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec) / ("tpw appimage update " + std::to_string(proc::CurrentId()));
    fs::remove_all(base, ec);
    fs::create_directories(base, ec);
    (void)argv;
    TestWords();
    TestPlace(base);
    TestStageAndSwap(base);
    TestFinish(base);
    TestUpdater(base);
#ifndef _WIN32
    TestReal(base);
#endif
    fs::remove_all(base, ec);
    std::printf("%d of %d AppImage update checks passed\n", gChecks - gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
