// net.cpp: net.h over the system's curl, or its wget.
#include "net.h"

#include <SDL3/SDL.h>

#include <algorithm>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "process.h"

namespace tpw::net {

namespace {
const char* const kRepoPage = "https://github.com/ThemeParkWorldDecomp/tpw-port";
const char* const kOnlinePointerUrl = "https://raw.githubusercontent.com/ThemeParkWorldDecomp/tpw-port/main/online.txt";
constexpr size_t kMaxOutput = 64 * 1024;

constexpr int kMaxRedirects = 5;
constexpr int kStallSeconds = 30;   // a download that stands still this long is given up
const char* const kNoTool = "this computer has neither curl nor wget";

const char* NullFile() {
#ifdef _WIN32
    return "NUL";
#else
    return "/dev/null";
#endif
}

bool AllDigits(const std::string& s, size_t from, size_t to) {
    if (to <= from || to - from > 6) return false;
    for (size_t i = from; i < to; ++i)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

// "1.2.3": three groups of 1 to 6 digits, nothing else.
bool PlainVersion(const std::string& s) {
    const size_t a = s.find('.');
    if (a == std::string::npos) return false;
    const size_t b = s.find('.', a + 1);
    if (b == std::string::npos) return false;
    return AllDigits(s, 0, a) && AllDigits(s, a + 1, b) && AllDigits(s, b + 1, s.size());
}

bool Digit(char c) { return c >= '0' && c <= '9'; }
bool HexDigit(char c) { return Digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

std::vector<std::string> Split(const std::string& s, char at) {
    std::vector<std::string> parts;
    size_t from = 0;
    for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == at) {
            parts.push_back(s.substr(from, i - from));
            from = i + 1;
        }
    return parts;
}

// "192.0.2.1": four numbers of 0 to 255, without leading zeros.
bool Ipv4(const std::string& s) {
    const std::vector<std::string> parts = Split(s, '.');
    if (parts.size() != 4) return false;
    for (const std::string& p : parts) {
        if (p.empty() || p.size() > 3 || (p.size() > 1 && p[0] == '0')) return false;
        for (char c : p)
            if (!Digit(c)) return false;
        if (std::stoi(p) > 255) return false;
    }
    return true;
}

// "2001:db8::1", "::ffff:192.0.2.1": eight groups of 1 to 4 hex digits, one "::" standing for one or more of them, the
// last two may be an IPv4 address.
bool Ipv6(const std::string& s) {
    if (s.size() < 2 || s.size() > 45) return false;
    const size_t gap = s.find("::");
    if (gap != std::string::npos && s.find("::", gap + 1) != std::string::npos) return false;
    auto groups = [](const std::string& part, bool last, int& count) {
        if (part.empty()) return true;
        const std::vector<std::string> fields = Split(part, ':');
        for (size_t i = 0; i < fields.size(); ++i) {
            const std::string& f = fields[i];
            if (last && i + 1 == fields.size() && f.find('.') != std::string::npos) {
                if (!Ipv4(f)) return false;
                count += 2;
                continue;
            }
            if (f.empty() || f.size() > 4) return false;
            for (char c : f)
                if (!HexDigit(c)) return false;
            ++count;
        }
        return true;
    };
    int count = 0;
    if (gap == std::string::npos) return groups(s, true, count) && count == 8;
    const std::string head = s.substr(0, gap), tail = s.substr(gap + 2);
    return groups(head, tail.empty(), count) && groups(tail, true, count) && count <= 7;
}

// "server.example.org", "localhost": labels of 1 to 63 letters, digits and hyphens, not starting or ending with one,
// the last not all digits (that is an IPv4 address or a mistake).
bool DnsName(const std::string& s) {
    const std::vector<std::string> labels = Split(s, '.');
    for (const std::string& l : labels) {
        if (l.empty() || l.size() > 63 || l.front() == '-' || l.back() == '-') return false;
        for (char c : l)
            if (!Letter(c) && !Digit(c) && c != '-') return false;
    }
    bool digits = true;
    for (char c : labels.back()) digits = digits && Digit(c);
    return !digits;
}
}  // namespace

Program NetProgram() {
#ifdef TPW_UPDATE_TEST_HOOKS   // net.h: never in a launcher that is given to players
    if (const char* hook = SDL_getenv("TPW_NET_CURL"); hook != nullptr && *hook != '\0') {
        const std::string named = hook, wget = "wget:";
        if (named == "none") return {};
        if (named.rfind(wget, 0) == 0) return {Program::Kind::Wget, named.substr(wget.size())};
        return {Program::Kind::Curl, named};
    }
#endif
    // Full paths, so that no other program of the name on PATH is taken.
#ifdef _WIN32
    // Windows 10 (1803) and later ship curl in System32.
    const char* root = SDL_getenv("SystemRoot");
    return {Program::Kind::Curl,
            std::string(root != nullptr && *root != '\0' ? root : "C:\\Windows") + "\\System32\\curl.exe"};
#else
    if (access("/usr/bin/curl", X_OK) == 0) return {Program::Kind::Curl, "/usr/bin/curl"};
    if (access("/usr/bin/wget", X_OK) == 0) return {Program::Kind::Wget, "/usr/bin/wget"};
    return {};
#endif
}

namespace {
proc::Result RunCurl(const std::string& program, const std::vector<std::string>& args, const Limits& limits) {
    proc::Options options;
    // -q first: no ~/.curlrc. https only, also where a redirect would go.
    options.argv = {program, "-q", "-s", "--proto", "=https", "--proto-redir", "=https",
                    "--connect-timeout", std::to_string(limits.seconds < 5 ? limits.seconds : 5),
                    "--max-time", std::to_string(limits.seconds), "-A", "tpw-port-launcher"};
    options.argv.insert(options.argv.end(), args.begin(), args.end());
    options.timeoutSeconds = limits.seconds + 2;
    options.maxOutputBytes = kMaxOutput;
    options.cancel = limits.cancel;
    return proc::Run(options);
}

// One request (net.h WgetAnswer). Without `headers` only the body comes back ("-O -"), since wget prints both together.
proc::Result RunWget(const std::string& program, const std::string& url, const std::string& file, bool headers,
                     int quietSeconds, const Limits& limits) {
    proc::Options options;
    // No wgetrc, and no list of sites kept in the home folder. wget has no "https only" for a single address: it follows
    // nothing by itself, and Hop below goes on to https only.
    options.argv = {program, "--no-config", "--no-hsts", "-q", "--max-redirect=0", "-t", "1",
                    "-T", std::to_string(std::min(limits.seconds, quietSeconds)), "-U", "tpw-port-launcher"};
    if (headers) options.argv.push_back("-S");
    options.argv.insert(options.argv.end(), {"-O", file, url});
    options.timeoutSeconds = limits.seconds;
    options.maxOutputBytes = kMaxOutput;
    options.mergeStderr = headers;   // where -S prints them
    options.cancel = limits.cancel;
    return proc::Run(options);
}

// Why a run gave nothing, for the log; empty when it ended by itself with exit code 0.
std::string RunTrouble(const char* name, const std::string& program, const proc::Result& run) {
    if (!run.started) return std::string(name) + " could not be started (" + program + ")";
    if (run.cancelled) return "stopped";
    if (run.timedOut) return std::string(name) + " did not finish in time";
    if (run.tooMuch) return "the answer was too long";
    if (run.exitCode != 0) return std::string(name) + " failed (exit code " + std::to_string(run.exitCode) + ")";
    return {};
}

bool Redirect(int status) { return status >= 301 && status <= 308 && status != 304 && status != 305 && status != 306; }

// wget's download of `url` into `file`, a redirect at a time: on to https only. `last` gets the address that answered.
Download WgetHops(const std::string& program, std::string url, const std::string& file, const Limits& limits,
                  std::string& last) {
    Download download;
    for (int hop = 0; hop <= kMaxRedirects; ++hop) {
        const proc::Result run = RunWget(program, url, file, true, kStallSeconds, limits);
        const WgetAnswer answer = ParseWget(run.output);
        const std::string trouble = RunTrouble("wget", program, run);
        if (trouble.empty() && answer.status == 200) {
            last = url;
            download.ok = true;
            return download;
        }
        if (run.started && !run.cancelled && !run.timedOut && !run.tooMuch && Redirect(answer.status)) {
            if (answer.location.rfind("https://", 0) != 0) {
                download.problem = Download::Problem::Network;
                download.why = "a redirect to something that is not https: \"" + answer.location.substr(0, 80) + "\"";
                return download;
            }
            url = answer.location;
            continue;
        }
        download.why = (trouble.empty() ? "an unexpected answer" : trouble) +
                       (answer.status != 0 ? ", HTTP " + std::to_string(answer.status) : "");
        download.problem = run.cancelled             ? Download::Problem::Stopped
                           : answer.status == 404    ? Download::Problem::NotThere
                           : run.exitCode == 3       ? Download::Problem::Disk   // wget's "file I/O error"
                                                     : Download::Problem::Network;
        return download;
    }
    download.problem = Download::Problem::Network;
    download.why = "too many redirects";
    return download;
}

// curl's, with `out` its -o value ("-": the body comes back in the output).
Download CurlDownload(const std::string& program, const std::string& url, const std::string& out, const Limits& limits) {
    std::vector<std::string> args = {"-f", "-L", "--max-redirs", std::to_string(kMaxRedirects), "--speed-limit", "100",
                                     "--speed-time", std::to_string(kStallSeconds)};
    if (out != "-") args.insert(args.end(), {"-o", out, "-w", "%{http_code}"});
    args.push_back(url);
    const proc::Result run = RunCurl(program, args, limits);
    Download download;
    download.why = RunTrouble("curl", program, run);
    download.ok = download.why.empty();
    if (download.ok) {
        if (out == "-") download.body = run.output;
        return download;
    }
    const bool missing = run.exitCode == 22 && (out == "-" || run.output.find("404") != std::string::npos);
    if (run.exitCode == 22 && !run.output.empty()) download.why += ", HTTP " + run.output.substr(0, 3);
    download.problem = run.cancelled          ? Download::Problem::Stopped
                       : missing              ? Download::Problem::NotThere
                       : run.exitCode == 23   ? Download::Problem::Disk   // curl's "write error"
                                              : Download::Problem::Network;
    return download;
}

std::string ReleaseFileUrl(const std::string& version, const std::string& name) {
    return std::string(kRepoPage) + "/releases/download/v" + version + "/" + name;
}

Download NoTool() {
    Download download;
    download.problem = Download::Problem::NoTool;
    download.why = kNoTool;
    return download;
}
}  // namespace

Fetched Curl(const std::vector<std::string>& args, const Limits& limits) {
    const Program program = NetProgram();
    Fetched fetched;
    if (program.kind != Program::Kind::Curl) {
        fetched.why = "there is no curl";
        return fetched;
    }
    const proc::Result run = RunCurl(program.path, args, limits);
    fetched.why = RunTrouble("curl", program.path, run);
    fetched.ok = fetched.why.empty();
    if (fetched.ok) fetched.output = run.output;
    return fetched;
}

WgetAnswer ParseWget(const std::string& headers) {
    WgetAnswer answer;
    for (std::string line : Split(headers, '\n')) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        line.erase(0, std::min(line.find_first_not_of(" \t"), line.size()));
        if (line.rfind("HTTP/", 0) == 0) {
            const size_t space = line.find(' ');
            if (space == std::string::npos || !AllDigits(line, space + 1, std::min(space + 4, line.size()))) continue;
            answer = WgetAnswer();
            answer.status = std::stoi(line.substr(space + 1, 3));
            continue;
        }
        const std::string key = "location:";
        if (line.size() <= key.size()) continue;
        std::string name = line.substr(0, key.size());
        for (char& c : name) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if (name != key) continue;
        const size_t from = line.find_first_not_of(' ', key.size());
        if (from == std::string::npos) continue;
        answer.location = line.substr(from);
    }
    return answer;
}

Download ReleaseFile(const std::string& version, const std::string& name, const std::string& file, const Limits& limits) {
    const Program program = NetProgram();
    const std::string url = ReleaseFileUrl(version, name);
    std::string last;
    if (program.kind == Program::Kind::None) return NoTool();
    if (program.kind == Program::Kind::Curl) return CurlDownload(program.path, url, file, limits);
    return WgetHops(program.path, url, file, limits, last);
}

Download ReleaseText(const std::string& version, const std::string& name, const Limits& limits) {
    const Program program = NetProgram();
    const std::string url = ReleaseFileUrl(version, name);
    if (program.kind == Program::Kind::None) return NoTool();
    if (program.kind == Program::Kind::Curl) return CurlDownload(program.path, url, "-", limits);
    // wget prints its headers and the body together, so it is asked where the file is first, and for the file then.
    std::string last;
    Download download = WgetHops(program.path, url, NullFile(), limits, last);
    if (!download.ok) return download;
    const proc::Result run = RunWget(program.path, last, "-", false, kStallSeconds, limits);
    download.why = RunTrouble("wget", program.path, run);
    download.ok = download.why.empty();
    if (download.ok) download.body = run.output;
    else download.problem = run.cancelled ? Download::Problem::Stopped : Download::Problem::Network;
    return download;
}

Release ParseLatestRelease(const std::string& curlLine) {
    Release release;
    std::string line = curlLine;
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    const std::string releases = std::string(kRepoPage) + "/releases";
    const std::string tagPrefix = releases + "/tag/v";
    // GitHub answers 302. A captive portal, a proxy's page or a changed site answer something else: no answer.
    if (line.rfind("302 ", 0) != 0) {
        release.why = "not a redirect: \"" + line.substr(0, 80) + "\"";
        return release;
    }
    const std::string url = line.substr(4);
    if (url == releases) {
        release.answered = true;   // no release yet
    } else if (url.rfind(tagPrefix, 0) == 0 && PlainVersion(url.substr(tagPrefix.size()))) {
        release.answered = true;
        release.version = url.substr(tagPrefix.size());
    } else {
        release.why = "an unexpected redirect: \"" + url.substr(0, 80) + "\"";
    }
    return release;
}

Release LatestRelease(const Limits& limits) {
    const Program program = NetProgram();
    if (program.kind == Program::Kind::None) {
        Release release;
        release.why = kNoTool;
        release.noTool = true;
        return release;
    }
    if (program.kind == Program::Kind::Wget) {
        const proc::Result run =
            RunWget(program.path, std::string(kRepoPage) + "/releases/latest", NullFile(), true, 5, limits);
        const WgetAnswer answer = ParseWget(run.output);
        // (a redirect it does not follow is exit code 8 to wget)
        if (run.started && !run.cancelled && !run.timedOut && !run.tooMuch && answer.status != 0)
            return ParseLatestRelease(std::to_string(answer.status) + " " + answer.location);
        Release release;
        release.why = RunTrouble("wget", program.path, run);
        if (release.why.empty()) release.why = "wget said nothing";
        return release;
    }
    const Fetched fetched = Curl({"--max-redirs", "0", "-o", NullFile(), "-w", "%{http_code} %{redirect_url}",
                                  std::string(kRepoPage) + "/releases/latest"},
                                 limits);
    if (!fetched.ok) {
        Release release;
        release.why = fetched.why;
        return release;
    }
    return ParseLatestRelease(fetched.output);
}

bool ValidHost(const std::string& host, std::string* why) {
    auto refuse = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    if (host.empty()) return refuse("no host");
    if (host.size() > 253) return refuse("longer than 253 characters");
    if (host.find("://") != std::string::npos) return refuse("a scheme (only the host is written)");
    if (host.find('/') != std::string::npos) return refuse("a path (only the host is written)");
    if (host.front() == '[') return refuse("brackets (an IPv6 address is written without them, and without a port)");
    if (Ipv4(host) || Ipv6(host)) return true;
    const size_t colon = host.find(':');
    if (colon != std::string::npos && host.find(':', colon + 1) == std::string::npos)
        return refuse("a port (the ports are the game's own)");
    if (colon != std::string::npos) return refuse("not an IPv6 address");
    if (DnsName(host)) return true;
    return refuse("not a host name or an IP address");
}

OnlinePointer ParseOnlinePointer(const std::string& body) {
    OnlinePointer pointer;
    if (body.size() > kOnlinePointerMax) {
        pointer.why = "longer than " + std::to_string(kOnlinePointerMax) + " bytes";
        return pointer;
    }
    for (char c : body) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u != '\n' && u != '\r' && u != '\t' && (u < 0x20 || u > 0x7e)) {
            pointer.why = "a byte that is not printable ASCII (" + std::to_string(u) + ")";
            return pointer;
        }
    }
    std::vector<std::string> lines = Split(body, '\n');
    int lineNumber = 0, servers = 0;
    std::string server;
    for (std::string& line : lines) {
        ++lineNumber;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::string key = "server=";
        if (line.rfind(key, 0) != 0) {
            pointer.why = "line " + std::to_string(lineNumber) + " is not a comment or server=HOST: \"" +
                          line.substr(0, 40) + "\"";
            return pointer;
        }
        if (++servers > 1) {
            pointer.why = "more than one server line (line " + std::to_string(lineNumber) + ")";
            return pointer;
        }
        server = line.substr(key.size());
        std::string why;
        if (!ValidHost(server, &why)) {
            pointer.why = "line " + std::to_string(lineNumber) + "'s server: " + why;
            return pointer;
        }
    }
    if (servers == 0) {
        pointer.why = "no server line";
        return pointer;
    }
    pointer.ok = true;
    pointer.server = server;
    return pointer;
}

OnlinePointer OnlineServerPointer(const Limits& limits) {
    const Program program = NetProgram();
    if (program.kind != Program::Kind::Curl) {
        OnlinePointer pointer;
        pointer.why = kNoTool;
        if (program.kind == Program::Kind::None) return pointer;
        const proc::Result run = RunWget(program.path, kOnlinePointerUrl, "-", false, 5, limits);
        pointer.why = RunTrouble("wget", program.path, run);   // an error page or a redirect is exit code 8
        return pointer.why.empty() ? ParseOnlinePointer(run.output) : pointer;
    }
    // -f: a 404 (the file not published yet) or any other error page is a failure, not a body to read.
    const Fetched fetched = Curl({"-f", "--max-redirs", "0", "--max-filesize", std::to_string(kOnlinePointerMax),
                                  kOnlinePointerUrl},
                                 limits);
    if (!fetched.ok) {
        OnlinePointer pointer;
        pointer.why = fetched.why;
        return pointer;
    }
    return ParseOnlinePointer(fetched.output);
}

std::string ReleasePageUrl(const std::string& version) {
    return std::string(kRepoPage) + "/releases/tag/v" + version;
}

}  // namespace tpw::net
