// updater.cpp: the update check and the Update button (updater.h).
#include "updater.h"

#include <SDL3/SDL_stdinc.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace tpw::ui {

namespace update {

namespace {
bool Number(const std::string& s, long& out) {
    if (s.empty() || s.size() > 6) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    out = std::atol(s.c_str());
    return true;
}

// The launcher's program in a build folder.
#ifdef _WIN32
constexpr const char* kLauncherFile = "tpw_launcher.exe";
#else
constexpr const char* kLauncherFile = "tpw_launcher";
#endif

std::string FirstLine(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::string line;
    if (!std::getline(in, line)) return std::string();
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

std::string PathText(const std::filesystem::path& path) {
    return path.u8string();
}
}  // namespace

bool ParseVersion(const std::string& text, Version& out) {
    std::string s = text;
    Version v;
    const std::string dev = "-dev";
    if (s.size() > dev.size() && s.compare(s.size() - dev.size(), dev.size(), dev) == 0) {
        v.dev = true;
        s.resize(s.size() - dev.size());
    }
    const size_t a = s.find('.');
    const size_t b = a == std::string::npos ? a : s.find('.', a + 1);
    if (b == std::string::npos) return false;
    if (!Number(s.substr(0, a), v.major) || !Number(s.substr(a + 1, b - a - 1), v.minor) ||
        !Number(s.substr(b + 1), v.patch))
        return false;
    out = v;
    return true;
}

bool Newer(const std::string& candidate, const std::string& current) {
    Version c, now;
    if (!ParseVersion(candidate, c) || !ParseVersion(current, now)) return false;
    if (c.major != now.major) return c.major > now.major;
    if (c.minor != now.minor) return c.minor > now.minor;
    if (c.patch != now.patch) return c.patch > now.patch;
    return !c.dev && now.dev;
}

Install FindInstall(const std::string& exeDir) {
    namespace fs = std::filesystem;
    Install install;
    if (exeDir.empty()) return install;
    fs::path build = fs::u8path(exeDir);
    if (!build.has_filename()) build = build.parent_path();   // SDL_GetBasePath ends with a separator
    const bool previous = build.filename() == "build-prev";   // an old launcher opened again after a switch
    if (build.filename() != "build" && !previous) return install;
    const fs::path dir = build.parent_path();
    const std::string channel = FirstLine(dir / "channel.txt");
    if (channel != "stable" && channel != "dev") return install;
#ifdef _WIN32
    const char* script = "install.ps1";
#else
    const char* script = "install.sh";
#endif
    std::error_code ec;
    if (!fs::is_regular_file(dir / "source" / script, ec)) return install;
    install.dir = PathText(dir);
    install.previous = previous;
    return install;
}

std::string BuildVersion(const Install& install) {
    if (!install.Found()) return std::string();
    const std::filesystem::path build = std::filesystem::u8path(install.dir) / "build";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(build / kLauncherFile, ec)) return std::string();
    std::ifstream in(build / "install-info.txt");
    const std::string key = "version=";
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind(key, 0) != 0) continue;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        return line.substr(key.size());
    }
    return std::string();
}

std::vector<std::string> StageCommand(const Install& install) {
    const std::filesystem::path dir = std::filesystem::u8path(install.dir);
#ifdef _WIN32
    std::vector<std::string> argv = {"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                                     PathText(dir / "source" / "install.ps1"), "-Update", "-Stage", "-Dir",
                                     install.dir};
#else
    std::vector<std::string> argv = {"/bin/sh", PathText(dir / "source" / "install.sh"), "--update", "--stage", "--dir",
                                     install.dir};
#endif
    return argv;
}

std::vector<std::string> SwapCommand(const Install& install, unsigned long pid) {
    const std::filesystem::path dir = std::filesystem::u8path(install.dir);
#ifdef _WIN32
    return {"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-WindowStyle", "Hidden", "-File",
            PathText(dir / "source" / "install.ps1"), "-SwapAndLaunch", "-WaitPid", std::to_string(pid), "-Dir",
            install.dir};
#else
    return {"/bin/sh", PathText(dir / "source" / "install.sh"), "--swap-and-launch", "--wait-pid", std::to_string(pid),
            "--dir", install.dir};
#endif
}

std::string TakeSwitchFailure(const Install& install) {
    if (!install.Found()) return std::string();
    const std::filesystem::path file = std::filesystem::u8path(install.dir) / "switch-failed.txt";
    std::string reason = FirstLine(file);
    if (reason.size() > 300) reason.resize(300);
    std::error_code ec;
    std::filesystem::remove(file, ec);
    return reason;
}

bool ParseStep(const std::string& line, int& step, int& steps, std::string& words) {
    if (line.rfind("STEP ", 0) != 0) return false;
    const size_t slash = line.find('/', 5), space = line.find(' ', 5);
    if (slash == std::string::npos || space == std::string::npos || slash > space) return false;
    long n = 0, total = 0;
    if (!Number(line.substr(5, slash - 5), n) || !Number(line.substr(slash + 1, space - slash - 1), total)) return false;
    if (n < 1 || total < n) return false;
    step = static_cast<int>(n);
    steps = static_cast<int>(total);
    words = line.substr(space + 1);
    return true;
}

bool ParseResult(const std::string& line, bool& ok, std::string& rest) {
    if (line.rfind("RESULT ok", 0) == 0) {
        ok = true;
    } else if (line.rfind("RESULT fail", 0) == 0) {
        ok = false;
    } else {
        return false;
    }
    const size_t space = line.find(' ', 7);
    rest = space == std::string::npos ? std::string() : line.substr(space + 1);
    return true;
}

FlatpakCopy FindFlatpak(const std::string& id, const std::string& home) {
    FlatpakCopy flatpak;
    if (id != kFlatpakId) return flatpak;
    flatpak.app = id;
    if (home.empty()) return flatpak;
    std::ifstream in(std::filesystem::u8path(home) / ".local" / "bin" / "themepark");
    std::string line;
    for (int n = 0; n < 5 && std::getline(in, line); ++n)   // its second line (install.sh's FLATPAK_MARK)
        if (line == "# tpw-port installer: the Flatpak's themepark command") flatpak.command = true;
    return flatpak;
}

ByHand FlatpakByHand(const FlatpakCopy& flatpak) {
    if (flatpak.command) return {"To update, open a terminal and type: themepark update", false};
    return {"To update, download the new Flatpak from the release page", true};
}

Current DescribeCurrent(const std::string& version, const std::string& exeDir) {
    Current current;
    current.version = version;
    current.install = FindInstall(exeDir);
#ifdef __linux__
    const char *id = std::getenv("FLATPAK_ID"), *home = std::getenv("HOME");
    current.flatpak = FindFlatpak(id != nullptr ? id : "", home != nullptr ? home : "");
#endif
    // The Flatpak first: what is asked of an AppImage is never asked inside one.
    if (!current.install.Found() && !current.flatpak.Found()) current.image = appimage::FindOwnPlace(exeDir);
    return current;
}

Answer Check(const Current& current, const Questions& questions, const net::Limits& limits) {
    Answer answer;
    const net::Release release = questions.latestRelease(limits);
    answer.answered = release.answered;
    answer.why = release.why;
    answer.noTool = release.noTool;
    if (release.answered && Newer(release.version, current.version)) answer.found = release.version;
    return answer;
}

void DropSourceSettings() {
#ifndef TPW_UPDATE_TEST_HOOKS
    for (const char* name : {"TPW_INSTALL_REPO", "TPW_INSTALL_STUB", "TPW_INSTALL_STUB_VERSION"})
        SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), name);
#endif
}

}  // namespace update

const char* OnlineServerChoice::Describe() const {
    switch (from) {
        case From::Option: return "the --online-server option";
        case From::Setting: return "the Settings box (launcher.ini's online_server)";
        case From::Found: return "the address read from tpw-port's online.txt";
        case From::BuiltIn: return "the built-in address";
    }
    return "";
}

OnlineServerChoice ChooseOnlineServer(const std::string& option, const std::string& setting, const std::string& found) {
    OnlineServerChoice choice;
    std::string why;
    if (!option.empty()) {
        if (net::ValidHost(option, &why)) {
            choice.host = option;
            choice.from = OnlineServerChoice::From::Option;
            return choice;
        }
        choice.skipped.push_back("--online-server's value is not a host (" + why + ")");
    }
    if (!setting.empty()) {
        if (net::ValidHost(setting, &why)) {
            choice.host = setting;
            choice.from = OnlineServerChoice::From::Setting;
            return choice;
        }
        choice.skipped.push_back("launcher.ini's online_server is not a host (" + why + ")");
    }
    if (!found.empty()) {
        if (net::ValidHost(found, &why)) {
            choice.host = found;
            choice.from = OnlineServerChoice::From::Found;
            return choice;
        }
        choice.skipped.push_back("launcher.ini's " + std::string(kOnlineServerFoundKey) + " \"" + found.substr(0, 60) +
                                 "\" is not a host (" + why + ")");
    }
    choice.host = net::kOnlineServerBuiltIn;
    choice.from = OnlineServerChoice::From::BuiltIn;
    return choice;
}

std::string AutomaticOnlineServer(const ImportBackend& settings) {
    return ChooseOnlineServer("", "", settings.Setting(kOnlineServerFoundKey)).host;
}

Updater::Updater(ImportBackend& settings, update::Current current, void (*log)(const char*), Hooks hooks)
    : settings_(settings), current_(std::move(current)), log_(log), hooks_(std::move(hooks)) {
    if (!hooks_.exists)
        hooks_.exists = [](const std::string& path) {
            std::error_code ec;
            return std::filesystem::exists(std::filesystem::u8path(path), ec);
        };
    enabled_ = settings_.Setting(kCheckUpdatesKey) != "0";
    const std::string found = settings_.Setting(kUpdateFoundKey);
    if (Usable(found)) found_ = found;
    switchFailure_ = update::TakeSwitchFailure(current_.install);
    const std::string putBack = appimage::TakeFailure();
    if (switchFailure_.empty()) switchFailure_ = putBack;
    update::DropSourceSettings();
    if (current_.flatpak.Found()) current_.image = {};   // a Flatpak never takes the AppImage's way
    if (current_.image.appImage)
        Log("update: this is the AppImage " + current_.image.file +
            (current_.image.canUpdate ? "" : ", which cannot be replaced: " + current_.image.why));
}

Updater::~Updater() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
    if (image_ && image_->ready && !switching_) appimage::Discard(current_.image, *image_);   // closed before the relaunch
}

void Updater::Log(const std::string& line) {
    if (log_ != nullptr) log_(line.c_str());
}

// A newer version than this launcher's (launcher.ini may hold a commit from before checks were releases only: not one).
bool Updater::Usable(const std::string& found) const {
    if (found.empty() || found == "none") return false;
    return update::Newer(found, current_.version);
}

void Updater::Remember(const std::string& found) {
    found_ = Usable(found) ? found : std::string();
    std::string err;
    if (!settings_.SaveSetting(kUpdateFoundKey, found_.empty() ? "none" : found_, err))
        Log("update: cannot keep what the check found in launcher.ini: " + err);
}

void Updater::KeepPointer(const net::OnlinePointer& pointer) {
    if (!pointer.ok) {
        Log("online server: tpw-port's online.txt not used (" + pointer.why + "); the game keeps " +
            AutomaticOnlineServer(settings_) + " when no server is named");
        return;
    }
    if (settings_.Setting(kOnlineServerFoundKey) == pointer.server) {
        Log("online server: tpw-port's online.txt names " + pointer.server + ", as before");
        return;
    }
    std::string err;
    if (!settings_.SaveSetting(kOnlineServerFoundKey, pointer.server, err)) {
        Log("online server: cannot keep the address from tpw-port's online.txt in launcher.ini: " + err);
        return;
    }
    Log("online server: tpw-port's online.txt names " + pointer.server + ", kept for the game");
}

void Updater::Begin(Phase phase, std::function<void()> job) {
    if (worker_.joinable()) worker_.join();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        done_ = false;
        answer_ = update::Answer();
        askedPointer_ = false;
        pointer_ = net::OnlinePointer();
        staged_ = alreadyCurrent_ = false;
        stageVersion_.clear();
        stageFailure_.clear();
        step_ = steps_ = 0;
        stepWords_.clear();
    }
    phase_ = phase;
    worker_ = std::thread(std::move(job));
}

// The switch that closed this launcher failed and opened it again: the banner says why, until OK or another press.
void Updater::SaySwitchFailure() {
    if (switchFailure_.empty()) return;
    phase_ = Phase::Failed;
    failReason_.swap(switchFailure_);
    switchFailure_.clear();
    Log("update: the switch to the new version failed: " + failReason_);
}

void Updater::StartupCheck(long long now) {
    if (!enabled_) {
        Log("update check: off (Settings)");
        SaySwitchFailure();
        return;
    }
    Log("update check: asking GitHub for the newest release, then the online server's address (this launcher " +
        current_.version + ")" +
        (found_.empty() ? "" : "; found earlier: " + found_));
    checkTime_ = now;
    Begin(Phase::Checking, [this] {
        net::Limits limits;
        limits.cancel = &cancel_;
        update::Answer answer = update::Check(current_, hooks_.questions, limits);
        // The online server's address only when GitHub answered: offline, it would only wait as long again.
        const bool ask = answer.answered && !cancel_ && hooks_.questions.onlinePointer;
        net::OnlinePointer pointer;
        if (ask) pointer = hooks_.questions.onlinePointer(limits);
        std::lock_guard<std::mutex> lock(mutex_);
        answer_ = std::move(answer);
        askedPointer_ = ask;
        pointer_ = std::move(pointer);
        done_ = true;
    });
}

// The worker's part of an AppImage's update.
void Updater::StageImage(const std::string& release) {
    appimage::Stage(current_.image, current_.version, release, hooks_.image, &cancel_,
                    [this](int step, const char* words) {
                        std::lock_guard<std::mutex> lock(mutex_);
                        step_ = step;
                        steps_ = appimage::kSteps;
                        stepWords_ = words;
                        lines_.push_back("update: step " + std::to_string(step) + ": " + words);
                    },
                    *image_);
    std::lock_guard<std::mutex> lock(mutex_);
    lines_.insert(lines_.end(), image_->log.begin(), image_->log.end());
    image_->log.clear();
    staged_ = image_->ready;
    stageVersion_ = image_->version;
    stageFailure_ = image_->failure;
    done_ = true;
}

void Updater::Update() {
    if (!UpdatesItself() || Moving() || phase_ == Phase::Checking) return;
    Log("update: Update and Relaunch pressed: asking GitHub again, then " +
        (ScriptInstall() ? update::StageCommand(current_.install)[1] : "replacing " + current_.image.file));
    if (!ScriptInstall()) image_ = std::make_shared<appimage::Update>();
    Begin(Phase::Probing, [this] {
        net::Limits limits;
        limits.cancel = &cancel_;
        update::Answer answer = update::Check(current_, hooks_.questions, limits);
        const bool stage = answer.answered && !answer.found.empty() && !cancel_;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            answer_ = answer;
            if (!stage) {
                done_ = true;
                return;
            }
        }
        if (!ScriptInstall()) return StageImage(answer.found);
        const std::filesystem::path next = std::filesystem::u8path(current_.install.dir) / "build-next";
        const std::string waiting = (next / update::kLauncherFile).u8string();
        if (current_.install.previous && !hooks_.exists(waiting)) {
            // This launcher is the old one in build-prev, and DIR/build may be past the release already: that release
            // itself, or a dev build after it, which the release would take the player back from. Nothing to stage then:
            // the switch finds nothing waiting and opens DIR/build once this one has quit.
            const std::string build = update::BuildVersion(current_.install);
            update::Version parsed;
            if (update::ParseVersion(build, parsed) && !update::Newer(answer.found, build)) {
                std::lock_guard<std::mutex> lock(mutex_);
                staged_ = true;
                stageVersion_ = build;
                lines_.push_back("update: this is the launcher from before the last switch (build-prev); build has " + build +
                                 " already, so nothing is built");
                done_ = true;
                return;
            }
        }
        proc::Options options;
        options.argv = update::StageCommand(current_.install);
        options.workingDir = current_.install.dir;
        options.timeoutSeconds = 60 * 60;   // a slow computer builds in about ten minutes
        options.mergeStderr = true;
        options.cancel = &cancel_;
        bool sawResult = false, ok = false;
        std::string rest;
        options.onLine = [&](const std::string& line) {
            std::lock_guard<std::mutex> lock(mutex_);
            lines_.push_back("update: " + line);
            int step = 0, steps = 0;
            std::string words;
            if (update::ParseStep(line, step, steps, words)) {
                step_ = step;
                steps_ = steps;
                stepWords_ = words;
            }
            // The last RESULT line is the one (the script prints one, last).
            if (update::ParseResult(line, ok, rest)) sawResult = true;
        };
        // (the first line: the Staging phase starts, seen by Poll from step_)
        const proc::Result run = hooks_.run(options);
        std::lock_guard<std::mutex> lock(mutex_);
        if (run.Ok() && sawResult && ok) {
            if (hooks_.exists(waiting)) {
                staged_ = true;
                stageVersion_ = rest;
            } else if (current_.install.previous) {
                // DIR/build is the newest already, and this launcher is the old one in build-prev: the switch finds
                // nothing waiting and opens DIR/build once this one has quit.
                staged_ = true;
                stageVersion_ = rest;
                lines_.push_back("update: this is the launcher from before the last switch (build-prev); build has the newest");
            } else {
                alreadyCurrent_ = true;   // the script found this launcher current and built nothing
            }
        } else if (!run.started) {
            stageFailure_ = "The update script could not be started";
        } else if (run.cancelled) {
            stageFailure_ = "The update was stopped";
        } else if (run.timedOut) {
            stageFailure_ = "The update took more than an hour and was stopped";
        } else if (sawResult && !ok && !rest.empty()) {
            stageFailure_ = rest;
        } else {
            stageFailure_ = "The update script stopped without saying why (exit code " + std::to_string(run.exitCode) + ")";
        }
        done_ = true;
    });
}

void Updater::Poll() {
    std::vector<std::string> lines;
    bool done = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lines.swap(lines_);
        done = done_;
        if (phase_ == Phase::Probing && steps_ > 0) phase_ = Phase::Staging;
    }
    for (const std::string& line : lines) Log(line);
    if (!done) return;
    if (worker_.joinable()) worker_.join();
    std::lock_guard<std::mutex> lock(mutex_);
    done_ = false;
    const Phase was = phase_;
    phase_ = Phase::Idle;
    const update::Answer answer = answer_;
    if (was == Phase::Checking) SaySwitchFailure();
    if (was == Phase::Checking && askedPointer_) KeepPointer(pointer_);
    if (!answer.answered) {
        // No internet, GitHub down, a rate limit or junk: nothing is said, and the next launch asks again.
        offline_ = true;
        noTool_ = answer.noTool;
        if (noTool_ && settings_.Setting(kUpdateNoToolKey) != "1") {
            std::string err;
            settings_.SaveSetting(kUpdateNoToolKey, "1", err);
            notice_ = "The launcher cannot check for updates: install curl or wget";
        }
        Log("update check: no answer (" + answer.why + ")" + (was == Phase::Checking ? "; asked again next launch" : ""));
        return;
    }
    offline_ = noTool_ = false;
    if (settings_.Setting(kUpdateNoToolKey) == "1") {
        std::string err;
        settings_.SaveSetting(kUpdateNoToolKey, "0", err);
    }
    if (was == Phase::Checking) {
        std::string err;
        if (!settings_.SaveSetting(kUpdateLastCheckKey, std::to_string(checkTime_), err))
            Log("update check: cannot keep its time in launcher.ini: " + err);
    }
    if (answer.found.empty()) {
        Log("update check: up to date (this launcher is " + current_.version + ")");
        if (was != Phase::Checking) notice_ = "Already up to date";
        Remember("");
        return;
    }
    Log("update check: found version " + answer.found);
    Remember(answer.found);
    if (was == Phase::Checking) return;
    if (staged_) {
        phase_ = Phase::Staged;
        stagedVersion_ = stageVersion_;
        Log("update: version " + stageVersion_ + " is ready");
    } else if (alreadyCurrent_) {
        notice_ = "Already up to date";
        Log("update: the script found this launcher up to date");
        Remember("");
    } else if (!stageFailure_.empty()) {
        phase_ = Phase::Failed;
        failReason_ = stageFailure_;
        Log("update: did not finish: " + failReason_ + " (nothing was changed)");
    }
}

void Updater::SetEnabled(bool on) {
    enabled_ = on;
    Log(std::string("update check: turned ") + (on ? "on" : "off") + " in Settings");
}

bool Updater::Visible() const {
    if (phase_ == Phase::Probing || phase_ == Phase::Staging || phase_ == Phase::Staged || phase_ == Phase::Failed)
        return true;
    return enabled_ && !found_.empty();
}

std::string Updater::WhatsNewUrl() const {
    return net::ReleasePageUrl(found_);
}

std::string Updater::StepText() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (steps_ == 0) return "Starting";
    return stepWords_ + " (step " + std::to_string(step_) + " of " + std::to_string(steps_) + ")";
}

void Updater::Restart() {
    if (phase_ != Phase::Staged || switching_) return;
    if (!ScriptInstall()) {   // the file is replaced now; main starts it once the window is closed (main.cpp)
        const bool swapped = appimage::Swap(current_.image, hooks_.image, *image_);
        for (const std::string& line : image_->log) Log(line);
        image_->log.clear();
        if (!swapped) {
            phase_ = Phase::Failed;
            failReason_ = image_->failure;
            return;
        }
        appimage::SetRelaunch({current_.image, image_->swap, stagedVersion_, image_});
        switching_ = quit_ = true;
        return;
    }
    std::string err;
    const std::vector<std::string> argv = update::SwapCommand(current_.install, proc::CurrentId());
    if (!hooks_.spawn(argv, current_.install.dir, err)) {
        phase_ = Phase::Failed;
        failReason_ = "Could not start the switch to the new version: " + err;
        Log("update: " + failReason_);
        return;
    }
    Log("update: the switch to version " + stagedVersion_ + " starts when this launcher has quit (" + argv[1] + ")");
    switching_ = quit_ = true;
}

void Updater::Dismiss() {
    if (phase_ == Phase::Failed) phase_ = Phase::Idle;
}

bool Updater::TakeQuit() {
    const bool quit = quit_;
    quit_ = false;
    return quit;
}

void Updater::Shown() {
    const std::string line = appimage::Shown(current_.image);
    if (!line.empty()) Log(line);
}

std::string Updater::TakeNotice() {
    std::string notice;
    notice.swap(notice_);
    return notice;
}

}  // namespace tpw::ui
