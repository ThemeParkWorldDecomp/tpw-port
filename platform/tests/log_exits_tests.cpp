// log_exits_tests.cpp: everything that leaves the player's computer in a log, with a made-up player planted. The test makes up
// a player from random letters no log has (the account's name, the computer's name, an online account, an e-mail, a password, a
// token, a park, a server), plants them in the environment and in a home folder made for it, lets the port find out for itself
// who the player is, as a launch does, and then drives each way text gets out: the log file's header, every line writer, what
// goes to stderr, a crash's frames, what Windows captures of the printed output, the errors of the system and of SDL, the online
// code, an old log written before the anonymizer had its rules, the old one-file-per-run logs, and Export logs. In the end every
// byte that was written is searched: in any case, as UTF-16, percent-encoded, escaped, and for any five letters in a row of a
// name, so that a part of one is found too.
//
// log_exits_tests [seed]: the seed it prints makes the same names again.
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <process.h>
// <windows.h> and the game's headers define the same names (host_win.h): the one call is declared here.
extern "C" __declspec(dllimport) unsigned long __stdcall GetShortPathNameW(const wchar_t*, wchar_t*, unsigned long);
#define TPW_FD(name) _##name
#else
#include <pwd.h>
#include <unistd.h>
#define TPW_FD(name) name
#endif

#include <SDL3/SDL.h>

#include "device_name.h"
#include "host_win.h"
#include "log_export.h"
#include "log_file.h"
#include "platform.h"
#include "platform/interfacelib.h"
#include "platform/online_boss.h"
#include "platform/online_signup.h"
#include "platform/samsutils.h"

namespace fs = std::filesystem;
namespace boss = tpw::online::boss;
namespace signup = tpw::online::signup;

namespace {

int gFailures = 0;
int gChecks = 0;
std::string gFailed;   // printed at the end, once stderr is the terminal's again

void Check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) {
        ++gFailures;
        gFailed += "FAILED: " + what + "\n";
    }
}

std::string Slurp(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void Put(const fs::path& file, const std::string& text) { std::ofstream(file, std::ios::binary) << text; }

void SetVariable(const char* name, const std::string& value) {
#ifdef _WIN32
    _wputenv_s(fs::u8path(name).wstring().c_str(), fs::u8path(value).wstring().c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

std::string Lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return text;
}

int Hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

// ---- The search -------------------------------------------------------------------------------------------------------------

// `bytes` read in each way a name can be written in: as it is, UTF-16 (its NUL bytes left out), %5A, \u005A and \x5A.
std::vector<std::string> Readings(const std::string& bytes) {
    const std::string text = Lower(bytes);
    std::string narrow, percent, escaped;
    for (char c : text)
        if (c != '\0') narrow += c;
    for (size_t k = 0; k < narrow.size(); ++k) {
        if (narrow[k] == '%' && k + 2 < narrow.size() && Hex(narrow[k + 1]) >= 0 && Hex(narrow[k + 2]) >= 0) {
            percent += static_cast<char>(Hex(narrow[k + 1]) * 16 + Hex(narrow[k + 2]));
            k += 2;
        } else {
            percent += narrow[k];
        }
    }
    for (size_t k = 0; k < narrow.size(); ++k) {
        const size_t skip = narrow.compare(k, 4, "\\u00") == 0 ? 4 : narrow.compare(k, 2, "\\x") == 0 ? 2 : 0;
        if (skip != 0 && k + skip + 1 < narrow.size() && Hex(narrow[k + skip]) >= 0 && Hex(narrow[k + skip + 1]) >= 0) {
            escaped += static_cast<char>(Hex(narrow[k + skip]) * 16 + Hex(narrow[k + skip + 1]));
            k += skip + 1;
        } else {
            escaped += narrow[k];
        }
    }
    return {text, narrow, percent, escaped};
}

struct Secret {
    std::string kind;   // what a failure says: never the text itself
    std::string text;
};

// What of `secrets` is in `bytes`: the kinds, comma-separated ("" when nothing is).
std::string Found(const std::string& bytes, const std::vector<Secret>& secrets) {
    const std::vector<std::string> readings = Readings(bytes);
    std::string found;
    for (const Secret& secret : secrets) {
        const std::string text = Lower(secret.text);
        bool here = false;
        for (size_t at = 0; at + 5 <= text.size() && !here; ++at) {
            const std::string part = text.substr(at, 5);
            if (part.find_first_not_of("qxzjvkw") != std::string::npos) continue;   // "example", a space: not the player's
            for (const std::string& reading : readings) here = here || reading.find(part) != std::string::npos;
        }
        if (here) found += (found.empty() ? "" : ", ") + secret.kind;
    }
    return found;
}

// ---- The player ------------------------------------------------------------------------------------------------------------

struct Player {
    std::string user, host, disk, account, password, emailName, token, park, server, friendName, screen;
    std::vector<Secret> secrets;
};

Player MakeUp(uint32_t seed) {
    std::mt19937 random(seed);
    const auto word = [&](size_t letters, bool capital) {
        std::string text;
        for (size_t k = 0; k < letters; ++k) text += "qxzjvkw"[random() % 7];
        if (capital) text[0] = static_cast<char>(text[0] - 32);
        return text;
    };
    Player p;
    p.user = word(6, true) + " " + word(8, true);   // a name with a space: Windows and a Linux desktop allow it
    p.host = word(10, true);
    p.disk = word(7, true);
    p.account = word(9, true);
    p.password = word(12, false);
    p.emailName = word(8, false);
    p.token = "ghp_" + word(36, false);
    p.park = word(8, true) + " " + word(6, true);
    p.server = word(9, false) + ".example";
    p.friendName = word(9, true);
    p.screen = word(7, true);
    p.secrets = {{"the account's name", p.user},      {"the computer's name", p.host},      {"the drive's name", p.disk},
                 {"the online account", p.account},   {"the password", p.password},         {"the e-mail address", p.emailName},
                 {"the token", p.token},              {"the park's name", p.park},          {"the player's own server", p.server},
                 {"the screen's name", p.screen}};
    return p;
}

// The search itself, and the writers without the anonymizer: a name written plainly has to be found, in each spelling.
void TestSearch(const Player& p) {
    const std::vector<Secret> one = {{"it", p.account}};
    const auto each = [&](auto spell) {
        std::string text = "a line with ";
        for (char c : p.account) text += spell(c);
        return text + " in it";
    };
    char piece[16];
    Check(Found(each([](char c) { return std::string(1, c); }), one) == "it", "the search: as it is");
    Check(Found(Lower(p.account), one) == "it", "the search: in small letters");
    Check(Found(each([](char c) { return std::string{c, '\0'}; }), one) == "it", "the search: UTF-16, low byte first");
    Check(Found(each([](char c) { return std::string{'\0', c}; }), one) == "it", "the search: UTF-16, high byte first");
    Check(Found(each([&](char c) { std::snprintf(piece, sizeof piece, "%%%02X", c); return std::string(piece); }), one) == "it",
          "the search: percent-encoded");
    Check(Found(each([&](char c) { std::snprintf(piece, sizeof piece, "\\u%04x", c); return std::string(piece); }), one) == "it",
          "the search: escaped");
    Check(Found("x" + p.account.substr(0, 5) + "~1", one) == "it", "the search: the start of a name");
    Check(Found("a line with <account> in it", one).empty(), "the search: a clean line");
}

// ---- Fakes ----------------------------------------------------------------------------------------------------------------

// A connection that cannot be made, or is closed at once.
class NoServer : public boss::Transport {
public:
    explicit NoServer(bool opens) : opens_(opens) {}
    bool Open(const std::string&, uint16_t, const std::atomic<bool>&) override { return opens_; }
    int Wait(bool wantWrite, int milliseconds) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(milliseconds, 2)));
        return wantWrite ? 3 : 1;
    }
    long Send(const uint8_t*, size_t size) override { return static_cast<long>(size); }
    long Receive(uint8_t*, size_t) override { return 0; }
    void Close() override {}
    std::string Failure() const override { return "the connection was refused"; }

private:
    bool opens_;
};

int gOnlineAnswers = 0;
void OnlineAnswer(int32_t, int32_t, void*, void*) { ++gOnlineAnswers; }

template <class Done> bool WaitFor(Done done) {
    for (int k = 0; k < 2000 && !done(); ++k) {
        boss::Pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return done();
}

#ifndef _WIN32
// What backtrace_symbols_fd writes: each frame on a line, with its library's full path.
std::string gFrameFolder;
void Frames(void* const* frames, int count, int fd) {
    for (int k = 0; k < count; ++k) {
        char line[1024];
        const int length = std::snprintf(line, sizeof line, "%d   libmod.dylib   %p %s/mods/libmod.dylib + %d\n", k, frames[k],
                                         gFrameFolder.c_str(), k * 16);
        if (write(fd, line, static_cast<size_t>(length)) < 0) return;
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
    // The computer's real player, before the made-up one is planted: the log must not name them either. Never printed.
#ifdef _WIN32
    const wchar_t* realProfile = _wgetenv(L"USERPROFILE");
    const std::string realHome = realProfile != nullptr ? fs::path(realProfile).u8string() : std::string();
#else
    const passwd* entry = getpwuid(getuid());
    const std::string realHome = entry != nullptr && entry->pw_dir != nullptr ? entry->pw_dir : "";
#endif
    const uint32_t seed = argc > 1 ? static_cast<uint32_t>(std::strtoul(argv[1], nullptr, 10)) : std::random_device{}();
    std::printf("log_exits: seed %u\n", static_cast<unsigned>(seed));
    std::fflush(stdout);
    const Player p = MakeUp(seed);
    TestSearch(p);

    std::error_code ec;
#ifdef _WIN32
    const long process = static_cast<long>(_getpid());
    const char slash = '\\';
#else
    const long process = static_cast<long>(getpid());
    const char slash = '/';
#endif
    const fs::path root = fs::temp_directory_path() / ("tpw-log-exits-" + std::to_string(process));
    fs::remove_all(root, ec);
    const fs::path home = root / "Users" / p.user;
    const fs::path data = home / "App Data" / "STP-TPW Launcher";
    const fs::path downloads = home / "Downloads";
    fs::create_directories(data / "logs", ec);
    fs::create_directories(downloads, ec);
    fs::create_directories(home / "AppData" / "Local" / "Temp", ec);
    const std::string homeText = home.u8string();

    // Planted where each system says who the player is.
    for (const char* variable : {"HOME", "USERPROFILE"}) SetVariable(variable, homeText);
    for (const char* variable : {"USER", "LOGNAME", "USERNAME"}) SetVariable(variable, p.user);
    for (const char* variable : {"HOSTNAME", "COMPUTERNAME", "USERDOMAIN"}) SetVariable(variable, p.host);
#ifdef _WIN32
    SetVariable("HOMEDRIVE", homeText.substr(0, 2));
    SetVariable("HOMEPATH", homeText.substr(2));
    SetVariable("APPDATA", (home / "AppData" / "Roaming").u8string());
    SetVariable("LOCALAPPDATA", (home / "AppData" / "Local").u8string());
    SetVariable("TEMP", (home / "AppData" / "Local" / "Temp").u8string());
    SetVariable("TMP", (home / "AppData" / "Local" / "Temp").u8string());
#endif
    SetVariable("GITHUB_TOKEN", p.token);

    // The lines a launcher may write, with the player in every one: sent through each writer below.
    std::string doubled, percent, url = "file://", wide;
    for (char c : homeText) {
        doubled += c == '\\' ? "\\\\" : std::string(1, c);
        percent += c == ' ' ? "%20" : c == '\\' ? "%5C" : std::string(1, c);
        url += c == ' ' ? "%20" : c == '\\' ? "/" : std::string(1, c);
        wide += c;
        wide += '\0';
    }
    const std::string upper = [&] {
        std::string text = homeText;
        for (char& c : text)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        return text;
    }();
    std::vector<std::string> lines = {
        "import: reading " + homeText + slash + "Desktop" + slash + "disc.iso",
        "import: reading \"" + homeText + "\"",
        "cannot open '" + homeText + slash + "a b.txt': No such file or directory",
        "json: {\"folder\": \"" + doubled + "\"}",
        "url: " + url + "/disc.iso and " + percent,
        "wide: \\\\?\\" + homeText,
        "in capitals: " + upper,
        "in small letters: " + Lower(homeText) + slash + "x",
        "user: " + p.user + ", computer: " + p.host + ", " + p.host + ".local",
        "ssh " + p.host + ": " + Lower(p.host),
        "mail: " + p.emailName + "@example.com and <" + p.emailName + "@mail.example.com>",
        "GITHUB_TOKEN=" + p.token + " token: " + p.token + " (" + p.token + ")",
        "Authorization: Bearer " + p.password,
        // In two pieces: devtools/check_offline.py takes a whole web address in a string for network code.
        "password=" + p.password + " https:" "//" + p.emailName + ":" + p.password + "@example.com/x",
        "/Volumes/" + p.disk + "/tpw/disc.iso is not a disc",
        "/media/someone/" + p.disk + "/disc.iso, /run/media/someone/" + p.disk + "/disc.iso",
        "/Users/" + p.friendName + "/x /home/" + p.friendName + "/x C:\\Users\\" + p.friendName + "\\x C:/Users/" + p.friendName,
        "/mnt/c/Users/" + p.friendName + "/x \\\\" + p.friendName + "\\share\\x",
        "display: " + tpw::DeviceNameForLog((p.screen + "'s TV").c_str()),
    };
#ifdef _WIN32
    // Its short name, where the drive makes them (PROGRA~1): only Windows can say what it is.
    {
        wchar_t shorter[1024];
        const unsigned long size = GetShortPathNameW(home.wstring().c_str(), shorter, 1024);
        const std::string text = size > 0 && size < 1024 ? fs::path(shorter).u8string() : homeText;
        std::printf("log_exits: the home folder %s a short name here\n", text != homeText ? "has" : "does not have");
        std::fflush(stdout);
        lines.push_back("short: " + text + "\\disc.iso, " + fs::path(text).filename().u8string());
    }
#endif
    std::vector<Secret> secrets = p.secrets;
    secrets.push_back({"another account's name", p.friendName});
    // Each line holds something to find, or it would prove nothing (but the screen's: device_name.h has its name out already).
    for (size_t k = 0; k < lines.size(); ++k)
        if (lines[k].rfind("display", 0) != 0) Check(!Found(lines[k], secrets).empty(), "line " + std::to_string(k) + " has a name in it");

    // A log a launcher before the anonymizer's rules wrote, and the logs of the ones before that, one a run.
    std::string old = "==== run 7 | 2026-10-28 14:03:22 -03:00 | STP/TPW Launcher v0.4.0 | macOS | process 1 ====\n";
    for (const std::string& line : lines) old += line + "\n";
    Put(data / "logs" / tpw::kLogFileName, old + "exit: code 0 [run 7]\n");
    Put(data / "logs" / "launcher-20261025-101112.log", old);
    Put(data / "launcher.log", old);
    Check(!Found(Slurp(data / "logs" / tpw::kLogFileName), secrets).empty(), "the old log names the player before the launch");

    // stderr goes to a file from here on.
    const fs::path printed = root / "printed.txt";
    std::fflush(stderr);
    const int savedError = TPW_FD(dup)(TPW_FD(fileno)(stderr));
    std::FILE* capture = std::fopen(printed.string().c_str(), "wb");
    Check(capture != nullptr && savedError >= 0, "stderr can be captured");
    if (capture == nullptr) return 1;
    TPW_FD(dup2)(TPW_FD(fileno)(capture), TPW_FD(fileno)(stderr));
    std::fclose(capture);

    // The launch: who the player is, as the port finds it, then the log file with its header. The command line is the one a
    // default install starts the game with (a data folder with a space in it), and what a tester may add.
    tpw::config().logToStderr = true;
    tpw::EnsureScrubIdentity();
    const std::string exe = (data / "versions" / "current" / "tpw_launcher").u8string(), dataText = data.u8string();
    const std::string typed = p.password + "@3", screen = p.screen + "'s iPad";
    const char* args[] = {exe.c_str(), "--data",   dataText.c_str(), "--from-launcher-not", "--type",
                          typed.c_str(), "--online-server", p.server.c_str(), "--display", screen.c_str(), "--play", "us"};
    std::string err;
    Check(tpw::OpenLogFile(data / "logs", "STP/TPW Launcher v0.0.0 (build: test)", static_cast<int>(std::size(args)), args, err),
          "the log file opens");
    Check(!fs::exists(data / "launcher.log") && !fs::exists(data / "logs" / "launcher-20261025-101112.log"), "the old logs are folded in");

    // Every line writer.
    SamsUtilities::ULogManager manager;
    for (const std::string& line : lines) {
        tpw::Log("%s", line.c_str());
        tpw::LogLine("launcher: ", line.c_str());
        tpw::LogRaw(line.c_str());
        tpw::LogRawF("%s\n", line.c_str());
        tpw::LogFileF("%s", line.c_str());
        tpw::LogToFile(line.substr(0, line.size() / 2).c_str(), line.substr(line.size() / 2).c_str());   // cut in the middle of anything
        tpw::PrintLine("launcher: ", line.c_str());
        SamsUtilities::UDebug("%s", line.c_str());
        manager.SetContext("module", homeText.c_str(), 12, 0);
        manager.Log("%s", line.c_str());
        std::string pascal(1, static_cast<char>(std::min<size_t>(line.size(), 255)));
        pascal += line.substr(0, 255);
        DebugStr(reinterpret_cast<const unsigned char*>(pascal.c_str()));
        tpw::LogRaw(std::string(line.size() % 7 * 700, '.').append(" ").append(line).c_str());   // over the writers' buffers
    }
    // UTF-16, as a Windows program may print it: the home folder alone, and more of it than the writer takes in one piece.
    tpw::WriteScrubbed(tpw::LogFileDescriptor(), wide.data(), wide.size());
    tpw::WriteScrubbed(tpw::LogFileDescriptor(), "\n", 1);
    std::string wideText;
    for (int round = 0; round < 3; ++round)
        for (const std::string& line : lines)
            for (char c : line + "\n") wideText += {c, '\0'};
    tpw::WriteScrubbed(tpw::LogFileDescriptor(), wideText.data(), wideText.size());
    // A line longer than the writers' buffers, a name on the buffer's end at each of its letters: not cut in two.
    for (const size_t size : {1024u, 2048u, 4096u})
        for (size_t part = 0; part <= p.host.size() + 1; ++part) {
            const std::string dots = std::string(size - 2 - part, '.') + " ";
            const std::string named = dots + p.host + " " + p.user, path = dots + homeText + slash + "x";
            for (const std::string& text : {named, path}) {
                tpw::Log("%s", text.c_str());
                tpw::LogRawF("%s\n", text.c_str());
                tpw::LogFileF("%s", text.c_str());
                SamsUtilities::UDebug("%s", text.c_str());
                manager.SetContext("module", text.c_str(), 1, 0);
                manager.Log("%s", text.c_str());
            }
        }

    // The errors of the system and of SDL, which quote the path they were given.
    const std::string missing = (home / "no such folder" / "disc.iso").u8string();
    Check(SDL_IOFromFile(missing.c_str(), "rb") == nullptr, "SDL finds no such file");
    tpw::Log("cannot read: %s", SDL_GetError());
    Check(SDL_LoadObject(missing.c_str()) == nullptr, "SDL finds no such library");
    tpw::Log("cannot load: %s", SDL_GetError());
    try {
        (void)fs::file_size(fs::u8path(missing));
        Check(false, "no such file");
    } catch (const fs::filesystem_error& error) {
        tpw::LogRawF("cannot measure: %s", error.what());
    }
    Put(home / "a file", "x");
    if (std::FILE* no = std::fopen((home / "a file" / "x").string().c_str(), "rb")) std::fclose(no);
    tpw::LogRawF("%s: %s", missing.c_str(), std::strerror(errno));

    // An environment printed whole, as a crash reporter or a script may.
    for (const char* variable : {"HOME", "USERPROFILE", "USER", "LOGNAME", "USERNAME", "HOSTNAME", "COMPUTERNAME", "USERDOMAIN", "GITHUB_TOKEN",
                                 "APPDATA", "LOCALAPPDATA", "TEMP"})
        if (const char* value = std::getenv(variable)) tpw::LogFileF("%s=%s", variable, value);

    // What a process printed, taken from a pipe in pieces of any size (Windows; the update's build on every system).
    {
        std::mt19937 random(seed ^ 0x5bd1e995u);
        std::string all, pending;
        for (int round = 0; round < 20; ++round)
            for (const std::string& line : lines) all += line + "\n";
        for (size_t at = 0; at < all.size();) {
            const size_t size = std::min<size_t>(1 + random() % 97, all.size() - at);
            pending.append(all, at, size);
            at += size;
            const size_t end = tpw::PrintedEnd(pending, at == all.size());
            tpw::WriteScrubbed(tpw::LogFileDescriptor(), pending.data(), end);
            pending.erase(0, end);
        }
        Check(pending.empty(), "all that was printed went to the log");
    }

#ifndef _WIN32
    // A crash's frames.
    gFrameFolder = homeText;
    void* frames[] = {reinterpret_cast<void*>(0x1000), reinterpret_cast<void*>(0x2000), reinterpret_cast<void*>(0x3000)};
    tpw::WriteFramesScrubbed(frames, 3, Frames, 2, tpw::LogFileDescriptor());
#endif

    // The online code: the sign-up, the login and the connections to a server that is not there or closes at once. A server of
    // the player's own is hidden from the launch on, as the launcher does (launcher/main.cpp).
    tpw::HideInLog(p.server, "<own server>");
    {
        std::u16string account(p.account.begin(), p.account.end()), password(p.password.begin(), p.password.end());
        for (const bool opens : {false, true}) {
            boss::SetTransportMaker([opens] { return std::make_unique<NoServer>(opens); });
            for (const signup::Kind kind : {signup::Kind::Signup, signup::Kind::ResetCode, signup::Kind::ResetSet}) {
                signup::Request request;
                request.kind = kind;
                request.name = account;
                request.password = password;
                request.email.assign(p.emailName.begin(), p.emailName.end());
                request.email += u"@example.com";
                request.code = u"123456";
                signup::Job job;
                job.Start(p.server, 7598, request, 9);
                Check(WaitFor([&] { return job.Done(); }), "the sign-up's job ends");
                job.Take();
            }
            boss::SetServer(p.server);
            int owner = 0;
            boss::Connect(&owner, boss::Kind::Auth, "", 7598, OnlineAnswer);
            boss::Login(&owner, 9, account.c_str(), password.c_str(), nullptr);
            const int before = gOnlineAnswers;
            Check(WaitFor([&] { return gOnlineAnswers > before; }), "the login is answered");
            boss::Release(&owner);
            boss::Pump();
            boss::SetServer("");
        }
        boss::SetTransportMaker(nullptr);
    }
    tpw::Log("online: %s joins the room on %s", p.account.c_str(), p.server.c_str());

#ifdef _WIN32
    // Windows: what the process prints goes into the log file through a pipe.
    std::fflush(stdout);
    const int savedOut = _dup(_fileno(stdout));
    Check(tpw::win32::CaptureOutputToLog(), "the printed output is captured");
    for (const std::string& line : lines) {
        std::fprintf(stderr, "stderr: %s\n", line.c_str());
        std::fprintf(stdout, "stdout: %s\n", line.c_str());
        std::fprintf(stderr, "%s", line.substr(0, line.size() / 2).c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(30));   // the thread reads the pipe between the two halves
        std::fprintf(stderr, "%s\n", line.substr(line.size() / 2).c_str());
    }
    tpw::win32::DrainLog();
    _dup2(savedOut, _fileno(stdout));
#endif

    // Export logs: the file a player sends, and its name.
    const tpw::ExportProgram program{"0.0.0", "STP/TPW Launcher v0.0.0 (build: test)"};
    const tpw::LogExportResult exported = tpw::ExportLogs(tpw::LogFilePath(), downloads, std::time(nullptr), program);
    tpw::CloseLogFile();

    // The next launch: it leaves a file that is clean already as it is.
    const std::string logText = Slurp(data / "logs" / tpw::kLogFileName);
    const char* next[] = {exe.c_str()};
    Check(tpw::OpenLogFile(data / "logs", "STP/TPW Launcher v0.0.0 (build: test)", 1, next, err), "the next launch's log file opens");
    tpw::CloseLogFile();
    const std::string nextText = Slurp(data / "logs" / tpw::kLogFileName);
    Check(nextText.compare(0, logText.size(), logText) == 0, "the next launch leaves the lines before it as they are");

    std::fflush(stderr);
    TPW_FD(dup2)(savedError, TPW_FD(fileno)(stderr));

    // Every byte that was written.
    const std::string printedText = Slurp(printed);
    Check(logText.size() > 50000 && printedText.size() > 50000, "the log and stderr hold the lines");
#ifdef _WIN32
    const std::string shownHome = "%USERPROFILE%";
#else
    const std::string shownHome = "~";
#endif
    Check(logText.find("import: reading " + shownHome + slash) != std::string::npos, "the home folder has its short form in the log");
    Check(logText.find("args: \"" + shownHome + slash + "App Data" + slash) != std::string::npos && logText.find("--type <hidden>") != std::string::npos, "the command line is in the log");
    int files = 0;
    for (const auto& file : fs::directory_iterator(downloads)) {
        ++files;
        const std::string text = Slurp(file.path());
        Check(text.size() > 50000, "Export logs holds the lines");
        const std::string found = Found(text + "\n" + file.path().filename().u8string(), secrets);
        Check(found.empty(), "Export logs holds " + found);
    }
    Check(files == 1 && exported.ok, "one file exported");
    const struct {
        const char* name;
        const std::string& text;
    } kOutputs[] = {{"the log file", logText}, {"the log file after the next launch", nextText}, {"stderr", printedText}};
    for (const auto& output : kOutputs) {
        std::string found = Found(output.text, secrets);
        Check(found.empty(), std::string(output.name) + " holds " + found);
        if (!found.empty() && argc > 2) {   // a second argument: the made-up player's lines are shown
            for (size_t at = 0; at < output.text.size();) {
                const size_t end = std::min(output.text.find('\n', at), output.text.size());
                const std::string line = output.text.substr(at, end - at);
                found = Found(line, secrets);
                if (!found.empty()) gFailed += "  [" + found + "] " + line.substr(0, 400) + "\n";
                at = end + 1;
            }
        }
        // The real player: their home folder (it is above the test's own only when the temporary folder is in it).
        Check(realHome.size() < 4 || Lower(output.text).find(Lower(realHome)) == std::string::npos,
              std::string(output.name) + " holds this computer's real home folder");
    }
    fs::remove_all(root, ec);
    std::fputs(gFailed.c_str(), stderr);
    std::printf("log_exits: %d of %d checks passed\n", gChecks - gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
