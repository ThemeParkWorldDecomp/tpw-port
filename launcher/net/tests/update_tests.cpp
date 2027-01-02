// update_tests.cpp: the network module (launcher/net/net.h) and the update check (launcher/ui/updater.h), with no
// internet. The curl it runs is this program itself (TPW_NET_CURL, with TPW_NET_FAKE saying what to answer): GitHub's
// answers, a captive portal's, junk, silence and a flood. Then the system's curl against a port nothing listens on: no
// answer, quickly. Then the Updater with a scripted update script: staged, failed, already current, offline. Then the
// online server's address: tpw-port's online.txt parsed (a good file, junk, two server lines, too long, a scheme or a
// port), fetched through the fake curl, kept by the Updater, and the order ChooseOnlineServer takes the four in.
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "net.h"
#include "updater.h"

namespace fs = std::filesystem;
using namespace tpw;

namespace {

int gFailures = 0;
int gChecks = 0;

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

constexpr const char* kPage = "https://github.com/ThemeParkWorldDecomp/tpw-port";
constexpr const char* kPointer = "https://raw.githubusercontent.com/ThemeParkWorldDecomp/tpw-port/main/online.txt";
constexpr const char* kStore = "https://store.example/file?sig=a%2Fb&x=1";   // where a release's file really is
constexpr const char* kSums = "0123  a file\n4567  another\n";

// This program as wget, told from curl by its first argument. It answers only when asked as net.cpp must ask, by
// address: GitHub's redirect to the newest release, online.txt, and v9.8.7's files one redirect away.
int FakeWget(const std::string& mode, const std::vector<std::string>& args) {
    auto has = [&](const char* arg) { return std::find(args.begin(), args.end(), arg) != args.end(); };
    auto after = [&](const char* flag) {
        const auto at = std::find(args.begin(), args.end(), flag);
        return at == args.end() || at + 1 == args.end() ? std::string() : *(at + 1);
    };
    const std::string url = args.back(), out = after("-O");
    if (!has("--max-redirect=0") || !has("-q") || !has("--no-hsts") || after("-t") != "1" || after("-T").empty() || out.empty())
        return 2;   // wget's "parse error"
    auto head = [&](const std::string& lines) {
        if (has("-S")) std::fprintf(stderr, "%s", lines.c_str());
        std::fflush(stderr);
    };
    auto redirect = [&](const std::string& to) {
        head("  HTTP/1.1 302 Found\n  Date: Fri, 01 Jan 2027 00:00:00 GMT\n  Location: " + to + "\n  Server: x\n");
        return 8;
    };
    auto body = [&](const std::string& text) {
        head("  HTTP/1.1 200 OK\n  Content-Type: text/plain\n");
        if (out == "-") {
            std::fwrite(text.data(), 1, text.size(), stdout);
            std::fflush(stdout);
        } else {
            std::ofstream(fs::u8path(out), std::ios::binary) << text;
        }
        return 0;
    };
    if (mode == "wget-offline") return 4;   // "network failure": nothing printed
    if (mode == "wget-sleep") SDL_Delay(30000);
    if (mode == "wget-portal") return url.rfind("https://portal.example", 0) == 0 ? body("<html>") : redirect("https://portal.example/login");
    if (mode == "wget-plain")   // http: never followed
        return url.rfind("http://", 0) == 0 ? body(kSums) : redirect("http://store.example/file");
    if (mode == "wget-round") return redirect(url);
    if (mode == "wget-full" && url == kStore) {
        head("  HTTP/1.1 200 OK\n");
        return 3;   // "file I/O error"
    }
    if (url == std::string(kPage) + "/releases/latest") return redirect(std::string(kPage) + "/releases/tag/v9.8.7");
    if (url == kPointer) return body("server=192.0.2.11\n");
    if (url == std::string(kPage) + "/releases/download/v9.8.7/SUMS.txt") return redirect(kStore);
    if (url == kStore) return body(kSums);
    head("  HTTP/1.1 404 Not Found\n  Content-Length: 9\n");
    return 8;
}

// This program as the curl of a download: the same files, when asked with every limit there is.
int FakeCurlFile(const std::string& mode, const std::vector<std::string>& args) {
    auto after = [&](const char* flag) {
        const auto at = std::find(args.begin(), args.end(), flag);
        return at == args.end() || at + 1 == args.end() ? std::string() : *(at + 1);
    };
    const bool right = args[0] == "-q" && std::find(args.begin(), args.end(), "-f") != args.end() &&
                       std::find(args.begin(), args.end(), "-L") != args.end() && after("--max-redirs") == "5" &&
                       after("--proto") == "=https" && after("--proto-redir") == "=https" &&
                       after("--speed-time") == "30" && after("--speed-limit") == "100";
    if (!right) return 2;
    const std::string out = after("-o");
    if (mode == "file-offline") return 6;
    if (mode == "file-full") return 23;
    if (args.back() != std::string(kPage) + "/releases/download/v9.8.7/SUMS.txt") {
        if (!after("-w").empty()) std::printf("404");
        std::fflush(stdout);
        return 22;
    }
    if (out.empty()) std::fwrite(kSums, 1, std::string(kSums).size(), stdout);
    else std::ofstream(fs::u8path(out), std::ios::binary) << kSums;
    if (!after("-w").empty()) std::printf("200");
    std::fflush(stdout);
    return 0;
}

// This program as curl: TPW_NET_FAKE names the answer. Also as any program process.h starts (TestProcessFolder).
int FakeCurl(const std::string& mode, int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--no-config") return FakeWget(mode, {argv + 1, argv + argc});
    if (mode.rfind("file", 0) == 0 && argc > 1) return FakeCurlFile(mode, {argv + 1, argv + argc});
    if (mode == "release") std::printf("302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v9.8.7");
    else if (mode == "older") std::printf("302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.1");
    else if (mode == "none") std::printf("302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases");
    else if (mode == "portal") std::printf("200 ");
    else if (mode == "elsewhere") std::printf("302 https://portal.example/login?next=github.com");
    else if (mode == "beta") std::printf("302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v1.2.3-beta");
    else if (mode == "html") std::printf("<html><body>Sign in to the hotel's wifi</body></html>");
    else if (mode == "fail") return 22;
    else if (mode == "pointer") std::printf("# the online server\nserver=192.0.2.7\n");
    else if (mode == "pointer-junk") std::printf("server=http://192.0.2.7:7598/\n");
    else if (mode == "pointer-args") {   // an address only when asked as OnlineServerPointer must ask
        const std::vector<std::string> args(argv + 1, argv + argc);
        auto pair = [&](const char* flag, const char* value) {
            const auto at = std::find(args.begin(), args.end(), flag);
            return at != args.end() && at + 1 != args.end() && *(at + 1) == value;
        };
        const bool right = std::find(args.begin(), args.end(), "-f") != args.end() && pair("--max-redirs", "0") &&
                           pair("--max-filesize", "4096") && pair("--proto", "=https") && !args.empty() &&
                           args.back() == "https://raw.githubusercontent.com/ThemeParkWorldDecomp/tpw-port/main/online.txt";
        std::printf(right ? "server=192.0.2.9\n" : "asked wrongly\n");
    }
    else if (mode == "sleep") SDL_Delay(30000);
    else if (mode == "flood") {
        std::string chunk(4096, 'x');
        for (int i = 0; i < 64; ++i) std::fwrite(chunk.data(), 1, chunk.size(), stdout);
    } else if (mode == "args") {
        for (int i = 1; i < argc; ++i) std::printf("%s\n", argv[i]);
    } else if (mode == "pwd") {
        std::error_code ec;
        std::printf("%s\n", fs::current_path(ec).u8string().c_str());
    } else if (mode == "spawned") {   // where it runs, and whether its output and error can be written
        std::error_code ec;
        const bool out = std::fputs("x\n", stdout) >= 0 && std::fflush(stdout) == 0;
        const bool err = std::fputs("x\n", stderr) >= 0 && std::fflush(stderr) == 0;
        std::ofstream("spawned.tmp") << fs::current_path(ec).u8string() << "\n" << (out ? "out" : "") << "\n"
                                     << (err ? "err" : "") << "\n";
        fs::rename("spawned.tmp", "spawned.txt", ec);
    } else if (mode == "console") {
#ifdef _WIN32
        std::printf("%s\n", GetConsoleWindow() == nullptr ? "no window" : "a console window");
#else
        std::printf("no window\n");
#endif
    }
    std::fflush(stdout);
    return 0;
}

void Fake(const char* mode) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_FAKE", mode, true);
}

Uint64 Since(Uint64 start) { return SDL_GetTicks() - start; }

bool Has(const std::vector<std::string>& argv, const std::string& arg) {
    return std::find(argv.begin(), argv.end(), arg) != argv.end();
}

// The argument after `flag` (empty when there is none).
std::string After(const std::vector<std::string>& argv, const std::string& flag) {
    const auto at = std::find(argv.begin(), argv.end(), flag);
    return at == argv.end() || at + 1 == argv.end() ? std::string() : *(at + 1);
}

// launcher.ini's keys, in memory.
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

// Polls until the updater's thread has finished (or 5 seconds).
void Settle(ui::Updater& updater) {
    const Uint64 start = SDL_GetTicks();
    while (Since(start) < 5000) {
        updater.Poll();
        const ui::Updater::Phase phase = updater.CurrentPhase();
        if (phase != ui::Updater::Phase::Checking && phase != ui::Updater::Phase::Probing &&
            phase != ui::Updater::Phase::Staging)
            return;
        SDL_Delay(5);
    }
}

void TestParsers() {
    using net::ParseLatestRelease;
    net::Release r = ParseLatestRelease("302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.3");
    Check(r.answered && r.version == "0.0.3", "a release tag is an answer");
    r = ParseLatestRelease("302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases\n");
    Check(r.answered && r.version.empty(), "no release yet is an answer, with no version");
    for (const char* junk : {"", "200 ", "200 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.3",
                             "301 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.3",
                             "302 http://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.3",
                             "302 https://github.com/Someone/tpw-port/releases/tag/v0.0.3",
                             "302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0",
                             "302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.3x",
                             "302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/0.0.3",
                             "302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.3/",
                             "302 https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v1234567.0.0",
                             "302 https://github.com/login", "<html>"}) {
        r = ParseLatestRelease(junk);
        Check(!r.answered && !r.why.empty(), std::string("junk is no answer: \"") + junk + "\"");
    }
    Check(net::ReleasePageUrl("0.0.4") == "https://github.com/ThemeParkWorldDecomp/tpw-port/releases/tag/v0.0.4",
          "the release page");
}

void TestFakeCurl(const std::string& self) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", self.c_str(), true);
    Fake("args");
    net::Fetched f = net::Curl({"https://example.invalid/x"});
    f.output.erase(std::remove(f.output.begin(), f.output.end(), '\r'), f.output.end());   // printf's \r\n on Windows
    Check(f.ok && f.output.rfind("-q\n", 0) == 0, "curl's first argument is -q (no .curlrc): " + f.output.substr(0, 40));
    Check(f.output.find("--proto\n=https\n") != std::string::npos &&
              f.output.find("--proto-redir\n=https\n") != std::string::npos,
          "https only, also after a redirect");
    Check(f.output.find("--max-time\n10\n") != std::string::npos, "a time limit");

    Fake("release");
    net::Release r = net::LatestRelease();
    Check(r.answered && r.version == "9.8.7", "LatestRelease through curl: " + r.why);
    for (const char* junk : {"portal", "elsewhere", "beta", "html", "fail"}) {
        Fake(junk);
        r = net::LatestRelease();
        Check(!r.answered, std::string("LatestRelease refuses ") + junk);
    }
    Fake("flood");
    f = net::Curl({"x"});
    Check(!f.ok && f.why.find("too long") != std::string::npos, "a flood is cut off: " + f.why);

    // Silence: stopped at the limit and 2 seconds more, however long curl would wait.
    Fake("sleep");
    net::Limits limits;
    limits.seconds = 1;
    Uint64 start = SDL_GetTicks();
    r = net::LatestRelease(limits);
    Uint64 took = Since(start);
    Check(!r.answered && took < 5000, "a curl that never answers is no answer in " + std::to_string(took) + " ms");

    // The launcher closing: the cancel flag stops curl at once.
    std::atomic<bool> cancel{false};
    limits.seconds = 10;
    limits.cancel = &cancel;
    std::thread closer([&] {
        SDL_Delay(200);
        cancel = true;
    });
    start = SDL_GetTicks();
    r = net::LatestRelease(limits);
    took = Since(start);
    closer.join();
    Check(!r.answered && took < 4000, "a cancelled check ends in " + std::to_string(took) + " ms");

    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", "", true);
}

// net.h ParseWget: what "wget -S" prints, in the forms of wget 1.21 and 1.25, and of a page in between.
void TestParseWget() {
    net::WgetAnswer a = net::ParseWget("  HTTP/1.1 302 Found\n  Server: github.com\n  Location: https://a.example/b?c=d&e=f\n");
    Check(a.status == 302 && a.location == "https://a.example/b?c=d&e=f", "wget's redirect: " + a.location);
    a = net::ParseWget("HTTP/2 200\r\nlocation: x\r\n");
    Check(a.status == 200 && a.location == "x", "lower case, Windows line ends, no words after the number");
    a = net::ParseWget("  HTTP/1.1 302 Found\n  Location: https://a.example/\n  HTTP/1.1 200 OK\n  X: y\n");
    Check(a.status == 200 && a.location.empty(), "the last answer counts, without the earlier one's Location");
    for (const char* none : {"", "junk\n", "HTTP/\n", "HTTP/1.1\n", "HTTP/1.1 \n", "HTTP/1.1 ab\n", "Location:\n", "Location: \n"})
        Check(net::ParseWget(none).status == 0 && net::ParseWget(none).location.empty(), std::string("no answer in \"") + none + "\"");
}

std::string ReadAll(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Where there is no curl (Ubuntu 24.04's desktop): the same questions and downloads by wget, one redirect at a time and
// https only; and a release's files by curl; and with neither program, no answer that says so.
void TestWgetAndDownloads(const fs::path& root, const std::string& self) {
    using Problem = net::Download::Problem;
    auto hook = [](const std::string& value) {
        SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", value.c_str(), true);
    };
    const fs::path file = root / "a download";
    net::Limits limits;
    hook("wget:" + self);
    Check(net::NetProgram().kind == net::Program::Kind::Wget && net::NetProgram().path == self, "the hook names a wget");
    Fake("wget");
    net::Release r = net::LatestRelease();
    Check(r.answered && r.version == "9.8.7" && !r.noTool, "the newest release by wget: " + r.version + " " + r.why);
    net::OnlinePointer p = net::OnlineServerPointer();
    Check(p.ok && p.server == "192.0.2.11", "the online server's address by wget: " + p.why);
    Check(!net::Curl({"x"}).ok, "nothing else is asked with curl's words");
    for (const char* how : {"wget", "file"}) {   // wget, then curl
        const std::string by = std::string(" (") + how + ")";
        if (std::string(how) == "file") hook(self);
        Fake(how);
        net::Download d = net::ReleaseText("9.8.7", "SUMS.txt");
        d.body.erase(std::remove(d.body.begin(), d.body.end(), '\r'), d.body.end());   // stdout's on Windows
        Check(d.ok && d.body == kSums && d.problem == Problem::None, "a short file as text" + by + ": " + d.body + d.why);
        d = net::ReleaseFile("9.8.7", "SUMS.txt", file.u8string(), limits);
        Check(d.ok && ReadAll(file) == kSums, "a file" + by + ": " + d.why);
        d = net::ReleaseFile("9.8.7", "nothing", file.u8string(), limits);
        Check(!d.ok && d.problem == Problem::NotThere, "a file the release has not" + by + ": " + d.why);
        d = net::ReleaseText("9.8.7", "nothing");
        Check(!d.ok && d.problem == Problem::NotThere && d.body.empty(), "a text the release has not" + by + ": " + d.why);
        Fake((std::string(how) + "-offline").c_str());
        d = net::ReleaseFile("9.8.7", "SUMS.txt", file.u8string(), limits);
        Check(!d.ok && d.problem == Problem::Network, "no internet" + by + ": " + d.why);
        Fake((std::string(how) + "-full").c_str());
        d = net::ReleaseFile("9.8.7", "SUMS.txt", file.u8string(), limits);
        Check(!d.ok && d.problem == Problem::Disk, "a full disk" + by + ": " + d.why);
    }
    hook("wget:" + self);
    for (const char* bad : {"wget-plain", "wget-round"}) {
        Fake(bad);
        net::Download d = net::ReleaseFile("9.8.7", "SUMS.txt", file.u8string(), limits);
        Check(!d.ok && d.problem == Problem::Network && d.why.find("redirect") != std::string::npos,
              std::string("refused: ") + bad + ": " + d.why);
    }
    for (const char* bad : {"wget-portal", "wget-offline"}) {
        Fake(bad);
        r = net::LatestRelease();
        Check(!r.answered && !r.why.empty() && !r.noTool, std::string("LatestRelease by wget refuses ") + bad + ": " + r.why);
        p = net::OnlineServerPointer();
        Check(!p.ok, std::string("online.txt by wget refuses ") + bad);
    }
    Fake("wget-sleep");
    limits.seconds = 1;
    Uint64 start = SDL_GetTicks();
    r = net::LatestRelease(limits);
    Check(!r.answered && Since(start) < 6000, "a wget that never answers: " + std::to_string(Since(start)) + " ms");
    std::atomic<bool> cancel{true};
    limits.seconds = 20;
    limits.cancel = &cancel;
    start = SDL_GetTicks();
    const net::Download stopped = net::ReleaseFile("9.8.7", "SUMS.txt", file.u8string(), limits);
    Check(stopped.problem == Problem::Stopped && Since(start) < 6000, "a stopped download: " + stopped.why);

    hook("none");
    r = net::LatestRelease();
    Check(!r.answered && r.noTool && r.why.find("neither curl nor wget") != std::string::npos, "no program: " + r.why);
    Check(!net::OnlineServerPointer().ok && net::ReleaseFile("9.8.7", "x", file.u8string(), {}).problem == Problem::NoTool &&
              net::ReleaseText("9.8.7", "x").problem == Problem::NoTool,
          "no program: nothing is downloaded");
    {   // the launcher says it: a notice once, the button's and the Settings box's words as long as it lasts
        Settings settings;
        settings.keys["update_found"] = "9.8.7";
        for (int launch = 0; launch < 2; ++launch) {
            ui::update::Current current;
            current.version = "0.0.3";
            ui::Updater updater(settings, current);   // no hooks: net.cpp itself
            updater.StartupCheck(1700000000);
            Settle(updater);
            CheckEq(updater.TakeNotice(), launch == 0 ? "The launcher cannot check for updates: install curl or wget" : "",
                    "neither program: said once, launch " + std::to_string(launch + 1));
            Check(updater.NoTool() && updater.Offline() && updater.Visible(), "neither program: the button is greyed and says why");
        }
        hook("wget:" + self);
        Fake("wget");
        ui::update::Current current;
        current.version = "0.0.3";
        ui::Updater updater(settings, current);
        updater.StartupCheck(1700000000);
        Settle(updater);
        Check(!updater.NoTool() && !updater.Offline() && settings.keys["update_no_tool"] == "0", "wget installed: all is well again");
    }
    Fake("");
    hook("");
#ifndef _WIN32
    const bool curl = fs::exists("/usr/bin/curl"), wget = fs::exists("/usr/bin/wget");
    const net::Program program = net::NetProgram();
    CheckEq(program.path, curl ? "/usr/bin/curl" : wget ? "/usr/bin/wget" : "", "this system's own program, curl first");
#endif
}

// The system's curl, to a port nothing listens on (and, in the CI's offline runs, with networking denied): no answer,
// quickly. A system without curl answers nothing too.
void TestUnreachable() {
    net::Limits limits;
    limits.seconds = 3;
    const Uint64 start = SDL_GetTicks();
    const net::Fetched f = net::Curl({"-o",
#ifdef _WIN32
                                      "NUL",
#else
                                      "/dev/null",
#endif
                                      "-w", "%{http_code}", "https://127.0.0.1:9/"},
                                     limits);
    const Uint64 took = Since(start);
    Check(!f.ok && took < 6000, "nothing listening: no answer (" + f.why + ") in " + std::to_string(took) + " ms");
}

// process.h's working folder (the update script runs in DIR), its exit code and no console window (Windows), and
// Spawn's null input and output (open, not closed). Each program is this one (FakeCurl).
void TestProcessFolder(const fs::path& root, const std::string& self) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", self.c_str(), true);
    std::error_code ec;
    const fs::path dir = root / "work dir";
    fs::create_directories(dir, ec);
    const fs::path before = fs::current_path(ec);
    proc::Options options;
    options.argv = {self};
    options.workingDir = dir.u8string();
    Fake("pwd");
    proc::Result r = proc::Run(options);
    std::string printed = r.output;
    while (!printed.empty() && (printed.back() == '\n' || printed.back() == '\r')) printed.pop_back();
    Check(r.Ok() && fs::equivalent(fs::u8path(printed), dir, ec), "Run in its working folder: " + printed);
    Check(fs::current_path(ec) == before, "the launcher's own folder is back");
    options.workingDir = (root / "not there").u8string();
    Check(!proc::Run(options).started, "a working folder that is not there: not started");
    options.workingDir.clear();
    Fake("fail");
    r = proc::Run(options);
    Check(r.started && r.exitCode == 22, "the program's exit code: " + std::to_string(r.exitCode));
    Fake("console");
    r = proc::Run(options);
    Check(r.Ok() && r.output.rfind("no window", 0) == 0, "no console window: " + r.output);

    Fake("spawned");
    std::string err;
    const bool spawned = proc::Spawn({self}, err, dir.u8string());
    const Uint64 start = SDL_GetTicks();
    // Tried again until it opens: on Windows a file just renamed can be there a moment before it can be opened.
    std::ifstream in(dir / "spawned.txt");
    while (!in.is_open() && Since(start) < 5000) {
        SDL_Delay(10);
        in.clear();
        in.open(dir / "spawned.txt");
    }
    std::string where, out, errLine;
    std::getline(in, where);
    std::getline(in, out);
    std::getline(in, errLine);
    Check(spawned && fs::equivalent(fs::u8path(where), dir, ec) && out == "out" && errLine == "err",
          "Spawn in its working folder, its output open on the null device: " + where + " " + out + " " + errLine + err +
              (in.is_open() ? "" : " (spawned.txt could not be opened)"));
    Fake("");
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", "", true);
}

void TestVersions() {
    using namespace ui::update;
    Version v;
    Check(ParseVersion("0.0.3", v) && v.patch == 3 && !v.dev, "0.0.3");
    Check(ParseVersion("1.20.300-dev", v) && v.major == 1 && v.minor == 20 && v.patch == 300 && v.dev, "1.20.300-dev");
    for (const char* bad : {"", "0.0", "v0.0.3", "0.0.3-beta", "0..3", "a.b.c", "0.0.3 "})
        Check(!ParseVersion(bad, v), std::string("not a version: ") + bad);
    Check(Newer("0.0.4", "0.0.3"), "0.0.4 > 0.0.3");
    Check(Newer("0.0.4", "0.0.4-dev"), "0.0.4 > 0.0.4-dev");
    Check(!Newer("0.0.3", "0.0.4-dev"), "0.0.3 < 0.0.4-dev");
    Check(!Newer("0.0.4", "0.0.4"), "0.0.4 = 0.0.4");
    Check(Newer("0.10.0", "0.9.9"), "numbers, not text");
    Check(!Newer("junk", "0.0.1"), "junk is never newer");
    int step = 0, steps = 0;
    std::string words;
    Check(ParseStep("STEP 2/4 Downloading the source", step, steps, words) && step == 2 && steps == 4 &&
              words == "Downloading the source",
          "a STEP line");
    Check(!ParseStep("STEP 5/4 x", step, steps, words) && !ParseStep("step 1/2 x", step, steps, words) &&
              !ParseStep("STEP x/2 y", step, steps, words),
          "not STEP lines");
    bool ok = false;
    std::string rest;
    Check(ParseResult("RESULT ok 0.0.4", ok, rest) && ok && rest == "0.0.4", "RESULT ok");
    Check(ParseResult("RESULT fail Couldn't reach GitHub, try again later.", ok, rest) && !ok &&
              rest == "Couldn't reach GitHub, try again later.",
          "RESULT fail");
    Check(!ParseResult("RESULTS", ok, rest) && !ParseResult("a RESULT ok", ok, rest), "not RESULT lines");
}

// The Flatpak's Update button names the themepark command only to players who have it: the one install.sh --flatpak
// writes. A player who installed the .flatpak file by hand was told to type a command that is not there (the maintainer, 2027-01-01).
void TestFlatpakNotice(const fs::path& root) {
    using namespace ui::update;
    const std::string id = "io.github.ThemeParkWorldDecomp.Launcher";
    const std::string mark = "# tpw-port installer: the Flatpak's themepark command";
    const fs::path home = root / fs::u8path(u8"player \u00e9"), bin = home / ".local" / "bin";
    Check(!FindFlatpak("", home.u8string()).Found() && !FindFlatpak("", "").Found(), "no FLATPAK_ID: not a Flatpak");
    Check(!FindFlatpak("org.example.Terminal", home.u8string()).Found(), "another program's FLATPAK_ID: not our Flatpak");
    Check(FindFlatpak(id, "").Found() && !FindFlatpak(id, "").command, "a Flatpak with no home folder: no command");
    Check(!FindFlatpak(id, home.u8string()).command, "no themepark command");
    fs::create_directories(bin / "themepark");
    Check(!FindFlatpak(id, home.u8string()).command, "a folder of that name is not the command");
    fs::remove(bin / "themepark");
    std::ofstream(bin / "themepark") << "#!/bin/sh\n# tpw-port installer: the themepark command\n";
    Check(!FindFlatpak(id, home.u8string()).command, "the command of an install made by install.sh updates that one");
    std::ofstream(bin / "themepark") << "#!/bin/sh\n" << mark << "\n";
    const FlatpakCopy flatpak = FindFlatpak(id, home.u8string());
    Check(flatpak.Found() && flatpak.app == id && flatpak.command, "the command install.sh --flatpak writes");
    const ByHand typed = FlatpakByHand(flatpak), downloaded = FlatpakByHand(FindFlatpak(id, root.u8string()));
    Check(typed.notice == "To update, open a terminal and type: themepark update" && !typed.page, "with the command");
    Check(downloaded.notice == "To update, download the new Flatpak from the release page" && downloaded.page,
          "without it: the release page");
#ifdef TPW_INSTALL_SH
    std::ifstream script(TPW_INSTALL_SH);   // the line is install.sh's: changed there, it must be changed here
    std::string line;
    bool there = false;
    while (std::getline(script, line)) there = there || line.rfind("FLATPAK_MARK=\"" + mark + "\"", 0) == 0;
    Check(there, "install.sh's FLATPAK_MARK is the line looked for");
#endif
}

#if defined(__linux__) && defined(__x86_64__)
// What the launcher takes itself for, from the variables Flatpak and the AppImage's runtime set: one of the two, never both.
void TestFlatpakOrAppImage(const fs::path& root) {
    using namespace ui::update;
    const fs::path mount = root / "mount", program = mount / "usr" / "bin", file = root / "STP-TPW-Launcher.AppImage";
    fs::create_directories(program);
    std::ofstream(file) << "an AppImage\n";
    const std::vector<std::string> names = {"FLATPAK_ID", "APPIMAGE", "APPDIR"};
    std::vector<std::pair<bool, std::string>> before;
    for (const std::string& name : names) {
        const char* value = std::getenv(name.c_str());
        before.emplace_back(value != nullptr, value != nullptr ? value : "");
    }
    const auto describe = [&](const std::string& flatpak, bool image) {
        const std::vector<std::string> values = {flatpak, image ? file.u8string() : "", image ? mount.u8string() : ""};
        for (size_t n = 0; n < names.size(); ++n)
            if (values[n].empty()) SDL_unsetenv_unsafe(names[n].c_str());
            else SDL_setenv_unsafe(names[n].c_str(), values[n].c_str(), 1);
        return DescribeCurrent("0.0.3", program.u8string());
    };
    Current current = describe("", false);
    Check(!current.flatpak.Found() && !current.image.appImage, "neither: a build of one's own");
    current = describe("", true);
    Check(!current.flatpak.Found() && current.image.appImage && current.image.canUpdate, "the AppImage: no Flatpak");
    current = describe("org.example.Terminal", true);
    Check(!current.flatpak.Found() && current.image.appImage && current.image.canUpdate,
          "the AppImage started from another program's Flatpak: still the AppImage");
    current = describe(kFlatpakId, false);
    Check(current.flatpak.Found() && !current.image.appImage, "the Flatpak: no AppImage");
    current = describe(kFlatpakId, true);
    Check(current.flatpak.Found() && !current.image.appImage && !current.image.canUpdate,
          "the Flatpak with an AppImage's variables: still the Flatpak");
    for (size_t n = 0; n < names.size(); ++n)
        if (before[n].first) SDL_setenv_unsafe(names[n].c_str(), before[n].second.c_str(), 1);
        else SDL_unsetenv_unsafe(names[n].c_str());
}
#endif

void TestFindInstall(const fs::path& root) {
    using namespace ui::update;
    const fs::path dir = root / "tpw port";
    fs::create_directories(dir / "build");
    fs::create_directories(dir / "source");
    Check(!FindInstall((dir / "build").u8string()).Found(), "no channel.txt: not a script install");
    std::ofstream(dir / "channel.txt") << "dev\r\n";
#ifdef _WIN32
    std::ofstream(dir / "source" / "install.ps1") << "\n";
#else
    std::ofstream(dir / "source" / "install.sh") << "\n";
#endif
    Install install = FindInstall((dir / "build").u8string() + "/");
    Check(install.Found() && install.dir == dir.u8string() && !install.previous, "a script install: " + install.dir);
    Check(!FindInstall((dir / "source").u8string()).Found(), "only from DIR/build or DIR/build-prev");
    // The launcher of before the last switch, opened again (the maintainer, 2026-12-31: a 0.6.3 one in build-prev had the button
    // of a prebuilt download, and opened the release page).
    fs::create_directories(dir / "build-prev");
    for (const char* end : {"", "/"}) {
        install = FindInstall((dir / "build-prev").u8string() + end);
        Check(install.Found() && install.previous && install.dir == dir.u8string(), "the one in build-prev: " + install.dir);
        Check(StageCommand(install) == StageCommand(FindInstall((dir / "build").u8string())) &&
                  SwapCommand(install, 7) == SwapCommand(FindInstall((dir / "build").u8string()), 7),
              "build-prev: the same two commands as build");
    }
    Check(!FindInstall((dir / "build-next").u8string()).Found() && !FindInstall((dir / "build-prev2").u8string()).Found() &&
              !FindInstall((root / "build-prev").u8string()).Found(),
          "not build-next, not another name, not a build-prev outside an install");
    std::ofstream(dir / "channel.txt") << "nightly\n";
    Check(!FindInstall((dir / "build").u8string()).Found(), "an unknown channel");
    std::ofstream(dir / "channel.txt") << "dev\n";
    install = FindInstall((dir / "build").u8string());
    // A dev install too: Update goes to the newest release (never --dev).
    const std::vector<std::string> stage = StageCommand(install);
    const std::vector<std::string> swap = SwapCommand(install, 4242);
#ifdef _WIN32
    Check(stage.size() == 10 && stage[5] == (dir / "source" / "install.ps1").u8string() && stage[8] == "-Dir" &&
              stage.back() == dir.u8string(),
          "the stage command");
    Check(swap[8] == "-SwapAndLaunch" && swap[10] == "4242", "the swap command");
#else
    const std::vector<std::string> expected = {"/bin/sh", (dir / "source" / "install.sh").u8string(), "--update",
                                               "--stage", "--dir", dir.u8string()};
    Check(stage == expected, "the stage command");
    Check(swap.size() == 7 && swap[2] == "--swap-and-launch" && swap[3] == "--wait-pid" && swap[4] == "4242" &&
              swap[6] == dir.u8string(),
          "the swap command");
#endif
}

ui::update::Current Stable(bool script) {
    ui::update::Current current;
    current.version = "0.0.3";
    if (script) {
        current.install.dir = "/nowhere/tpw-port";
    }
    return current;
}

ui::Updater::Hooks Answering(const std::string& version, bool answered = true) {
    ui::Updater::Hooks hooks;
    hooks.questions.latestRelease = [=](const net::Limits&) {
        net::Release r;
        r.answered = answered;
        r.version = version;
        r.why = answered ? "" : "curl failed (exit code 6)";
        return r;
    };
    hooks.questions.onlinePointer = [](const net::Limits&) {   // never the real one: no internet in the tests
        net::OnlinePointer p;
        p.why = "not asked in this test";
        return p;
    };
    return hooks;
}

void TestUpdater(const fs::path& root) {
    using Phase = ui::Updater::Phase;
    const long long now = 1700000000;
    {   // the check finds a newer version and keeps it; the banner shows; the release page is What's new
        Settings settings;
        ui::Updater updater(settings, Stable(false), nullptr, Answering("0.0.4"));
        updater.StartupCheck(now);
        Settle(updater);
        Check(updater.Visible() && updater.Found() == "0.0.4" && !updater.Offline(), "found 0.0.4");
        Check(settings.keys["update_found"] == "0.0.4" && settings.keys["update_last_check"] == std::to_string(now),
              "kept in launcher.ini");
        Check(updater.WhatsNewUrl() == net::ReleasePageUrl("0.0.4"), "What's new is the release page");
        Check(!updater.UpdatesItself(), "a prebuilt launcher: Update opens the release page");
        Check(std::string(updater.ButtonText()) == "Update", "a prebuilt launcher: the button promises no relaunch");
    }
    {   // the next launch, an hour later: the banner from launcher.ini at once, and the question asked again
        Settings settings;
        settings.keys = {{"update_found", "0.0.4"}, {"update_last_check", std::to_string(now)}};
        ui::Updater updater(settings, Stable(false), nullptr, Answering("0.0.5"));
        Check(updater.Visible() && updater.Found() == "0.0.4", "the kept banner shows before any answer");
        updater.StartupCheck(now + 3600);
        Settle(updater);
        Check(updater.Visible() && updater.Found() == "0.0.5" && settings.keys["update_found"] == "0.0.5" &&
                  settings.keys["update_last_check"] == std::to_string(now + 3600),
              "asked again within the day: a release out an hour later shows");
        settings.keys["update_found"] = "0.0.3";
        ui::Updater current(settings, Stable(false), nullptr, Answering("0.0.5"));
        Check(!current.Visible(), "a found version this launcher has is not shown");
    }
    {   // offline: nothing said, nothing kept, asked again next launch
        Settings settings;
        ui::Updater updater(settings, Stable(true), nullptr, Answering("", false));
        updater.StartupCheck(now);
        Settle(updater);
        Check(!updater.Visible() && updater.Offline() && settings.keys.count("update_last_check") == 0,
              "no answer: silent, and due again");
    }
    {   // turned off: no question, no banner
        Settings settings;
        settings.keys = {{"check_updates", "0"}, {"update_found", "0.0.4"}};
        ui::Updater updater(settings, Stable(false), nullptr, Answering("0.0.4"));
        updater.StartupCheck(now);
        Check(!updater.Visible() && updater.CurrentPhase() == Phase::Idle, "off");
    }
    {   // a script install: Update asks again, runs the script, shows its steps; built: Restart starts the switch
        Settings settings;
        ui::Updater::Hooks hooks = Answering("0.0.4");
        std::vector<std::string> ran, spawned;
        int spawns = 0;
        std::string ranIn, spawnedIn;
        std::atomic<bool> release{false};
        hooks.run = [&](const proc::Options& options) {
            ran = options.argv;
            ranIn = options.workingDir;
            options.onLine("STEP 1/4 Checking this computer");
            options.onLine("Some words for people");
            options.onLine("STEP 3/4 Building the launcher (a few minutes)");
            while (!release) SDL_Delay(2);
            options.onLine("RESULT ok 0.0.4");
            proc::Result r;
            r.started = true;
            r.exitCode = 0;
            return r;
        };
        hooks.exists = [](const std::string& path) { return path.find("build-next") != std::string::npos; };
        hooks.spawn = [&](const std::vector<std::string>& argv, const std::string& dir, std::string&) {
            ++spawns;
            spawned = argv;
            spawnedIn = dir;
            return true;
        };
        ui::Updater updater(settings, Stable(true), nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        Check(std::string(updater.ButtonText()) == "Update and Relaunch", "a script install: the button's words");
        updater.Update();
        const Uint64 start = SDL_GetTicks();
        while (updater.CurrentPhase() != Phase::Staging && Since(start) < 3000) {
            SDL_Delay(2);
            updater.Poll();
        }
        SDL_Delay(20);
        Check(updater.CurrentPhase() == Phase::Staging && updater.Moving(), "staging");
        Check(updater.StepText() == "Building the launcher (a few minutes) (step 3 of 4)", "the step: " + updater.StepText());
        release = true;
        Settle(updater);
        Check(updater.CurrentPhase() == Phase::Staged && updater.StagedVersion() == "0.0.4", "staged");
#ifdef _WIN32
        const char *update = "-Update", *swap = "-SwapAndLaunch", *waitPid = "-WaitPid";
#else
        const char *update = "--update", *swap = "--swap-and-launch", *waitPid = "--wait-pid";
#endif
        Check(Has(ran, update) && ranIn == Stable(true).install.dir, "the stage command ran, in DIR: " + ranIn);
        updater.Restart();
        Check(updater.TakeQuit() && Has(spawned, swap) &&
                  After(spawned, waitPid) == std::to_string(proc::CurrentId()) && spawnedIn == Stable(true).install.dir,
              "Restart starts the switch with this process's id, in DIR, and quits");
        updater.Restart();
        Check(updater.Switching() && spawns == 1 && !updater.TakeQuit(), "one switch and one quit, whoever asks again");
    }
    {   // the switch does not start: the launcher stays open and says why
        Settings settings;
        ui::Updater::Hooks hooks = Answering("0.0.4");
        hooks.run = [](const proc::Options& options) {
            options.onLine("RESULT ok 0.0.4");
            proc::Result r;
            r.started = true;
            r.exitCode = 0;
            return r;
        };
        hooks.exists = [](const std::string&) { return true; };
        hooks.spawn = [](const std::vector<std::string>&, const std::string&, std::string& err) {
            err = "no such file";
            return false;
        };
        ui::Updater updater(settings, Stable(true), nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        updater.Update();
        Settle(updater);
        updater.Restart();
        Check(!updater.TakeQuit() && !updater.Switching() && updater.CurrentPhase() == Phase::Failed &&
                  updater.FailReason() == "Could not start the switch to the new version: no such file",
              "the switch did not start: " + updater.FailReason());
    }
    {   // the switch failed and the script opened this launcher again (switch-failed.txt): the reason once, with the
        // staged build still there, and nothing is staged or switched again before another press
        const fs::path dir = root / "reopened";
        fs::create_directories(dir / "build-next");
        const std::string why = "Couldn't move the new launcher into place.";
        for (const bool check : {true, false}) {
            const std::string how = check ? " (check on)" : " (check off)";
            std::ofstream(dir / "switch-failed.txt") << why << "\n";
            Settings settings;
            if (!check) settings.keys["check_updates"] = "0";
            int runs = 0, spawns = 0;
            ui::Updater::Hooks hooks = Answering("0.0.4");
            hooks.run = [&](const proc::Options& options) {
                ++runs;
                options.onLine("RESULT ok 0.0.4");
                proc::Result r;
                r.started = true;
                r.exitCode = 0;
                return r;
            };
            hooks.spawn = [&](const std::vector<std::string>&, const std::string&, std::string&) {
                ++spawns;
                return true;
            };
            ui::update::Current current = Stable(true);
            current.install.dir = dir.u8string();
            ui::Updater updater(settings, current, nullptr, hooks);
            Check(!fs::exists(dir / "switch-failed.txt"), "read once" + how);
            updater.StartupCheck(now);
            Settle(updater);
            Check(updater.CurrentPhase() == Phase::Failed && updater.Visible() && updater.FailReason() == why,
                  "the reopened launcher says why" + how + ": " + updater.FailReason());
            for (int i = 0; i < 100; ++i) updater.Poll();
            Check(runs == 0 && spawns == 0 && !updater.Switching() && !updater.TakeQuit() &&
                      updater.CurrentPhase() == Phase::Failed,
                  "the reopened launcher does nothing by itself" + how);
            updater.Dismiss();
            for (int i = 0; i < 100; ++i) updater.Poll();
            Check(runs == 0 && spawns == 0 && updater.CurrentPhase() == Phase::Idle, "OK: only the banner again" + how);
            ui::Updater again(settings, current, nullptr, hooks);
            again.StartupCheck(now);
            Settle(again);
            Check(again.CurrentPhase() == Phase::Idle, "the next start does not say it again" + how);
        }
        ui::update::Install own;   // not a script install: never touched
        Check(ui::update::TakeSwitchFailure(own).empty(), "no script install, no reason");
    }
    {   // the script fails: its reason, nothing changed
        Settings settings;
        ui::Updater::Hooks hooks = Answering("0.0.4");
        hooks.run = [](const proc::Options& options) {
            options.onLine("STEP 2/4 Downloading the source and the build's tools");
            options.onLine("RESULT fail Couldn't reach GitHub, try again later.");
            proc::Result r;
            r.started = true;
            r.exitCode = 1;
            return r;
        };
        ui::Updater updater(settings, Stable(true), nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        updater.Update();
        Settle(updater);
        Check(updater.CurrentPhase() == Phase::Failed && updater.FailReason() == "Couldn't reach GitHub, try again later.",
              "failed: " + updater.FailReason());
        updater.Dismiss();
        Check(updater.CurrentPhase() == Phase::Idle && updater.Visible(), "dismissed: the banner again");
    }
    {   // the script found nothing to build (this launcher is current): "Already up to date", the banner goes
        Settings settings;
        ui::Updater::Hooks hooks = Answering("0.0.4");
        hooks.run = [](const proc::Options& options) {
            options.onLine("RESULT ok 0.0.3");
            proc::Result r;
            r.started = true;
            r.exitCode = 0;
            return r;
        };
        hooks.exists = [](const std::string&) { return false; };
        ui::Updater updater(settings, Stable(true), nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        updater.Update();
        Settle(updater);
        Check(updater.TakeNotice() == "Already up to date" && !updater.Visible() && settings.keys["update_found"] == "none",
              "already current");
    }
    {   // the same from the old launcher in build-prev: build has the newest, so the relaunch only opens that one
        Settings settings;
        ui::Updater::Hooks hooks = Answering("0.0.4");
        hooks.run = [](const proc::Options& options) {
            options.onLine("RESULT ok 0.0.4");
            proc::Result r;
            r.started = true;
            r.exitCode = 0;
            return r;
        };
        hooks.exists = [](const std::string&) { return false; };
        std::vector<std::string> spawned;
        hooks.spawn = [&](const std::vector<std::string>& argv, const std::string&, std::string&) {
            spawned = argv;
            return true;
        };
        ui::update::Current old = Stable(true);
        old.install.previous = true;
        ui::Updater updater(settings, old, nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        Check(std::string(updater.ButtonText()) == "Update and Relaunch", "build-prev: the button's words");
        updater.Update();
        Settle(updater);
        Check(updater.CurrentPhase() == Phase::Staged && updater.StagedVersion() == "0.0.4" && updater.TakeNotice().empty(),
              "build-prev, build is the newest: ready to relaunch, not \"Already up to date\"");
        updater.Restart();
        Check(updater.TakeQuit() && spawned == ui::update::SwapCommand(old.install, proc::CurrentId()),
              "build-prev: the switch is started and this launcher quits");
    }
    // The old launcher in build-prev, and what DIR/build has (its install-info.txt): the release or something later is
    // opened as it is, without the script (a dev build of 0.0.5 was taken back to 0.0.4); an older or unreadable one, or
    // a new build waiting in build-next, goes through the script as before.
    struct OldCopyCase {
        const char* what;
        const char* info;    // DIR/build/install-info.txt, nullptr for none
        bool launcher;       // DIR/build has the launcher
        bool waiting;        // DIR/build-next has one
        bool script;         // the script is to run
        const char* version; // of the relaunch
    };
    int number = 0;
    for (const OldCopyCase& c : {OldCopyCase{"build has a later dev build", "version=0.0.5-dev\r\nchannel=dev\r\n", true, false, false, "0.0.5-dev"},
                                 OldCopyCase{"build has the release", "commit=1\nversion=0.0.4\nchannel=stable\n", true, false, false, "0.0.4"},
                                 OldCopyCase{"build has the release's own dev build", "version=0.0.4-dev\n", true, false, true, "0.0.4"},
                                 OldCopyCase{"build is older", "version=0.0.3\n", true, false, true, "0.0.4"},
                                 OldCopyCase{"build's version is not one", "version=soon\n", true, false, true, "0.0.4"},
                                 OldCopyCase{"build says no version", "channel=stable\n", true, false, true, "0.0.4"},
                                 OldCopyCase{"build has no install-info.txt", nullptr, true, false, true, "0.0.4"},
                                 OldCopyCase{"build has no launcher", "version=0.0.4\n", false, false, true, "0.0.4"},
                                 OldCopyCase{"a new build is waiting", "version=0.0.4\n", true, true, true, "0.0.4"}}) {
#ifdef _WIN32
        const char* program = "tpw_launcher.exe";
#else
        const char* program = "tpw_launcher";
#endif
        const std::string what = std::string("build-prev, ") + c.what;
        const fs::path dir = root / ("old copy's " + std::to_string(++number));
        for (const char* folder : {"build", "build-prev", "source"}) fs::create_directories(dir / folder);
        if (c.launcher) std::ofstream(dir / "build" / program) << "x";
        if (c.info != nullptr) std::ofstream(dir / "build" / "install-info.txt", std::ios::binary) << c.info;
        if (c.waiting) {
            fs::create_directories(dir / "build-next");
            std::ofstream(dir / "build-next" / program) << "x";
        }
        std::ofstream(dir / "channel.txt") << "dev\n";
        std::ofstream(dir / "source" / "install.sh") << "\n";
        std::ofstream(dir / "source" / "install.ps1") << "\n";
        Settings settings;
        ui::Updater::Hooks hooks = Answering("0.0.4");
        bool ran = false;
        hooks.run = [&](const proc::Options& options) {
            ran = true;
            options.onLine("RESULT ok 0.0.4");
            proc::Result r;
            r.started = true;
            r.exitCode = 0;
            return r;
        };
        std::vector<std::string> spawned;
        hooks.spawn = [&](const std::vector<std::string>& argv, const std::string&, std::string&) {
            spawned = argv;
            return true;
        };
        ui::update::Current old = Stable(false);
        old.install = ui::update::FindInstall((dir / "build-prev").u8string());
        Check(old.install.Found() && old.install.previous, what + ": found");
        ui::Updater updater(settings, old, nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        updater.Update();
        Settle(updater);
        Check(ran == c.script, what + (c.script ? ": the script runs" : ": nothing is fetched or built"));
        Check(updater.CurrentPhase() == Phase::Staged && updater.StagedVersion() == c.version,
              what + ": ready to relaunch into " + c.version + ", not " + updater.StagedVersion());
        updater.Restart();
        Check(updater.TakeQuit() && spawned == ui::update::SwapCommand(old.install, proc::CurrentId()), what + ": the switch starts");
        // The launcher in build itself never takes this way: its own version is what the answer is held against.
        ran = false;
        ui::update::Current now2 = old;
        now2.install = ui::update::FindInstall((dir / "build").u8string());
        ui::Updater current(settings, now2, nullptr, hooks);
        current.StartupCheck(now);
        Settle(current);
        current.Update();
        Settle(current);
        Check(ran, what + ": from build, the script runs");
    }
    {   // Update while offline: the question first, no script
        Settings settings;
        settings.keys = {{"update_found", "0.0.4"}, {"update_last_check", std::to_string(now)}};
        ui::Updater::Hooks hooks = Answering("", false);
        bool ran = false;
        hooks.run = [&](const proc::Options&) {
            ran = true;
            return proc::Result();
        };
        ui::Updater updater(settings, Stable(true), nullptr, hooks);
        updater.Update();
        Settle(updater);
        Check(!ran && updater.Offline() && updater.Visible(), "offline: Update greys out, the script never runs");
    }
    {   // a dev build hears only of releases: a newer one than itself, and 0.0.4 over 0.0.4-dev
        Settings settings;
        ui::update::Current current = Stable(true);
        current.version = "0.0.4-dev";
        ui::Updater ahead(settings, current, nullptr, Answering("0.0.3"));
        ahead.StartupCheck(now);
        Settle(ahead);
        Check(!ahead.Visible() && settings.keys["update_found"] == "none", "0.0.4-dev, 0.0.3 out: nothing");
        Settings later;
        ui::Updater released(later, current, nullptr, Answering("0.0.4"));
        released.StartupCheck(now);
        Settle(released);
        Check(released.Visible() && released.Found() == "0.0.4" &&
                  released.WhatsNewUrl() == net::ReleasePageUrl("0.0.4"),
              "0.0.4-dev, 0.0.4 out: offered");
        Settings old;
        old.keys = {{"update_found", "0123456789abcdef0123456789abcdef01234567"},
                    {"update_last_check", std::to_string(now)}};
        ui::Updater commit(old, current, nullptr, Answering("0.0.3"));
        commit.StartupCheck(now);
        Check(!commit.Visible(), "a commit kept from the old dev check: no banner");
    }
    {   // closing the launcher during a check does not wait for curl
        Settings settings;
        ui::Updater::Hooks hooks = Answering("");
        hooks.questions.latestRelease = [](const net::Limits& limits) {
            while (!limits.cancel->load()) SDL_Delay(5);
            return net::Release();
        };
        const Uint64 start = SDL_GetTicks();
        {
            ui::Updater updater(settings, Stable(false), nullptr, hooks);
            updater.StartupCheck(now);
            SDL_Delay(50);
        }
        Check(Since(start) < 1000, "the updater goes at once with a check under way");
    }
}

// The scripts the updater starts never get a source set in the launcher's own environment, unless this is a build for the
// tests; the installer's other settings stay.
void TestSourceSettings() {
    SDL_Environment* env = SDL_GetEnvironment();
    const char* dropped[] = {"TPW_INSTALL_REPO", "TPW_INSTALL_STUB", "TPW_INSTALL_STUB_VERSION"};
    for (const char* name : dropped) SDL_SetEnvironmentVariable(env, name, "http://127.0.0.1:1/other", true);
    SDL_SetEnvironmentVariable(env, "TPW_INSTALL_APPS", "scratch", true);
    Settings settings;
    {
        ui::Updater updater(settings, Stable(true), nullptr, Answering(""));
        for (const char* name : dropped)
            Check((SDL_GetEnvironmentVariable(env, name) != nullptr) == (TPW_LAUNCHER_HAS_TEST_HOOKS != 0),
                  std::string("the scripts are not given ") + name + " (kept only in a build with the test hooks)");
    }
    const char* apps = SDL_GetEnvironmentVariable(env, "TPW_INSTALL_APPS");
    Check(apps != nullptr && std::string(apps) == "scratch", "the scripts still get TPW_INSTALL_APPS");
    for (const char* name : dropped) SDL_UnsetEnvironmentVariable(env, name);
    SDL_UnsetEnvironmentVariable(env, "TPW_INSTALL_APPS");
}

// tpw-port's online.txt (net.h ParseOnlinePointer, ValidHost): the whole file or nothing.
void TestOnlinePointerParse() {
    using net::ParseOnlinePointer;
    net::OnlinePointer p = ParseOnlinePointer("# the online server\n\nserver=164.92.124.157\n");
    Check(p.ok && p.server == "164.92.124.157", "a good file: " + p.why);
    p = ParseOnlinePointer("server=tpw.example.org");
    Check(p.ok && p.server == "tpw.example.org", "a DNS name, no newline at the end: " + p.why);
    p = ParseOnlinePointer("# comment\r\nserver=2001:db8::7\r\n\r\n   \n# end\n");
    Check(p.ok && p.server == "2001:db8::7", "an IPv6 address, Windows line ends, a blank line of spaces: " + p.why);
    p = ParseOnlinePointer("server=localhost  \n");
    Check(p.ok && p.server == "localhost", "trailing spaces are dropped: " + p.why);
    const std::pair<const char*, const char*> refused[] = {
        {"", "no server line"},
        {"# only a comment\n", "no server line"},
        {"server=1.2.3.4\nserver=1.2.3.5\n", "more than one server line"},
        {"server=1.2.3.4\nserver=1.2.3.4\n", "more than one server line"},
        {"server=http://1.2.3.4\n", "a scheme"},
        {"server=https://tpw.example.org/\n", "a scheme"},
        {"server=1.2.3.4:7598\n", "a port"},
        {"server=tpw.example.org:21\n", "a port"},
        {"server=[2001:db8::7]:7598\n", "brackets"},
        {"server=tpw.example.org/online\n", "a path"},
        {"server=\n", "no host"},
        {"server= 1.2.3.4\n", "not a host name"},
        {"server=1.2.3.256\n", "not a host name"},
        {"server=1.2.3\n", "not a host name"},
        {"server=-tpw.example.org\n", "not a host name"},
        {"server=tpw_example.org\n", "not a host name"},
        {"server=fe80::1%en0\n", "not an IPv6 address"},
        {"server=1:2:3:4:5:6:7:8:9\n", "not an IPv6 address"},
        {"Server=1.2.3.4\n", "not a comment or server=HOST"},
        {" server=1.2.3.4\n", "not a comment or server=HOST"},
        {"server = 1.2.3.4\n", "not a comment or server=HOST"},
        {"<html><body>Sign in to the hotel's wifi</body></html>", "not a comment or server=HOST"},
        {"404: Not Found", "not a comment or server=HOST"},
        {"server=1.2.3.4\n# caf\xc3\xa9\n", "not printable ASCII"},
        {"\xef\xbb\xbfserver=1.2.3.4\n", "not printable ASCII"},
    };
    for (const auto& [body, why] : refused) {
        p = ParseOnlinePointer(body);
        Check(!p.ok && p.server.empty() && p.why.find(why) != std::string::npos,
              std::string("refused whole: \"") + body + "\" (" + why + "): " + p.why);
    }
    // 4 KiB at most, comments or not.
    std::string big = "server=1.2.3.4\n";
    while (big.size() <= net::kOnlinePointerMax) big += "# padding padding padding padding padding\n";
    p = ParseOnlinePointer(big);
    Check(!p.ok && p.why.find("longer than 4096") != std::string::npos, "too long: " + p.why);
    big.resize(net::kOnlinePointerMax);
    big.back() = '\n';
    p = ParseOnlinePointer(big);
    Check(p.ok, "exactly 4096 bytes is taken: " + p.why);
    // A host of 253 characters is one, 254 is not.
    std::string name;
    while (name.size() < 253) name += name.empty() ? "a" : ".a";
    Check(name.size() == 253 && net::ValidHost(name), "a 253-character name");
    Check(!net::ValidHost(name + "a"), "a 254-character name");
    std::string label(63, 'b'), why;
    Check(net::ValidHost(label + ".org") && !net::ValidHost(label + "b.org", &why), "labels of 63 characters at most");
    for (const char* ok : {"::1", "::", "2001:db8:0:0:0:0:0:7", "::ffff:192.0.2.1", "0.0.0.0", "a-b.c", "xn--bcher-kva.example"})
        Check(net::ValidHost(ok, &why), std::string("a host: ") + ok + " " + why);
    for (const char* bad : {"1.2.3.04", "a..b", "a.", ".a", "1:2", "1:::2", "2001:db8::7::8", "12345::", "1.2.3.4.5"})
        Check(!net::ValidHost(bad), std::string("not a host: ") + bad);
#ifdef TPW_ONLINE_TXT
    // The file to publish in tpw-port (devtools/split/online.txt).
    std::ifstream in(TPW_ONLINE_TXT, std::ios::binary);
    const std::string published((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    p = ParseOnlinePointer(published);
    Check(!published.empty() && p.ok && p.server == net::kOnlineServerBuiltIn,
          "the file to publish names the built-in address: " + p.why);
#endif
}

// The address through curl: its options (the size cap, no redirect, an error page is a failure), and junk refused.
void TestOnlinePointerFetch(const std::string& self) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", self.c_str(), true);
    Fake("pointer");
    net::OnlinePointer p = net::OnlineServerPointer();
    Check(p.ok && p.server == "192.0.2.7", "the address through curl: " + p.why);
    Fake("pointer-junk");
    p = net::OnlineServerPointer();
    Check(!p.ok && p.why.find("a scheme") != std::string::npos, "junk through curl: " + p.why);
    Fake("fail");
    p = net::OnlineServerPointer();
    Check(!p.ok && p.why.find("exit code 22") != std::string::npos, "a 404 (curl -f): " + p.why);
    Fake("flood");
    p = net::OnlineServerPointer();
    Check(!p.ok, "a flood: " + p.why);
    Fake("pointer-args");
    p = net::OnlineServerPointer();
    Check(p.ok && p.server == "192.0.2.9", "tpw-port's main branch, https, no redirect, an error page fails, 4 KiB: " +
                                               p.why);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_FAKE", "", true);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_CURL", "", true);
}

// The Updater keeps a good address in launcher.ini (online_server_found, never the player's online_server), asks only
// after GitHub answered, and a refused file leaves the kept one; the game's order of the four.
void TestOnlineServer() {
    const long long now = 1700000000;
    auto pointing = [](const std::string& server, int* asked = nullptr) {
        ui::Updater::Hooks hooks = Answering("");
        hooks.questions.onlinePointer = [server, asked](const net::Limits&) {
            if (asked != nullptr) ++*asked;
            return net::ParseOnlinePointer(server.empty() ? std::string("junk") : "server=" + server + "\n");
        };
        return hooks;
    };
    {
        Settings settings;
        settings.keys["online_server"] = "my.own.server";
        ui::Updater updater(settings, Stable(false), nullptr, pointing("192.0.2.7"));
        updater.StartupCheck(now);
        Settle(updater);
        CheckEq(settings.keys["online_server_found"], "192.0.2.7", "the address is kept");
        CheckEq(settings.keys["online_server"], "my.own.server", "the player's own is left alone");
        CheckEq(ui::AutomaticOnlineServer(settings), "192.0.2.7", "the automatic server is the found one");
        ui::Updater refused(settings, Stable(false), nullptr, pointing(""));
        refused.StartupCheck(now);
        Settle(refused);
        CheckEq(settings.keys["online_server_found"], "192.0.2.7", "a refused file leaves the kept address");
    }
    {   // offline: not asked
        Settings settings;
        int asked = 0;
        ui::Updater::Hooks hooks = pointing("192.0.2.7", &asked);
        hooks.questions.latestRelease = [](const net::Limits&) { return net::Release(); };
        ui::Updater updater(settings, Stable(false), nullptr, hooks);
        updater.StartupCheck(now);
        Settle(updater);
        Check(asked == 0 && settings.keys.count("online_server_found") == 0, "no answer from GitHub: the file is not asked");
        CheckEq(ui::AutomaticOnlineServer(settings), net::kOnlineServerBuiltIn, "nothing found: the built-in address");
    }
    {   // Check for updates off: nothing asked at all
        Settings settings;
        settings.keys["check_updates"] = "0";
        int asked = 0;
        ui::Updater updater(settings, Stable(false), nullptr, pointing("192.0.2.7", &asked));
        updater.StartupCheck(now);
        Settle(updater);
        Check(asked == 0 && settings.keys.count("online_server_found") == 0, "updates off: the file is not asked");
    }
    {   // the Update button's question does not ask it
        Settings settings;
        int asked = 0;
        ui::Updater::Hooks hooks = pointing("192.0.2.7", &asked);
        ui::Updater updater(settings, Stable(true), nullptr, hooks);
        updater.Update();
        Settle(updater);
        Check(asked == 0, "Update pressed: the file is not asked again");
    }
    using From = ui::OnlineServerChoice::From;
    ui::OnlineServerChoice c = ui::ChooseOnlineServer("opt.example", "set.example", "192.0.2.7");
    Check(c.host == "opt.example" && c.from == From::Option && c.Named(), "the option first");
    c = ui::ChooseOnlineServer("", "set.example", "192.0.2.7");
    Check(c.host == "set.example" && c.from == From::Setting && c.Named(), "then the player's setting");
    c = ui::ChooseOnlineServer("", "", "192.0.2.7");
    Check(c.host == "192.0.2.7" && c.from == From::Found && !c.Named(), "then the found address");
    c = ui::ChooseOnlineServer("", "", "");
    Check(c.host == net::kOnlineServerBuiltIn && c.from == From::BuiltIn && !c.Named(), "then the built-in one");
    c = ui::ChooseOnlineServer("http://x", "set.example:21", "nonsense value");
    Check(c.from == From::BuiltIn && c.skipped.size() == 3, "values that are not hosts are passed over, each said");
    // These lines go in the log, which players send in public: which setting it was and why, never what the player put in it.
    for (const std::string& line : c.skipped)
        Check(line.find("http://x") == std::string::npos && line.find("set.example") == std::string::npos,
              "a value passed over is not in its line: " + line);
    Check(std::string(c.Describe()) == "the built-in address", "described for the log");
}

}  // namespace

int main(int argc, char** argv) {
    if (const char* mode = SDL_getenv("TPW_NET_FAKE"); mode != nullptr && *mode != '\0' &&
                                                     SDL_getenv("TPW_NET_CURL") != nullptr)
        return FakeCurl(mode, argc, argv);
    const std::string self = fs::absolute(fs::u8path(argv[0])).u8string();

    TestParsers();
    TestParseWget();
    TestVersions();
    TestFakeCurl(self);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "TPW_NET_FAKE", "", true);
    TestUnreachable();
    TestSourceSettings();
    TestOnlinePointerParse();
    TestOnlinePointerFetch(self);
    TestOnlineServer();

    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) /
                          ("tpw-update-tests-" + std::to_string(static_cast<long long>(std::time(nullptr))) + "-" +
                           std::to_string(proc::CurrentId()));
    fs::create_directories(root, ec);
    TestWgetAndDownloads(root, self);
    TestUpdater(root);
    TestFindInstall(root);
    TestFlatpakNotice(root);
#if defined(__linux__) && defined(__x86_64__)
    TestFlatpakOrAppImage(root);
#endif
    TestProcessFolder(root, self);
    fs::remove_all(root, ec);

    std::printf("%d of %d update checks passed\n", gChecks - gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
