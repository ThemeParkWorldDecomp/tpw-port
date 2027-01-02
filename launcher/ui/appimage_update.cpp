// appimage_update.cpp: see appimage_update.h.
#include "appimage_update.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifndef _WIN32
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

extern char** environ;
#endif

#include "sha256.h"
#include "updater.h"

namespace tpw::ui::appimage {
namespace fs = std::filesystem;
namespace {

constexpr const char* kFailureVariable = "TPW_APPIMAGE_NOT_UPDATED";   // from the launcher that put the old file back
constexpr int kDownloadSeconds = 60 * 60;   // one that stands still ends after half a minute (net.h)
constexpr int kTrySeconds = 120;            // "--version", which unpacks the whole file where there is no FUSE

fs::path Path(const std::string& text) { return fs::u8path(text); }

bool LowerHex(const std::string& text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string Sha256OfFile(const std::string& file) {
    std::ifstream in(Path(file), std::ios::binary);
    if (!in) return {};
    assets::Sha256 hash;
    std::vector<char> buffer(1 << 16);
    while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) || in.gcount() > 0)
        hash.Update(buffer.data(), static_cast<size_t>(in.gcount()));
    return in.bad() ? std::string() : hash.Final().Hex();
}

// On the disk, not only in memory, before the name points to it: a power cut must not leave half a launcher.
bool Sync(const fs::path& path) {
#ifndef _WIN32
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = fsync(fd) == 0 || errno == EINVAL;   // (EINVAL: this file system has no such thing)
    close(fd);
    return ok;
#else
    (void)path;
    return true;
#endif
}

bool Writable(const fs::path& path) {
#ifndef _WIN32
    return access(path.c_str(), W_OK) == 0;
#else
    (void)path;
    return true;
#endif
}

// `inner` is `outer` or below it, every link followed.
bool Inside(const fs::path& inner, const fs::path& outer) {
    std::error_code ec;
    const fs::path in = fs::canonical(inner, ec);
    if (ec) return false;
    const fs::path out = fs::canonical(outer, ec);
    if (ec) return false;
    const fs::path rest = in.lexically_relative(out);
    return !rest.empty() && *rest.begin() != fs::path("..");
}

bool LinkOrCopy(const std::string& from, const std::string& to, std::string& err) {
    std::error_code ec;
    fs::create_hard_link(Path(from), Path(to), ec);
    if (!ec) return true;
    ec.clear();   // a file system without links (a USB stick): a copy
    if (fs::copy_file(Path(from), Path(to), ec) && !ec && Sync(Path(to))) return true;
    err = ec ? ec.message() : "the copy could not be written to the disk";
    return false;
}

bool Rename(const std::string& from, const std::string& to, std::string& err) {
    std::error_code ec;
    fs::rename(Path(from), Path(to), ec);
    if (ec) err = ec.message();
    return !ec;
}

void Remove(const std::string& file) {
    std::error_code ec;
    fs::remove(Path(file), ec);
}

// The version `file` says it is, run with --version; empty when it does not run or says none.
std::string AskVersion(const Place& place, const std::string& file, const Tools& tools, const std::atomic<bool>* cancel,
                       std::vector<std::string>& log) {
    proc::Options options;
    options.argv = {file, "--version"};
    options.timeoutSeconds = kTrySeconds;
    options.maxOutputBytes = 4096;
    options.cancel = cancel;
    options.env = ChildEnvironment(place);
    const proc::Result run = tools.run(options);
    const std::string version = run.Ok() ? PrintedVersion(run.output) : std::string();
    if (version.empty())
        log.push_back("update: " + file + " --version " +
                      (!run.started ? "could not be started" : run.timedOut ? "did not end" :
                       "ended with exit code " + std::to_string(run.exitCode)) +
                      " and named no version");
    return version;
}

std::shared_ptr<Relaunch> gRelaunch;
}  // namespace

Identity Identify(const std::string& file) {
    Identity identity;
    std::error_code ec;
    if (!fs::is_regular_file(Path(file), ec)) return identity;
    identity.size = fs::file_size(Path(file), ec);
    if (ec) return Identity();
    identity.written = static_cast<std::int64_t>(fs::last_write_time(Path(file), ec).time_since_epoch().count());
    identity.there = !ec;
    return identity;
}

Place FindPlace(const std::string& appimage, const std::string& appdir, const std::string& programFolder) {
    Place place;
    if (appimage.empty() || appdir.empty() || !Inside(Path(programFolder), Path(appdir))) return place;
    place.appImage = true;
    place.extracted = Path(appdir).filename().u8string().rfind("appimage_extracted_", 0) == 0;
    std::error_code ec;
    const fs::path file = fs::canonical(Path(appimage), ec);
    place.file = ec ? appimage : file.u8string();
    place.identity = Identify(place.file);
    if (!place.identity.there) place.why = "its file is not where APPIMAGE says";
    else if (!Writable(file)) place.why = "its file cannot be written to";
    else if (!Writable(file.parent_path())) place.why = "its folder cannot be written to";
    place.canUpdate = place.why.empty();
    place.readOnly = place.identity.there && !place.canUpdate;
    return place;
}

Place FindOwnPlace(const std::string& programFolder) {
#if defined(__linux__) && defined(__x86_64__)
    const char* appimage = std::getenv("APPIMAGE");
    const char* appdir = std::getenv("APPDIR");
    return FindPlace(appimage != nullptr ? appimage : "", appdir != nullptr ? appdir : "", programFolder);
#else
    (void)programFolder;
    return {};
#endif
}

std::string AssetName(const std::string& version) { return "STP-TPW-Launcher-" + version + "-x86_64.AppImage"; }

std::string SumOf(const std::string& sums, const std::string& name) {
    std::istringstream in(sums);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // "SUM  NAME" (sha256sum's text form) or "SUM *NAME" (its binary one)
        if (line.size() == 66 + name.size() && line[64] == ' ' && (line[65] == ' ' || line[65] == '*') &&
            line.compare(66, std::string::npos, name) == 0 && LowerHex(line.substr(0, 64)))
            return line.substr(0, 64);
    }
    return {};
}

std::string PrintedVersion(const std::string& output) {
    std::string line = output.substr(0, output.find('\n'));
    if (!line.empty() && line.back() == '\r') line.pop_back();
    // Whatever the launcher is called by then, and whatever it says after its version.
    for (size_t at = line.find(" v"); at != std::string::npos; at = line.find(" v", at + 1)) {
        const std::string version = line.substr(at + 2, line.find(' ', at + 2) - (at + 2));
        update::Version parsed;
        if (update::ParseVersion(version, parsed)) return version;
    }
    return {};
}

std::string DownloadFile(const std::string& file) {
    const fs::path path = Path(file);
    return (path.parent_path() / Path("." + path.filename().u8string() + ".new")).u8string();
}

std::string BackupFile(const std::string& file) { return file + ".before-update"; }

#ifndef _WIN32
namespace {
// An open file's lock (flock: it goes with the process). Busy only when somebody else has it.
Lock::Result LockOpen(int fd) {
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) return Lock::Result::Taken;
    return errno == EWOULDBLOCK ? Lock::Result::Busy : Lock::Result::Taken;   // no locks on this file system
}
}  // namespace

Lock::Result Lock::Take(const std::string& file) {
    Release();
    const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return Result::Failed;
    const Result result = LockOpen(fd);
    if (result == Result::Busy) close(fd);
    else handle_ = fd;
    return result;
}

Lock::Result Lock::Create(const std::string& file, std::string& err) {
    Release();
    // Read only: a file that is open for writing cannot be run (Stage's --version).
    const int fd = open(file.c_str(), O_RDONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        err = std::strerror(errno);
        return errno == EACCES || errno == EPERM || errno == EROFS ? Result::Busy : Result::Failed;
    }
    handle_ = fd;
    LockOpen(fd);
    return Result::Taken;
}

void Lock::Release() {
    if (handle_ >= 0) close(static_cast<int>(handle_));
    handle_ = -1;
}
#else
// Windows has no AppImage: only the tests run this there, without locks.
Lock::Result Lock::Take(const std::string& file) { return Identify(file).there ? Result::Taken : Result::Failed; }
Lock::Result Lock::Create(const std::string& file, std::string& err) {
    std::ofstream out(Path(file), std::ios::binary);
    if (!out) err = "cannot be written";
    return out ? Result::Taken : Result::Failed;
}
void Lock::Release() {}
#endif

void Discard(const Place& place, Update& update) {
    if (update.ready && update.swap) Remove(DownloadFile(place.file));   // (else there is none of ours)
    update.ready = update.swap = false;
    update.downloadLock.Release();
    update.lock.Release();
}

void Stage(const Place& place, const std::string& current, const std::string& release, const Tools& tools,
           const std::atomic<bool>* cancel, const std::function<void(int, const char*)>& step, Update& update) {
    const std::string download = DownloadFile(place.file), name = AssetName(release);
    bool created = false;
    auto fail = [&](const char* words, const std::string& detail) {
        update.failure = cancel != nullptr && *cancel ? kStopped : words;
        if (!detail.empty()) update.log.push_back("update: " + detail);
        if (created) Remove(download);
        update.downloadLock.Release();
        update.lock.Release();
    };
    if (!place.canUpdate) return fail(kNotWritable, place.why);
    if (!update::Newer(release, current)) return fail(kChanged, release + " is not newer than this launcher, " + current);
    if (!Identify(place.file).there) return fail(kMoved, place.file + " is not there any more");
    if (update.lock.Take(place.file) == Lock::Result::Busy) return fail(kBusy, "another process has " + place.file + " locked");
    if (!(Identify(place.file) == place.identity)) {
        // Another launcher updated it, or the player put a newer one there: that one is opened as it is.
        const std::string there = AskVersion(place, place.file, tools, cancel, update.log);
        if (there.empty() || update::Newer(release, there) || !update::Newer(there, current))
            return fail(kChanged, place.file + " is another file than the one this launcher was started from (" +
                                      (there.empty() ? "no version" : there) + ")");
        update.log.push_back("update: " + place.file + " is version " + there + " already; nothing is downloaded");
        update.version = there;
        update.ready = true;
        update.swap = false;
        return;
    }

    step(1, "Downloading the new version");
    std::error_code ec;
    if (fs::symlink_status(Path(download), ec).type() != fs::file_type::not_found) {   // from an update that was cut off
        if (Lock left; left.Take(download) == Lock::Result::Busy) return fail(kBusy, "another process has " + download + " locked");
        Remove(download);
    }
    net::Limits limits;
    limits.cancel = cancel;
    const net::Download sums = tools.text(release, "SHA256SUMS.txt", limits);
    if (!sums.ok)
        return fail(sums.problem == net::Download::Problem::NotThere ? kNotInRelease : kNoDownload,
                    "SHA256SUMS.txt of version " + release + ": " + sums.why);
    const std::string sum = SumOf(sums.body, name);
    if (sum.empty()) return fail(kNotInRelease, "SHA256SUMS.txt of version " + release + " does not name " + name);
    std::string err;
    const Lock::Result made = update.downloadLock.Create(download, err);
    if (made != Lock::Result::Taken)
        return fail(made == Lock::Result::Busy ? kNotWritable : kNotSaved, download + " cannot be made: " + err);
    created = true;
    limits.seconds = kDownloadSeconds;
    const net::Download got = tools.file(release, name, download, limits);
    if (!got.ok)
        return fail(got.problem == net::Download::Problem::NotThere ? kNotInRelease
                    : got.problem == net::Download::Problem::Disk   ? kNotSaved
                                                                    : kNoDownload,
                    name + ": " + got.why);

    step(2, "Checking the new version");
    const std::string is = Sha256OfFile(download);
    if (is != sum) return fail(kWrongSum, name + " has the SHA-256 " + is + ", not " + sum);
    const fs::perms mode = fs::status(Path(place.file), ec).permissions();
    fs::permissions(Path(download), mode | fs::perms::owner_read | fs::perms::owner_exec | fs::perms::owner_write, ec);
    if (ec) return fail(kNotSaved, download + " cannot be made runnable: " + ec.message());
    if (!Sync(Path(download))) return fail(kNotSaved, download + " could not be written to the disk");

    step(3, "Trying the new version");
    const std::string says = AskVersion(place, download, tools, cancel, update.log);
    if (says != release || (cancel != nullptr && *cancel))
        return fail(kDoesNotStart, name + " says it is version \"" + says + "\"");
    update.log.push_back("update: " + name + " is downloaded, is the release's own (SHA-256 " + sum + ") and starts");
    update.version = release;
    update.ready = update.swap = true;
}

bool Swap(const Place& place, const Tools& tools, Update& update) {
    const std::string backup = BackupFile(place.file);
    auto fail = [&](const char* words, const std::string& detail) {
        update.failure = words;
        update.log.push_back("update: " + detail);
        Discard(place, update);
        return false;
    };
    if (!update.ready) return false;
    const Identity now = Identify(place.file);
    if (!now.there) return fail(kMoved, place.file + " is not there any more");
    if (!update.swap) return true;
    if (!(now == place.identity)) return fail(kChanged, place.file + " was changed since the download");
    Remove(backup);
    std::string err;
    if (!(tools.link ? tools.link : LinkOrCopy)(place.file, backup, err)) {
        Remove(backup);
        return fail(kNotReplaced, backup + " cannot be made: " + err);
    }
    if (!(tools.rename ? tools.rename : Rename)(DownloadFile(place.file), place.file, err)) {
        Remove(backup);
        return fail(kNotReplaced, place.file + " cannot be replaced: " + err);
    }
    Sync(Path(place.file).parent_path());
    update.log.push_back("update: " + place.file + " is version " + update.version + " now; the old one is " + backup +
                         " until the new one has opened");
    return true;
}

std::string Shown(const Place& place) {
    if (!place.appImage || !(Identify(place.file) == place.identity)) return {};
    std::string said;
    std::error_code ec;
    if (fs::remove(Path(BackupFile(place.file)), ec))
        said = "update: this launcher has opened, so the one from before the update (" + BackupFile(place.file) + ") is removed";
    const std::string download = DownloadFile(place.file);
    if (Lock left; left.Take(download) == Lock::Result::Taken && fs::remove(Path(download), ec))
        said += std::string(said.empty() ? "update: " : "; ") + "an unfinished download (" + download + ") is removed";
    return said;
}

std::vector<std::pair<std::string, std::string>> ChildEnvironment(const Place& place) {
    return {{"APPIMAGE", ""},        {"APPDIR", ""},           {"ARGV0", ""},
            {"OWD", ""},             {"TARGET_APPIMAGE", ""},  {kFailureVariable, ""},
            {"APPIMAGELAUNCHER_DISABLE", "1"},                 {"APPIMAGE_EXTRACT_AND_RUN", place.extracted ? "1" : ""}};
}

void SetRelaunch(Relaunch relaunch) { gRelaunch = std::make_shared<Relaunch>(std::move(relaunch)); }

bool TakeRelaunch(Relaunch& out) {
    if (!gRelaunch) return false;
    out = *gRelaunch;
    gRelaunch.reset();
    return true;
}

bool Finish(const Relaunch& relaunch, const std::vector<std::string>& arguments, const Starter& starter,
            const std::function<void(const std::string&)>& log) {
    const std::string& file = relaunch.place.file;
    const std::string backup = BackupFile(file);
    std::vector<std::string> argv = {file};
    argv.insert(argv.end(), arguments.begin(), arguments.end());
    const Identity ours = Identify(file);
    auto waiting = [&] {
        std::error_code ec;
        return fs::exists(Path(backup), ec);
    };
    std::string why;
    if (!starter.start(argv, why)) {
        why = "could not be started: " + why;
    } else if (!relaunch.swapped) {
        log("update: version " + relaunch.version + " (" + file + ") is started");
        return true;
    } else {
        log("update: version " + relaunch.version + " is started; waiting for its first picture");
        int waited = 0, code = 0;
        bool ended = false;
        while (waiting() && !ended && waited < kOpenSeconds * 1000) {
            ended = starter.ended(code);
            if (ended) break;
            starter.wait(100);
            waited += 100;
        }
        if (!waiting()) {
            log("update: version " + relaunch.version + " has opened");
            return true;
        }
        if (!ended) starter.stop();
        why = ended ? "ended with exit code " + std::to_string(code) + " before it had a window"
                    : "had no window after " + std::to_string(kOpenSeconds) + " s and was stopped";
    }
    log("update: version " + relaunch.version + " " + why);
    if (!relaunch.swapped) return false;
    if (!(Identify(file) == ours)) {
        log("update: " + file + " was changed meanwhile, so it is left alone");
        return false;
    }
    std::string err;
    if (!Rename(backup, file, err)) {
        log("update: the old launcher cannot be put back: " + err + "; it is " + backup);
        return false;
    }
    Sync(Path(file).parent_path());
    log("update: the old launcher is put back as " + file + " and opened");
    if (!starter.reopen(argv, kPutBack, err)) log("update: the old launcher could not be started: " + err);
    return false;
}

std::vector<std::string> KeptArguments(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--data") return {"--data", argv[i + 1]};
    return {};
}

std::string TakeFailure() {
    const char* said = SDL_getenv(kFailureVariable);
    const std::string failure = said != nullptr ? said : "";
    SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), kFailureVariable);
    SDL_unsetenv_unsafe(kFailureVariable);
    return failure;
}

#ifndef _WIN32
namespace {
// Starts a program in a process group of its own (so that all of it can be stopped), on the null device, with this
// process's environment and `env` (ChildEnvironment's form). `here`: in this process's place instead; returns only when
// that fails.
bool StartGroup(const std::vector<std::string>& argv, const std::vector<std::pair<std::string, std::string>>& env,
                pid_t& pid, std::string& err, bool here = false) {
    std::vector<std::string> lines;
    for (char** at = environ; *at != nullptr; ++at) {
        const std::string line = *at, name = line.substr(0, line.find('='));
        if (std::none_of(env.begin(), env.end(), [&](const auto& e) { return e.first == name; })) lines.push_back(line);
    }
    for (const auto& [name, value] : env)
        if (!value.empty()) lines.push_back(name + "=" + value);
    std::vector<char*> args, envp;
    for (const std::string& arg : argv) args.push_back(const_cast<char*>(arg.c_str()));
    for (const std::string& line : lines) envp.push_back(const_cast<char*>(line.c_str()));
    args.push_back(nullptr);
    envp.push_back(nullptr);
    if (here) {
        execve(args[0], args.data(), envp.data());
        err = std::strerror(errno);
        return false;
    }
    posix_spawnattr_t attributes;
    posix_spawn_file_actions_t actions;
    posix_spawnattr_init(&attributes);
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
    const int rc = posix_spawn(&pid, args[0], &actions, &attributes, args.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    if (rc != 0) err = std::strerror(rc);
    return rc == 0;
}
}  // namespace

Starter ProcessStarter(const Place& place) {
    Starter starter;
    auto pid = std::make_shared<pid_t>(0);
    auto env = ChildEnvironment(place);
    starter.start = [pid, env](const std::vector<std::string>& argv, std::string& err) { return StartGroup(argv, env, *pid, err); };
    starter.ended = [pid](int& code) {
        int status = 0;
        if (waitpid(*pid, &status, WNOHANG) != *pid) return false;
        code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        return true;
    };
    starter.wait = [](int ms) { SDL_Delay(static_cast<Uint32>(ms)); };
    starter.stop = [pid] {
        kill(-*pid, SIGTERM);
        for (int waited = 0; waited < 5000; waited += 50) {
            if (waitpid(*pid, nullptr, WNOHANG) == *pid) break;
            SDL_Delay(50);
        }
        // (the AppImage runtime's own process takes its mount down when the launcher is gone)
        for (int waited = 0; waited < 2000 && kill(-*pid, 0) == 0; waited += 50) SDL_Delay(50);
        kill(-*pid, SIGKILL);   // what is left of it
        waitpid(*pid, nullptr, WNOHANG);
    };
    // Extracted (no FUSE), the old AppImage runs from the folder this process runs from, which is named after the file's
    // contents. The runtime is meant to clear that folder away when this process ends (20251108 leaves it there, a later
    // one may not), so the old AppImage takes this process's place, and the runtime goes on waiting.
    starter.reopen = [env, here = place.extracted](const std::vector<std::string>& argv, const std::string& reason, std::string& err) {
        auto said = env;
        for (auto& [name, value] : said)
            if (name == kFailureVariable) value = reason;
        pid_t old = 0;
        return StartGroup(argv, said, old, err, here);
    };
    return starter;
}
#else
Starter ProcessStarter(const Place&) {
    Starter starter;
    starter.start = [](const std::vector<std::string>&, std::string& err) {
        err = "Windows has no AppImage";
        return false;
    };
    starter.ended = [](int&) { return true; };
    starter.stop = [] {};
    starter.wait = [](int) {};
    starter.reopen = [](const std::vector<std::string>&, const std::string&, std::string&) { return false; };
    return starter;
}
#endif

}  // namespace tpw::ui::appimage
