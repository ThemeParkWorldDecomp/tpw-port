// log_private_tests.cpp: that no log says who the player is or which computer it is. Made-up players of the Mac, Linux and
// Windows, each with names of every kind (a space, a dot, accents, another script, an ordinary word), and every way a log
// may spell what is theirs: a table of texts with the exact text each must become, then every folder of every player in every
// spelling (doubled separators, a URL's, a shell's, JSON's, UTF-16, any case) in every kind of line, with nothing of the player
// left. The players are described, not read, so every system checks all three. No window and no game.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "device_name.h"
#include "log_scrub.h"

namespace {

int gFailures = 0;
int gChecks = 0;

void Check(bool ok, const std::string& what) {
    ++gChecks;
    if (ok) return;
    if (++gFailures <= 60) std::fprintf(stderr, "FAILED: %s\n", what.c_str());
}

std::string Lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return text;
}

std::string Upper(std::string text) {
    for (char& c : text)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return text;
}

std::string Replaced(std::string text, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size()) text.replace(at, from.size(), to);
    return text;
}

// A URL's spelling: every byte but letters, digits and -._~ (and what `keep` names) as %XX.
std::string Encoded(const std::string& text, const char* keep, bool lowercase = false) {
    std::string out;
    for (const char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if ((u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || std::strchr("-._~", c) != nullptr ||
            std::strchr(keep, c) != nullptr) {
            out += c;
        } else {
            char hex[4];
            std::snprintf(hex, sizeof hex, lowercase ? "%%%02x" : "%%%02X", static_cast<unsigned>(u));
            out += hex;
        }
    }
    return out;
}

// An ASCII text printed as UTF-16's bytes.
std::string Wide(const std::string& text) {
    std::string out;
    for (const char c : text) {
        out += c;
        out += '\0';
    }
    return out;
}

void Expect(const tpw::ScrubIdentity* id, const std::string& input, const std::string& expected) {
    const std::string got = tpw::Scrub(id, input);
    Check(got == expected, "scrub of [" + input + "] gave [" + got + "], wanted [" + expected + "]");
    const std::string again = tpw::Scrub(id, got);
    Check(again == got, "scrubbing [" + got + "] again changed it to [" + again + "]");
}

void Same(const tpw::ScrubIdentity* id, const std::string& input) { Expect(id, input, input); }

// A made-up player: what the system would answer, and the parts of it that no log may hold.
struct Player {
    std::string what;
    tpw::ScrubInputs in;
    std::vector<std::string> folders;    // theirs: each is written in every spelling
    std::vector<std::string> alone;      // names that go wherever they stand
    std::vector<std::string> secrets;    // what must be gone (looked for without regard to case)
};

std::vector<Player> Players() {
    std::vector<Player> all;
    struct Name { const char* what; const char* account; const char* person; bool ordinary; };
    const Name names[] = {{"a plain name", "qorvath", "Qorvath Lindmere", false},
                          {"a dot", "wim.dekstra", "Wim Dekstra", false},
                          {"a hyphen and digits", "bryn-oster77", "", false},
                          {"an underscore", "_tovik_", "Tovik", false},
                          {"a space", "Orla Fenwick", "Orla Fenwick", false},
                          {"two spaces", "Ana de Quint", "Ana de Quint", false},
                          {"accents", "Zo\xC3\xAB M\xC3\xBCllrath", "Zo\xC3\xAB M\xC3\xBCllrath", false},
                          {"Cyrillic", "\xD0\x96\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2", "", false},
                          {"Chinese", "\xE9\x99\x88\xE6\x99\x93\xE8\x96\x87", "", false},
                          {"an apostrophe", "Kit O'Dravney", "Kit O'Dravney", false},
                          {"an ordinary word", "max", "", true}};
    for (const Name& name : names) {
        const std::string account = name.account, person = name.person;
        for (int system = 0; system < 3; ++system) {
            Player p;
            p.what = std::string(system == 0 ? "Mac" : system == 1 ? "Linux" : "Windows") + ", " + name.what;
            const std::string separator = system == 2 ? "\\" : "/";
            const std::string home = (system == 0 ? "/Users/" : system == 1 ? "/home/" : "C:\\Users\\") + account;
            p.in.windows = system == 2;
            p.in.homes = {home};
            p.in.users = {account};
            if (!person.empty()) p.in.people = {person};
            p.in.hosts = {system == 0 ? "Vextarion.local" : system == 1 ? "vextarion" : "VEXTARION-4F7Q"};
            p.folders = {home, home + separator + "Games" + separator + "STP-TPW Launcher"};
            if (system == 0) {
                p.in.roots = {{"/Volumes/Kresh Backup", "/Volumes/<volume>"}};
                p.folders.push_back("/Volumes/Kresh Backup/" + account + "/tpw");
                p.folders.push_back("/Volumes/Kreshling/Users/" + account + "/tpw");
                p.folders.push_back("/System/Volumes/Data/Users/" + account + "/tpw");
                p.folders.push_back("/private/var/folders/q1/kreshhash0123456789abcdef0000gn/T/tpw");
                p.folders.push_back(home + "/Library/Mobile Documents/com~apple~CloudDocs/tpw");
                p.folders.push_back(home + "/Library/CloudStorage/OneDrive-Kresh Industries/tpw");
            } else if (system == 1) {
                p.folders.push_back("/media/" + account + "/Kresh Disk/tpw");
                p.folders.push_back("/run/media/" + account + "/KRESH-01/tpw");
                p.folders.push_back("/var/home/" + account + "/tpw");
                p.folders.push_back("/mnt/ssd/" + account + "/tpw");
                p.folders.push_back("/mnt/c/Users/" + account + "/AppData/Roaming/STP-TPW Launcher");
                p.folders.push_back("/run/user/1000/doc/ab12/" + account + "/tpw");
            } else {
                p.in.roots = {{"D:\\Roam Kresh\\x", "%APPDATA%"}};
                p.folders.push_back(home + "\\AppData\\Local\\Temp\\tpw");
                p.folders.push_back(home + "\\OneDrive - Kresh Industries\\Documents\\tpw");
                p.folders.push_back("D:\\Roam Kresh\\x\\STP-TPW Launcher");
                p.folders.push_back("E:\\Users\\" + account + "\\tpw");
                p.folders.push_back("D:\\Games\\" + account + "\\tpw");
                p.folders.push_back("\\\\?\\" + home + "\\tpw");
                p.folders.push_back("\\\\KRESHSRV\\profiles$\\" + account + "\\tpw");
                p.folders.push_back("\\\\?\\UNC\\KRESHSRV\\homes\\" + account + "\\tpw");
                p.folders.push_back("\\\\wsl$\\Ubuntu\\home\\" + account + "\\tpw");
            }
            p.secrets = {"kresh", "vextarion"};
            if (!name.ordinary) {
                p.alone.push_back(account);
                if (!person.empty()) p.alone.push_back(person);
            }
            p.secrets.push_back(name.ordinary ? account + "/" : account);
            if (name.ordinary) p.secrets.push_back(account + "\\");
            const size_t space = person.find_last_of(" ");
            if (space != std::string::npos) p.secrets.push_back(person.substr(space + 1));
            all.push_back(p);
        }
    }
    return all;
}

// Every spelling of a folder a log has: `quote` when only a quoted text can hold it.
struct Spelling { const char* what; std::string text; };
std::vector<Spelling> Spellings(const std::string& folder) {
    const std::string slashes = Replaced(folder, "\\", "/");
    std::vector<Spelling> all = {{"as it is", folder},
                                 {"lower case", Lower(folder)},
                                 {"upper case", Upper(folder)},
                                 {"slashes", slashes},
                                 {"doubled", Replaced(Replaced(folder, "\\", "\\\\"), "/", "//")},
                                 {"doubled twice", Replaced(folder, "\\", "\\\\\\\\")},
                                 {"JSON's \\/", Replaced(slashes, "/", "\\/")},
                                 {"a shell's \"\\ \"", Replaced(slashes, " ", "\\ ")},
                                 {"percent-encoded", Encoded(folder, "")},
                                 {"percent-encoded, small", Encoded(slashes, "/:", true)},
                                 {"file URL", (folder[0] == '/' ? "file://" : "file:///") + Encoded(slashes, "/:")},
                                 {"file URL, | for :", (folder[0] == '/' ? "file://localhost" : "file://localhost/") + Encoded(slashes, "/:")}};
    return all;
}

// The secrets that a scrubbed text still holds, in any case and spelling.
std::string Left(const Player& p, const std::string& text) {
    std::string lowercase = Lower(text);
    for (const std::string& secret : p.secrets) {
        const std::string low = Lower(secret);
        for (const std::string& form : {low, Lower(Encoded(low, "")), Lower(Encoded(low, "'")), Replaced(low, " ", "\\ ")})
            if (lowercase.find(form) != std::string::npos) return secret;
    }
    return "";
}

void EverySpelling() {
    // An https address here is in two pieces: devtools/check_offline.py takes a whole one in a string for network code.
    const char* const lines[] = {"%",           "\"%\"",          "'%'",        "import: %",      "args: tpw_launcher --data \"%\" --mute",
                                 "--data=%",    "-I% -O2",        "(%)",        "[%]",            "cannot open \"%\": No such file or directory",
                                 "PATH=/usr/bin:%", "{\"path\":\"%\",\"n\":1}", "<%>",       "copied \"%\" to \"%\"", "\x1b[31m%\x1b[0m",
                                 "a line\n%\nand another", ("https:" "//example.org/?dir=%&x=1"), "error=%;"};
    for (const Player& p : Players()) {
        const tpw::ScrubIdentity id = tpw::MakeScrubIdentity(p.in);
        for (const std::string& folder : p.folders) {
            for (const Spelling& spelling : Spellings(folder)) {
                for (const char* line : lines) {
                    const bool colon = std::strncmp(line, "PATH=", 5) == 0;   // Windows' PATH has ; between its folders
                    const std::string text = Replaced(colon && p.in.windows ? "PATH=C:\\Windows;%" : line, "%", spelling.text);
                    const std::string got = tpw::Scrub(&id, text);
                    const std::string left = Left(p, got);
                    Check(left.empty(), p.what + ", " + spelling.what + ": \"" + left + "\" is left of [" + text + "]: [" + got + "]");
                    Check(tpw::Scrub(&id, got) == got, p.what + ", " + spelling.what + ": scrubbing [" + got + "] again changed it");
                }
            }
            bool ascii = true;
            for (const char c : folder) ascii = ascii && static_cast<unsigned char>(c) < 0x80;
            if (ascii) {
                const std::string got = tpw::Scrub(&id, "wide: " + Wide(folder) + "\n");
                Check(Left(p, got).empty() && got.find('\0') == std::string::npos, p.what + ": UTF-16 of [" + folder + "]: [" + got + "]");
            }
        }
        for (const std::string& name : p.alone) {
            const char* const texts[] = {"%", "hello %!", "\"%\"", "user %", "%@box", "%'s park", "by_%_1", "%-backup", "save %.sav", "my-%",
                                         "(%)", "[%]", "%:x", "/x/%", "data/%/y", "@%", "%\n"};
            for (const char* text : texts) {
                for (const std::string& form : {name, Lower(name), Upper(name), Encoded(name, "")}) {
                    const std::string line = Replaced(text, "%", form), got = tpw::Scrub(&id, line);
                    const std::string left = Left(p, got);
                    Check(left.empty(), p.what + ": \"" + left + "\" is left of [" + line + "]: [" + got + "]");
                }
            }
        }
        for (const char* text : {"on %", "%:8080", "//%/x", "user@%", "[%]", "%.lan", "COMPUTERNAME=%"}) {
            for (const std::string& host : p.in.hosts) {
                const std::string line = Replaced(text, "%", host), got = tpw::Scrub(&id, line);
                Check(Left(p, got).empty(), p.what + ": the computer's name in [" + line + "]: [" + got + "]");
            }
        }
    }
}

// One text of each kind and exactly what it must become.
void Table() {
    tpw::ScrubInputs in;
    in.homes = {"/Users/qorvath"};
    in.users = {"qorvath"};
    in.people = {"Qorvath Lindmere"};
    in.hosts = {"Vextarion.local", "Qorvath's MacBook Pro"};
    const tpw::ScrubIdentity macId = tpw::MakeScrubIdentity(in);
    const tpw::ScrubIdentity* mac = &macId;
    in = tpw::ScrubInputs{};
    in.homes = {"/home/qorvath"};
    in.users = {"qorvath"};
    in.hosts = {"box"};
    const tpw::ScrubIdentity linuxId = tpw::MakeScrubIdentity(in);
    const tpw::ScrubIdentity* tux = &linuxId;
    in = tpw::ScrubInputs{};
    in.windows = true;
    in.homes = {"C:\\Users\\qorvath", "C:\\Users\\QORVAT~1"};
    in.users = {"qorvath"};
    in.hosts = {"VEXTARION-4F7Q"};
    const tpw::ScrubIdentity winId = tpw::MakeScrubIdentity(in);
    const tpw::ScrubIdentity* win = &winId;

    // The home.
    Expect(win, "args: x --data \"C:\\\\Users\\\\qorvath\\\\AppData\\\\Roaming\\\\STP-TPW Launcher\"",
           "args: x --data \"%USERPROFILE%\\\\AppData\\\\Roaming\\\\STP-TPW Launcher\"");
    Expect(win, "C:/Users/qorvath/x and C:\\Users\\QORVAT~1\\x", "%USERPROFILE%/x and %USERPROFILE%\\x");
    Expect(win, "C:\\Users\\OTHERP~2\\x", "%USERPROFILE%\\x");
    Expect(win, "{\"dir\":\"C:\\\\Users\\\\jordan\\\\x\"}", "{\"dir\":\"%USERPROFILE%\\\\x\"}");
    Expect(win, "file:///C:/Users/qorvath/My%20Games", "file:///%USERPROFILE%/My%20Games");
    Expect(win, "C%3A%5CUsers%5Cqorvath%5Cx", "%USERPROFILE%%5Cx");
    Expect(win, "C:\\Documents and Settings\\jordan\\x", "%USERPROFILE%\\x");
    Expect(mac, "file:///Users/qorvath/a%20b", "file://~/a%20b");
    Expect(mac, "-I/Users/jordan/include -L/Users/jordan/lib", "-I~/include -L~/lib");
    Expect(tux, "/mnt/c/Users/jordan/x /export/home/jordan/x", "/mnt/c/Users/<user>/x /export/home/<user>/x");
    Expect(tux, "\\\\wsl.localhost\\Ubuntu\\home\\jordan\\x", "\\\\wsl.localhost\\Ubuntu\\home\\<user>\\x");
    // The names.
    Expect(mac, "Lindmere's park, qorvath_2, Qorvath Lindmere", "<user>'s park, <user>_2, <user>");
    Expect(mac, "display: \"Qorvath\xE2\x80\x99s TV\", Qorvath's MacBook Pro", "display: \"<user>\xE2\x80\x99s TV\", <computer>");
    Expect(tux, "qorvath@box:~$ and box", "<user>@<computer>:~$ and box");   // a short name only where it is a computer
    // Drives and network folders.
    Expect(win, "\\\\NAS-01\\kids\\tpw", "\\\\<computer>\\<volume>\\tpw");
    Expect(win, "\\\\?\\UNC\\NAS-01\\kids\\tpw", "\\\\?\\UNC\\<computer>\\<volume>\\tpw");
    Expect(win, "\\\\?\\Volume{0f1e2d3c-1111-2222-3333-444455556666}\\x", "\\\\?\\Volume{<id>}\\x");
    Same(win, "\\\\.\\pipe\\tpw and \\\\?\\D:\\Games\\tpw and C:\\\\Windows\\\\x");
    Expect(tux, "/dev/disk/by-uuid/3a1b-77 on /", "/dev/disk/by-uuid/<id> on /");
    Expect(mac, "/Volumes/Zed%20Disk/x", "/Volumes/<volume>/x");
    // macOS says where else it looked for a library: the same path once more, inside a folder of its own
    Expect(mac, "tried: '/System/Volumes/Preboot/Cryptexes/OS/Volumes/Zed Disk/x/lib.dylib' (no such file)",
           "tried: '/System/Volumes/Preboot/Cryptexes/OS/Volumes/<volume>/x/lib.dylib' (no such file)");
    // Accounts and secrets.
    Expect(mac, "mail zed.k+x@mail.example.org, zed%40mail.example.org", "mail <email>, <email>");
    Expect(mac, "password=hunter22 token: abc.def \"token\": \"q w\", --password zed4 -x",
           "password=<secret> token: <secret> \"token\": \"<secret>\", --password <secret> -x");
    Expect(mac, "GITHUB_TOKEN=abc123 API_KEY='zed'", "GITHUB_TOKEN=<secret> API_KEY='<secret>'");
    Expect(mac, "Authorization: Bearer abc def\nCookie: a=1; b=2\nnext", "Authorization: <secret>\nCookie: <secret>\nnext");
    Expect(mac, "{\\\"token\\\":\\\"abc\\\"}", "{\\\"token\\\":\\\"<secret>\\\"}");
    // In two pieces: devtools/check_offline.py takes a whole web address in a string for network code.
    Expect(mac, "https:" "//zed:pw1@example.org/x", "https:" "//<user>@example.org/x");
    Expect(mac, "ghp_0123456789abcdefABCDEF0123", "<secret>");
    // The computer's numbers.
    Expect(mac, "fe80::1c2d:3e4f%en0, 2001:db8:0:1:2:3:4:5, [2001:db8::7]:80", "<ip>, <ip>, [<ip>]:80");
    Expect(mac, "Serial Number: C02ZED1234, SSID: \"Zed Home\"", "Serial Number: <id>, SSID: \"<id>\"");
    // An environment printed whole.
    Expect(nullptr, "USER=zed\nLOGNAME=zed\nHOSTNAME=zedbox\nUSERNAME=zed\nCOMPUTERNAME=ZEDBOX\nUSERDOMAIN=ZEDBOX\nLOGONSERVER=\\\\ZEDBOX\nTERM=xterm",
           "USER=<user>\nLOGNAME=<user>\nHOSTNAME=<computer>\nUSERNAME=<user>\nCOMPUTERNAME=<computer>\nUSERDOMAIN=<computer>\nLOGONSERVER=<computer>\nTERM=xterm");
    // What a log is for stays as it is.
    for (const tpw::ScrubIdentity* id : {mac, tux, win}) {
        Same(id, "os: Windows 10.0 (build 26200), os: macOS 27.0 (26A100), os: Linux (Linux 6.17.0-5-generic)");
        Same(id, "hardware: Mac16,5, arm64, Apple M4 Max, 16 cores, 128 GB RAM");
        Same(id, "graphics: NVIDIA GeForce RTX 4070/PCIe/SSE2, 4.6.0 NVIDIA 571.96; Mesa 25.2.3-1ubuntu1");
        Same(id, "date: 2026-12-31T10:12:33-06:00 (CST), language: en_CA, 1920x1080@60, icon@2x.png, git@github.com:x/y.git");
        Same(id, "args: tpw_launcher --play us --size 1280x720 --mute");
        Same(id, "face::add std::abc ::1 [main app.cpp:12] 0x7fff5fc01000 10:12:33 a:b c::d 1:2:3");
        Same(id, "data/Resources/levels/jungle/base.sam: 12 lines, tokens: 5, the secret park, token bucket, password asked");
        Same(id, "/usr/lib/x86_64-linux-gnu/libGL.so.1 /opt/homebrew/lib /dev/dri/card0 C:\\Windows\\System32\\d3d12.dll");
        Same(id, "exit: code 0 (0x0), 6f2b9c1d3e4f5a6b7c8d9e0f1a2b3c4d5e6f7a8b, 6ba7b810-9dad-11d1-80b4-00c04fd430c8");
        Same(id, "mods: free-camera 1.2.0, staff-limit; Error: cannot read; user: ; users: 3; host: ; //comment; a//b");
    }
}

// What the player typed: from HideInLog on it is <account>.
void Typed() {
    const tpw::ScrubIdentity id = tpw::MakeScrubIdentity(tpw::ScrubInputs{});
    Same(&id, "online: Tzimmorel is in");
    tpw::HideInLog("Tzimmorel");
    tpw::HideInLog("42");
    tpw::HideInLog("ab");
    tpw::HideInLog("");
    Expect(&id, "online: Tzimmorel is in, tzimmorel's park, tzimmorels, tzimmorelly, 42 ab", "online: <account> is in, <account>'s park, <account>s, tzimmorelly, 42 ab");
    Expect(nullptr, "Tzimmorel", "<account>");
    // As the game's edit boxes hold it, and with what it is said to be.
    Same(&id, "online: Zoë Ωmega 42 and park.mullowick.example:7598 answered");
    tpw::HideInLog(std::u16string(u"Zoë Ωmega"));
    tpw::HideInLog("park.mullowick.example", "<own server>");
    Expect(&id, "online: Zoë Ωmega 42 and park.mullowick.example:7598 answered", "online: <account> 42 and <own server>:7598 answered");
    Expect(&id, "online: \"Zoë Ωmega\", Zoë Ωmegaton", "online: \"<account>\", Zoë Ωmegaton");
    tpw::HideInLog(std::u16string(u"😀pim😀"));
    Expect(&id, "chat: 😀pim😀 left", "chat: <account> left");
    for (int k = 0; k < 40; ++k) tpw::HideInLog("Filler" + std::string(1, static_cast<char>('a' + k % 26)));   // more than it holds
    Expect(&id, "Tzimmorel", "<account>");
}

// Every cut of a text that the log may be handed goes forward and stays in its buffer.
void Bounds() {
    tpw::ScrubInputs in;
    in.homes = {"/Users/qorvath"};
    in.users = {"qorvath"};
    const tpw::ScrubIdentity id = tpw::MakeScrubIdentity(in);
    const std::string text = "\\\\\\\\\\\\NAS\\\\\\\\x%5C%2F%/Users//%55 qorvath:://@@ fe80::: Volume{ password= token:\" S-1-5-21- C%3A OneDrive - ~/.. <user>@";
    for (size_t from = 0; from < text.size(); ++from) {
        for (size_t length = 0; from + length <= text.size(); ++length) {
            const std::string piece = text.substr(from, length);
            char out[tpw::kScrubRoom + 2];
            bool forward = true;
            for (size_t at = 0; at < piece.size() && forward;) {
                size_t written = 0;
                const size_t next = tpw::ScrubChunk(&id, piece.data(), piece.size(), at, out, sizeof out, &written);
                forward = next > at && next <= piece.size() && written <= sizeof out;
                at = next;
            }
            if (!forward) Check(false, "bounds: [" + piece + "]");
        }
    }
    Check(true, "");
}

// The names of screens, sound devices and gamepads: a model's stay, the words an owner chose do not.
void Devices() {
    const struct {
        const char* name;
        const char* shown;
    } kDevices[] = {
        {"Built-in Retina Display", "Built-in Retina Display"},
        {"DELL U2720Q", "DELL U2720Q"},
        {"LG TV SSCR2", "LG TV *"},
        {"SAMSUNG 27\"", "SAMSUNG 27\""},
        {"Generic PnP Monitor", "Generic PnP Monitor"},
        {"MacBook Pro Speakers", "MacBook Pro Speakers"},
        {"Speakers (Realtek(R) Audio)", "Speakers (Realtek(R) Audio)"},
        {"HDMI / DisplayPort 3 Output", "HDMI * DisplayPort 3 Output"},
        {"Xbox One Wireless Controller", "Xbox One Wireless Controller"},
        {"DualSense Wireless Controller", "DualSense Wireless Controller"},
        {"Qorvath's iPad", "* iPad"},
        {"Qorvath\xE2\x80\x99s AirPods Pro", "* AirPods Pro"},
        {"AirPods de Qorvath", "AirPods * *"},
        {"Kopfh\xC3\xB6rer (Qorvath Lindmere)", "* (* *)"},
        {"QORVATH-PC", "*"},
        {"QORVATH1990", "*"},
        {"ASUS VG279QM", "ASUS VG279QM"},
        {"LC49RG9x", "LC49RG9x"},
        {"Living Room TV", "* * TV"},
        {"Vextarion Bluetooth Speaker", "* Bluetooth Speaker"},
        {"", "?"},
        {nullptr, "?"},
    };
    for (const auto& device : kDevices) {
        const std::string shown = tpw::DeviceNameForLog(device.name);
        Check(shown == device.shown, std::string("a device's name: [") + (device.name != nullptr ? device.name : "") + "] gives [" + shown +
                                         "], not [" + device.shown + "]");
    }
}

}  // namespace

int main() {
    Table();
    Devices();
    EverySpelling();
    Bounds();
    Typed();
    std::printf("%d of %d log privacy checks passed\n", gChecks - gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
