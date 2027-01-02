// appimage_update.h: "Update and Relaunch" for the Linux AppImage (updater.h runs it; notes/updater-and-offline.md in the
// monorepo for the why).
//
// An AppImage is one file, and its runtime tells the program inside which one (APPIMAGE) and where that is mounted
// (APPDIR). One press: the release's AppImage is downloaded next to the old one, as a hidden file, held against the
// release's SHA256SUMS.txt, made runnable and started once with --version (Stage). Then, when nothing is under way in the
// launcher, one rename puts it under the old one's name (Swap), which is kept whatever version it carries, so that menus,
// docks and shortcuts go on working. The launcher's window closes and the old program, whose own file lives on as long as
// it runs, starts the new one and waits for it (Finish): the old file stays beside it as NAME.before-update until the new
// launcher has drawn its first picture, which removes it (Shown); a launcher that ends before that, or has no window after
// two minutes, is replaced by the old one again, which opens and says so.
//
// So NAME is a whole launcher at every moment, whatever ends this program: the old one until the rename, the new one
// after it. Every later launcher has to go on removing NAME.before-update when its first picture is up: the launcher it
// was updated from waits for exactly that.
//
// Never done: an older version over a newer one, a file that is not the release's own, a folder that cannot be written
// to (Place::why), a file that another program changed or moved since this launcher started.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "net.h"
#include "process.h"

namespace tpw::ui::appimage {

// Which file this is: another one under the same name differs in size or in when it was written (no inode: a network
// folder may give the same file another one).
struct Identity {
    bool there = false;
    std::uintmax_t size = 0;
    std::int64_t written = 0;
    bool operator==(const Identity& o) const { return there == o.there && size == o.size && written == o.written; }
};
Identity Identify(const std::string& file);

// Where this launcher runs from.
struct Place {
    bool appImage = false;    // it is an AppImage's
    bool canUpdate = false;   // and its file can be replaced
    std::string why;          // when it cannot, for the log
    bool readOnly = false;    // it cannot because the file or its folder cannot be written to
    bool extracted = false;   // started with --appimage-extract-and-run (no FUSE here): the new one is started so too
    std::string file;         // the AppImage, every link followed
    Identity identity;        // of the file this launcher was started from
};
// `appimage`, `appdir`: the runtime's APPIMAGE and APPDIR. `programFolder`: the running program's. A program that is not
// inside APPDIR was only started by some other AppImage, whose variables it inherited: not one itself.
Place FindPlace(const std::string& appimage, const std::string& appdir, const std::string& programFolder);
// The same from this process's own environment (Linux on x86-64, the only AppImage there is; nothing elsewhere).
Place FindOwnPlace(const std::string& programFolder);

// The release's file of a version, its line in SHA256SUMS.txt (lower case hexadecimal; empty when there is none), and the
// version in what "--version" prints first ("STP/TPW Launcher v0.9.0"; empty when that is not what it prints).
std::string AssetName(const std::string& version);
std::string SumOf(const std::string& sums, const std::string& name);
std::string PrintedVersion(const std::string& output);
// The two files beside NAME: the download (hidden) and the old launcher until the new one has shown itself.
std::string DownloadFile(const std::string& file);
std::string BackupFile(const std::string& file);

// An update under way holds a lock on the file and on its download, so that a second launcher of the same file keeps out
// (the locks go with the process, however it ends). Where the folder's file system has no locks, there is none.
class Lock {
public:
    enum class Result { Taken, Busy, Failed };
    Lock() = default;
    ~Lock() { Release(); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    Result Take(const std::string& file);                          // an existing file
    Result Create(const std::string& file, std::string& err);      // a new one: never an existing file or link
    void Release();

private:
    std::intptr_t handle_ = -1;
};

// Why an update did not go through, for the player ("Not updated: ...").
inline constexpr const char* kStopped = "The update was stopped";
inline constexpr const char* kBusy = "Another launcher is updating it already";
inline constexpr const char* kMoved = "The launcher's file was moved. Close the launcher and open it again";
inline constexpr const char* kChanged = "The launcher's file was changed. Close the launcher and open it again";
inline constexpr const char* kNotWritable = "The launcher's folder cannot be written to";
inline constexpr const char* kNotSaved = "The new version could not be saved. Is the disk full?";
inline constexpr const char* kNotInRelease = "This release has no AppImage yet. Try again later";
inline constexpr const char* kNoDownload = "The download did not finish. Try again later";
inline constexpr const char* kWrongSum = "The download does not match the release. Try again later";
inline constexpr const char* kDoesNotStart = "The new version does not start on this computer";
inline constexpr const char* kNotReplaced = "The launcher's file could not be replaced";
inline constexpr const char* kPutBack = "The new version did not open, so the old one was put back";
inline constexpr const char* kFailures[] = {kStopped, kBusy, kMoved, kChanged, kNotWritable, kNotSaved,
                                            kNotInRelease, kNoDownload, kWrongSum, kDoesNotStart, kNotReplaced, kPutBack};

// What Stage and Swap do outside this process, replaceable for the tests.
struct Tools {
    std::function<net::Download(const std::string&, const std::string&, const net::Limits&)> text =
        [](const std::string& v, const std::string& n, const net::Limits& l) { return net::ReleaseText(v, n, l); };
    std::function<net::Download(const std::string&, const std::string&, const std::string&, const net::Limits&)> file =
        [](const std::string& v, const std::string& n, const std::string& f, const net::Limits& l) {
            return net::ReleaseFile(v, n, f, l);
        };
    std::function<proc::Result(const proc::Options&)> run = [](const proc::Options& o) { return proc::Run(o); };
    std::function<bool(const std::string&, const std::string&, std::string&)> link;     // the old file's second name
    std::function<bool(const std::string&, const std::string&, std::string&)> rename;   // the one that swaps
};

// One update, from the press to the end of this process.
struct Update {
    Lock lock, downloadLock;
    bool ready = false;         // Stage went through
    bool swap = false;          // a download waits; false: NAME is new enough already (another launcher updated it)
    std::string version;        // of the launcher that opens next
    std::string failure;        // why Stage or Swap did not go through: one of kFailures
    std::vector<std::string> log;
};

// Downloads `release` and checks it, on the updater's thread. `current`: this launcher's version. `step`: number and
// words. Anything that fails leaves the folder as it was, with `failure` set.
void Stage(const Place& place, const std::string& current, const std::string& release, const Tools& tools,
           const std::atomic<bool>* cancel, const std::function<void(int, const char*)>& step, Update& update);
inline constexpr int kSteps = 3;
// The old file gets its second name, and the new one its place. False with `failure`: NAME is the old one still.
bool Swap(const Place& place, const Tools& tools, Update& update);
// A download that will not be used (the window closed first).
void Discard(const Place& place, Update& update);

// The launcher of `place` has drawn its first picture: NAME.before-update goes, which tells the launcher that waits for
// it, and so does a download somebody was cut off in. Returns a line for the log, empty when there was nothing.
std::string Shown(const Place& place);

// The environment for a launcher started from here (process.h Options::env): without this one's AppImage variables
// (AppImageLauncher's TARGET_APPIMAGE would start the old file again), and with no question from AppImageLauncher.
std::vector<std::pair<std::string, std::string>> ChildEnvironment(const Place& place);

// What is left to do once the window is closed: main takes it after the log's last line of the run (main.cpp).
struct Relaunch {
    Place place;
    bool swapped = false;   // NAME.before-update is there, and is put back when the new one does not open
    std::string version;
    std::shared_ptr<Update> update;   // its locks are kept until this process ends
};
void SetRelaunch(Relaunch relaunch);
bool TakeRelaunch(Relaunch& out);

// How a started launcher is watched, replaceable for the tests.
struct Starter {
    std::function<bool(const std::vector<std::string>&, std::string&)> start;   // the new launcher
    std::function<bool(int&)> ended;                                            // it has ended, with which exit code
    std::function<void()> stop;                                                 // it, and all it started
    std::function<void(int)> wait;                                              // milliseconds
    std::function<bool(const std::vector<std::string>&, const std::string&, std::string&)> reopen;   // the old one, and why
};
inline constexpr int kOpenSeconds = 120;
// Starts NAME with `arguments` and, after a swap, waits until it has shown itself; else puts the old file back and opens
// it with the reason (TakeFailure). `log`: a line each. True when the new launcher is open.
bool Finish(const Relaunch& relaunch, const std::vector<std::string>& arguments, const Starter& starter,
            const std::function<void(const std::string&)>& log);
// The real one (Linux; elsewhere nothing starts).
Starter ProcessStarter(const Place& place);
// This run's arguments that the next launcher gets too: the data folder, when it is named.
std::vector<std::string> KeptArguments(int argc, char** argv);

// The reason the launcher before this one gave for putting the old file back, once. Empty when there is none.
std::string TakeFailure();

}  // namespace tpw::ui::appimage
