// updater.h: the update check and the "Update and Relaunch" button (port_README.md, "Updates";
// notes/updater-and-offline.md in the monorepo for the why).
//
// The check: at every launcher start, in the background, never delaying the window. It compares the
// newest release (net::LatestRelease) with this launcher's version, on every install: releases only (the maintainer's decision,
// 2026-10-25). A dev build (0.0.4-dev) newer than the newest release hears of nothing; one older than it, or 0.0.4-dev
// once 0.0.4 is out, is offered the release. Dev builds come only from running install.sh --dev. No answer (offline,
// GitHub down, a rate limit, junk) says nothing. What it found is kept in launcher.ini, so the banner shows at once on
// later launches, offline too, until an answer says this launcher is current. (Once a day before 0.3.0: a release went
// unseen for up to a day.)
//
// A Linux desktop with neither curl nor wget can ask nothing (net.h): that is said, once in a notice
// (kUpdateNoToolKey) and for as long as it lasts in the Settings box and beside the greyed button.
//
// The button (ButtonText): an install made by install.sh (install.ps1 on Windows) is a folder DIR with source/ (the
// clone), build/ (this launcher), build-next/ and channel.txt. Its "Update and Relaunch" runs
// `install.sh --update --stage --dir DIR` (never --dev, whatever channel.txt says, so the script goes to the newest
// release), which builds it into build-next and changes nothing else, and shows its STEP lines; its last line is
// RESULT ok VERSION or RESULT fail REASON. Built, the launcher relaunches by itself, with no second press (the maintainer,
// 2026-12-25), as soon as nothing is under way in it (LauncherUi::RelaunchWaitsFor): it starts
// `install.sh --swap-and-launch --wait-pid PID --dir DIR` on its own and quits, and the script waits for this process to
// end, switches build-next in and starts the new launcher. When that fails it starts this one again, which says why
// (TakeSwitchFailure) and tries again only when the button is pressed. Anything else (a prebuilt download, a build of
// one's own) has the button "Update", which promises no relaunch, and gets the release page in the browser instead; the
// Flatpak says how it is updated (FlatpakByHand).
//
// The Linux AppImage has "Update and Relaunch" too, where its file can be replaced: the release's AppImage takes the
// old one's place, as appimage_update.h says. Where it cannot be, "Update" says to download the new one.
//
// The launcher of before the last switch, kept in DIR/build-prev, belongs to the same install and has the same button
// (0.8.0 and older took it for a build of one's own and opened the release page). It updates DIR/build; when that one is
// the newest already, or a dev build later than the release, nothing is built or fetched, and the relaunch only closes
// this old launcher and opens that one.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "appimage_update.h"
#include "backend.h"
#include "net.h"
#include "process.h"

namespace tpw::ui {

// launcher.ini's key for the Settings box's "Check for updates": absent or "1" on, "0" off. ON BY DEFAULT, unlike every
// other setting of the launcher (port_CONTRIBUTING.md: settings are off by default): The maintainer's explicit exception, so that
// players hear of fixes. It asks GitHub one question per launch and sends nothing about the player.
inline constexpr const char* kCheckUpdatesKey = "check_updates";
// When the last check got an answer, in seconds since 1970 (a check that got none leaves it). Kept for the log and
// for launchers before 0.3.0, which checked once a day by it.
inline constexpr const char* kUpdateLastCheckKey = "update_last_check";
// What the last answer found: a newer version ("0.0.4"), or "none".
inline constexpr const char* kUpdateFoundKey = "update_found";
// "1" once the player was told that nothing can be asked (no curl, no wget); "0" again after an answer.
inline constexpr const char* kUpdateNoToolKey = "update_no_tool";
// The online server's address the check last read from the tpw-port repository (net::OnlineServerPointer), for the
// game when the player names none (ChooseOnlineServer). Kept apart from the player's own (launcher_ui.h
// kOnlineServerKey); a refused file or no answer leaves it as it was.
inline constexpr const char* kOnlineServerFoundKey = "online_server_found";

// The online server the game connects to, first of: the --online-server option, the player's own (the Settings box's
// "Online server", launcher.ini's online_server), the address the update check found, the built-in one
// (net::kOnlineServerBuiltIn). An option or a setting that is not a host (net::ValidHost) is passed over, with a line
// in `skipped` saying why (the log's: without the value, which is the player's own text). `from` says which one it is.
struct OnlineServerChoice {
    enum class From { Option, Setting, Found, BuiltIn };
    std::string host;
    From from = From::BuiltIn;
    std::vector<std::string> skipped;
    bool Named() const { return from == From::Option || from == From::Setting; }   // the player's own
    const char* Describe() const;   // "the --online-server option", ...
};
OnlineServerChoice ChooseOnlineServer(const std::string& option, const std::string& setting, const std::string& found);
// What the Settings box shows greyed in an empty Online server field: the found address or the built-in one.
std::string AutomaticOnlineServer(const ImportBackend& settings);

namespace update {

// "1.2.3" or "1.2.3-dev" (launcher/VERSION.txt's forms).
struct Version {
    long major = 0, minor = 0, patch = 0;
    bool dev = false;
};
bool ParseVersion(const std::string& text, Version& out);
// True when `candidate` is a later version than `current`; 0.0.4 is later than 0.0.4-dev (main before the release).
bool Newer(const std::string& candidate, const std::string& current);

// An install made by install.sh: `exeDir` is the folder of the running launcher, DIR/build, or DIR/build-prev for the
// one of before the last switch (`previous`).
struct Install {
    std::string dir;   // empty: not such an install
    bool previous = false;
    bool Found() const { return !dir.empty(); }
};
Install FindInstall(const std::string& exeDir);
// The version of the launcher in DIR/build (its install-info.txt, which install.sh and install.ps1 write). Empty when
// DIR/build has no launcher or no such line.
std::string BuildVersion(const Install& install);
// The update script's two runs (process.h argv). Both run in DIR, never DIR/build: on Windows a process whose current
// folder is in build\ keeps the swap from renaming it.
std::vector<std::string> StageCommand(const Install& install);
std::vector<std::string> SwapCommand(const Install& install, unsigned long pid);
// Why the last switch failed, once: the script writes DIR/switch-failed.txt and opens this launcher again, and reading
// it deletes it. Empty when none did.
std::string TakeSwitchFailure(const Install& install);
// "STEP 2/4 Downloading the source": true with the numbers and the words.
bool ParseStep(const std::string& line, int& step, int& steps, std::string& words);
// "RESULT ok 0.0.4" or "RESULT fail Couldn't reach GitHub": true with ok and the rest.
bool ParseResult(const std::string& line, bool& ok, std::string& rest);

// The launcher inside its Flatpak (Linux). `command`: the installer's themepark command is on the player's computer, so
// `themepark update` updates it; a player who installed the .flatpak file by hand has no such command.
struct FlatpakCopy {
    std::string app;   // the Flatpak's id; empty: not in a Flatpak
    bool command = false;
    bool Found() const { return !app.empty(); }
};
// The launcher's own Flatpak (devtools/flatpak.sh, install.sh's FLATPAK_APP).
constexpr const char* kFlatpakId = "io.github.ThemeParkWorldDecomp.Launcher";
// `id`: what Flatpak puts in FLATPAK_ID. Another program's id is not ours: an AppImage started from a terminal or a file
// manager that is a Flatpak can have that one's. `home`: the player's home folder, which the sandbox may read (home:ro in
// the Flatpak's manifest). Only a ~/.local/bin/themepark with the line install.sh --flatpak writes in it counts: the one
// of an install made by install.sh alone updates that install and leaves the Flatpak as it was.
FlatpakCopy FindFlatpak(const std::string& id, const std::string& home);
// What a player who has to update a Flatpak by hand is told, and whether the release page is opened with it.
struct ByHand {
    std::string notice;
    bool page = false;
};
ByHand FlatpakByHand(const FlatpakCopy& flatpak);

// What this launcher is, for the check.
struct Current {
    std::string version;   // kLauncherVersion
    Install install;
    appimage::Place image;
    FlatpakCopy flatpak;
};
Current DescribeCurrent(const std::string& version, const std::string& exeDir);

// The questions the check asks (net.h), replaceable for the tests.
struct Questions {
    std::function<net::Release(const net::Limits&)> latestRelease = [](const net::Limits& l) { return net::LatestRelease(l); };
    std::function<net::OnlinePointer(const net::Limits&)> onlinePointer = [](const net::Limits& l) {
        return net::OnlineServerPointer(l);
    };
};

// One check, blocking (the Updater runs it on its thread; --check-updates in the open). `found`: the newer version,
// empty when up to date. `why`: when not answered, or when there was nothing to ask.
struct Answer {
    bool answered = false;
    std::string found;
    std::string why;
    bool noTool = false;   // not answered: neither curl nor wget is there
};
Answer Check(const Current& current, const Questions& questions, const net::Limits& limits = {});

// The installer's settings that say where its source comes from or that nothing real is built (TPW_INSTALL_REPO,
// TPW_INSTALL_STUB, TPW_INSTALL_STUB_VERSION: for the installer's own tests) are taken out of this process's
// environment, so the scripts the updater starts never see them. A build with the test hooks
// (TPW_UPDATE_TEST_HOOKS, net.h) keeps them: its tests serve the release themselves. The installer's other settings stay
// in every build (without TPW_INSTALL_APPS, a run in a test home would reach the real Applications folder).
void DropSourceSettings();

}  // namespace update

// What the Updater asks and runs, replaceable for the tests (outside the class: a default argument needs it complete).
struct UpdaterHooks {
    update::Questions questions;
    std::function<proc::Result(const proc::Options&)> run = [](const proc::Options& o) { return proc::Run(o); };
    // argv, the working folder, the error
    std::function<bool(const std::vector<std::string>&, const std::string&, std::string&)> spawn =
        [](const std::vector<std::string>& argv, const std::string& dir, std::string& err) {
            return proc::Spawn(argv, err, dir);
        };
    std::function<bool(const std::string&)> exists;   // a file is there (default: std::filesystem)
    appimage::Tools image;                            // an AppImage's update
};

class Updater {
public:
    enum class Phase {
        Idle,       // nothing running (a check may be under way unseen: Checking)
        Checking,   // the background check
        Probing,    // Update pressed: asking again first, so that no internet says so at once
        Staging,    // the script builds the new version (StepText)
        Staged,     // built: the window calls Restart as soon as nothing is under way in the launcher
        Failed,     // the script failed (FailReason); nothing was changed
    };
    using Hooks = UpdaterHooks;

    // `settings`: launcher.ini (only touched from the UI thread). `log`: the launcher's log, a line without its newline.
    Updater(ImportBackend& settings, update::Current current, void (*log)(const char*) = nullptr, Hooks hooks = {});
    // Stops a check or an update script still running and waits for it (a few hundred milliseconds at most).
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    // On launcher start: the check when it is on, and after it, when GitHub answered, the online server's address
    // (kOnlineServerFoundKey). Returns at once.
    void StartupCheck(long long now);
    // Every frame, on the UI thread: takes what the background thread found and keeps it in launcher.ini.
    void Poll();

    bool Enabled() const { return enabled_; }
    // The Settings box's switch (which keeps kCheckUpdatesKey itself): off hides the banner; on checks from the next
    // launch.
    void SetEnabled(bool on);

    // The banner: shown while there is something to say.
    bool Visible() const;
    Phase CurrentPhase() const { return phase_; }
    const std::string& Found() const { return found_; }
    // True when this launch asked and got no answer: Update is greyed out ("No internet connection").
    bool Offline() const { return offline_; }
    // Offline because this computer has neither curl nor wget, which the texts beside the button and in Settings say.
    bool NoTool() const { return noTool_; }
    // True for an install made by install.sh and for an AppImage that can be replaced: Update updates in place; otherwise
    // it opens the release page.
    bool UpdatesItself() const { return ScriptInstall() || current_.image.canUpdate; }
    bool AppImage() const { return current_.image.appImage; }
    // What an AppImage that cannot be replaced says when Update opens the release page.
    const char* DownloadNotice() const {
        return current_.image.readOnly ? "The launcher cannot update itself in this folder. Download the new AppImage from the release page"
                                       : "To update, download the new AppImage from the release page";
    }
    // True inside the Flatpak: Update says how to update it (update::FlatpakByHand).
    bool InFlatpak() const { return current_.flatpak.Found(); }
    update::ByHand FlatpakByHand() const { return update::FlatpakByHand(current_.flatpak); }
    // The button's words: only an install that updates in place promises the relaunch.
    const char* ButtonText() const { return UpdatesItself() ? "Update and Relaunch" : "Update"; }
    std::string WhatsNewUrl() const;
    // Staging: "Downloading the source (step 2 of 4)".
    std::string StepText() const;
    const std::string& FailReason() const { return failReason_; }
    const std::string& StagedVersion() const { return stagedVersion_; }
    // True while the banner moves (Probing, Staging).
    bool Moving() const { return phase_ == Phase::Probing || phase_ == Phase::Staging; }

    void Update();    // "Update and Relaunch" (UpdatesItself)
    void Restart();   // Staged: starts the switch, once, and asks the window to close (TakeQuit)
    bool Switching() const { return switching_; }   // the switch is started and waits for this launcher to end
    void Dismiss();   // Failed: back to the banner
    bool TakeQuit();
    // A line for the window's notice ("Already up to date"), once.
    std::string TakeNotice();
    // The window has shown its first picture: this launcher works, so an AppImage from before an update can go.
    void Shown();

private:
    bool ScriptInstall() const { return current_.install.Found(); }
    void StageImage(const std::string& release);
    void Log(const std::string& line);
    void Begin(Phase phase, std::function<void()> job);
    void SaySwitchFailure();
    void Remember(const std::string& found);
    void KeepPointer(const net::OnlinePointer& pointer);
    bool Usable(const std::string& found) const;

    ImportBackend& settings_;
    update::Current current_;
    void (*log_)(const char*);
    Hooks hooks_;

    bool enabled_ = true;
    std::string found_;
    bool offline_ = false, noTool_ = false;
    Phase phase_ = Phase::Idle;
    std::string failReason_, stagedVersion_, notice_;
    std::string switchFailure_;   // TakeSwitchFailure's, until the banner says it (SaySwitchFailure)
    std::shared_ptr<appimage::Update> image_;   // the AppImage update under way (the worker's while one runs)
    bool switching_ = false, quit_ = false;
    long long checkTime_ = 0;

    // Shared with the background thread, under mutex_.
    mutable std::mutex mutex_;
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    bool done_ = false;
    update::Answer answer_;
    bool askedPointer_ = false;
    net::OnlinePointer pointer_;
    bool staged_ = false, alreadyCurrent_ = false;
    std::string stageVersion_, stageFailure_;
    int step_ = 0, steps_ = 0;
    std::string stepWords_;
    std::vector<std::string> lines_;
};

}  // namespace tpw::ui
