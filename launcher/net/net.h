// net.h: the launcher's only network code. The port is played offline (port_CONTRIBUTING.md, "Playable offline"), and
// everything that talks to the internet is in this module, so that devtools/check_offline.py can hold the rest of the
// tree to that. Its one user is the update check (launcher/ui/updater.cpp), which also reads the online server's
// address from the tpw-port repository (OnlinePointer below), and, when the player presses the button in an AppImage,
// downloads the release's own file (launcher/ui/appimage_update.cpp).
//
// There is no TLS or HTTP library in the port: the questions are asked by the system's own curl (macOS /usr/bin/curl,
// Windows %SystemRoot%\System32\curl.exe, both part of the system; Linux /usr/bin/curl), or, where a Linux desktop has
// no curl, by its /usr/bin/wget: Ubuntu 24.04 and 26.04 come with wget and without curl. Either is run through
// launcher/ui/process.h with a short time limit and a cap on what it may print. Every call blocks, so the caller runs it
// off the UI thread. Any failure (no internet, GitHub down, a rate limit, a captive portal's page, a time-out) is "no
// answer", and an answer is accepted only in the exact shape GitHub gives it. With neither program nothing can be asked,
// and the player is told so (`noTool`).
//
// Test hook: TPW_NET_CURL names the program to run instead of the system's curl ("wget:PROGRAM": instead of wget, with
// no curl there; "none": neither is there). It is only in a build made with the CMake option TPW_UPDATE_TEST_HOOKS (off
// unless a test's own build turns it on) and in update_tests' own copy of this module: a launcher given to players does
// not know the name (ctest "update_test_hooks").
#pragma once

#include <atomic>
#include <cstddef>
#include <string>
#include <vector>

namespace tpw::net {

struct Limits {
    int seconds = 10;   // curl's --max-time; the process is stopped 2 seconds after it, should curl not stop itself
    const std::atomic<bool>* cancel = nullptr;   // set by another thread: curl is stopped (the launcher is closing)
};

// What curl printed (its -w line or the body), when it ran and exited 0. `why` says what went wrong otherwise.
struct Fetched {
    bool ok = false;
    std::string output;
    std::string why;
};

// The program that asks: curl where it is, else wget, else none.
struct Program {
    enum class Kind { Curl, Wget, None };
    Kind kind = Kind::None;
    std::string path;
};
Program NetProgram();

// Runs curl with the fixed safe options (no .curlrc, silent, https only, also after a redirect, a connect time-out,
// --max-time, a user agent) and then `args`. 64 KiB of output at most. Public for the tests; the updater uses the
// questions below.
Fetched Curl(const std::vector<std::string>& args, const Limits& limits = {});

// One request by wget, which follows no redirect (--max-redirect=0): the answer's status, where a redirect points, and
// the body in `file`. The parse alone is of what "wget -S" prints: the last "HTTP/1.1 302 Found" line and the Location
// line after it.
struct WgetAnswer {
    int status = 0;         // 0: no answer came
    std::string location;   // a redirect's target as it was sent
};
WgetAnswer ParseWget(const std::string& headers);

// The newest tpw-port release: GitHub's /releases/latest answers with a redirect to /releases/tag/vX.Y.Z, or to
// /releases when there is no release yet. Nothing else is an answer.
struct Release {
    bool answered = false;
    std::string version;   // "0.0.3" (without the v); empty when answered and there is no release yet
    std::string why;       // when not answered
    bool noTool = false;   // not answered because this computer has neither curl nor wget
};
Release LatestRelease(const Limits& limits = {});
// The parse alone: curl's "-w '%{http_code} %{redirect_url}'" line (wget's answer is put in the same form).
Release ParseLatestRelease(const std::string& curlLine);

// A file of a release, as GitHub hands it out: /releases/download/vVERSION/NAME, which redirects to GitHub's store.
// Redirects are followed five times at most and to https only, with either program. Only ever for a version
// LatestRelease gave, and only when the player has pressed the button.
struct Download {
    enum class Problem { None, NoTool, NotThere, Disk, Network, Stopped };
    bool ok = false;
    Problem problem = Problem::None;   // NotThere: the release has no such file (404)
    std::string why;                   // for the log
    std::string body;                  // ReleaseText's
};
// Into `file`, which is written over. `limits.seconds` is for the whole download; one that stands still for half a
// minute ends before that.
Download ReleaseFile(const std::string& version, const std::string& name, const std::string& file, const Limits& limits);
// A short text file (SHA256SUMS.txt), 64 KiB at most, into `body`.
Download ReleaseText(const std::string& version, const std::string& name, const Limits& limits = {});

// The online server's address, which the port's online screens connect to (platform/online_boss.cpp) when the player
// names none: online.txt on tpw-port's main branch, read with the update check, so that a launcher already installed
// can be pointed at another server. Its whole form (devtools/split/online.txt):
//
//   # a comment line, starting with #
//   server=HOST
//
// blank lines, comment lines and exactly one server line, 4 KiB at most, printable ASCII. HOST is a DNS name or an
// IPv4 or IPv6 literal (ValidHost): no scheme, no port, no path. Anything else is refused whole, with the reason.
inline constexpr size_t kOnlinePointerMax = 4096;
// The address used when no answer has ever come (a launcher offline since it was installed, or one with Check for
// updates off): the server's own address, the only place it is written.
inline constexpr const char* kOnlineServerBuiltIn = "themedecompworld.net";
struct OnlinePointer {
    bool ok = false;
    std::string server;   // when ok
    std::string why;      // when not
};
OnlinePointer OnlineServerPointer(const Limits& limits = {});
// The parse alone: the file as it came.
OnlinePointer ParseOnlinePointer(const std::string& body);
// A DNS name (labels of letters, digits and hyphens, 253 characters at most, not all digits) or an IPv4 or IPv6
// literal (no brackets, no zone). False with the reason otherwise ("a scheme", "a port", ...).
bool ValidHost(const std::string& host, std::string* why = nullptr);

// The pages the launcher opens in the browser (SDL_OpenURL), kept here so that no other file names a web address.
std::string ReleasePageUrl(const std::string& version);   // "0.0.3": its release page

}  // namespace tpw::net
