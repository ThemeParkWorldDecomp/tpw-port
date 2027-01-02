// log_scrub.cpp: what identifies this computer and its player, gathered for log_scrub.h.
#include "log_scrub.h"
#include "path_text.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <pwd.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

namespace tpw {

namespace {

#ifdef _WIN32
// A UTF-16 text as UTF-8, or in the ANSI code page (what narrow path strings are on Windows: an accented name is then not
// the UTF-8 one).
std::string Narrow(const wchar_t* wide, UINT codePage) {
    if (wide == nullptr || wide[0] == L'\0') return "";
    const int size = WideCharToMultiByte(codePage, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return "";
    std::string text(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(codePage, 0, wide, -1, text.data(), size, nullptr, nullptr);
    text.resize(static_cast<size_t>(size - 1));
    return text;
}

std::wstring EnvWide(const wchar_t* name) {
    const wchar_t* value = _wgetenv(name);
    return value != nullptr ? value : L"";
}

void AddBoth(std::vector<std::string>& into, const std::wstring& wide) {
    for (UINT page : {static_cast<UINT>(CP_UTF8), static_cast<UINT>(CP_ACP)}) {
        const std::string text = Narrow(wide.c_str(), page);
        if (!text.empty()) into.push_back(text);
    }
}

// A folder in its short spelling (C:\Users\ZOEMUL~1) and its long one; nothing when the drive has none.
void AddShortAndLong(std::vector<std::string>& into, const std::wstring& folder) {
    if (folder.empty()) return;
    wchar_t other[1024];
    for (auto spell : {GetShortPathNameW, GetLongPathNameW}) {
        const DWORD size = spell(folder.c_str(), other, 1024);
        if (size > 0 && size < 1024) AddBoth(into, other);
    }
}

// A text of the registry, "" when there is none.
std::wstring RegistryText(HKEY root, const wchar_t* key, const wchar_t* value) {
    wchar_t text[256] = {0};
    DWORD size = sizeof text - sizeof(wchar_t);
    const LSTATUS got = RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, text, &size);
    return got == ERROR_SUCCESS ? std::wstring(text) : std::wstring();
}

bool Under(const std::string& path, const std::vector<std::string>& homes) {
    for (const std::string& home : homes) {
        if (path.size() < home.size()) continue;
        bool same = true;
        for (size_t k = 0; k < home.size() && same; ++k) {
            const unsigned char a = static_cast<unsigned char>(path[k]), b = static_cast<unsigned char>(home[k]);
            same = a == b || (scrub_detail::IsSep(a) && scrub_detail::IsSep(b)) || scrub_detail::Fold(a) == scrub_detail::Fold(b);
        }
        if (same && (path.size() == home.size() || scrub_detail::IsSep(static_cast<unsigned char>(path[home.size()])))) return true;
    }
    return false;
}
#else
// The folders in `folder`, without "." and "..".
std::vector<std::string> NamesIn(const std::string& folder) {
    std::vector<std::string> names;
    if (DIR* entries = opendir(folder.c_str())) {
        while (const dirent* entry = readdir(entries)) {
            const std::string name = entry->d_name;
            if (name != "." && name != ".." && name[0] != '.') names.push_back(name);
        }
        closedir(entries);
    }
    return names;
}
#endif

#if defined(__APPLE__)
// The Mac's name as System Settings shows it ("Sam's MacBook Pro") and on the local network. gethostname may give another, the
// one a router chose. The two frameworks are loaded by name, so that nothing that uses this file has to link them.
void AddMacNames(std::vector<std::string>& hosts) {
    void* configuration = dlopen("/System/Library/Frameworks/SystemConfiguration.framework/SystemConfiguration", RTLD_LAZY);
    void* foundation = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_LAZY);
    if (configuration == nullptr || foundation == nullptr) return;
    using CopyComputerName = const void* (*)(const void*, uint32_t*);
    using CopyLocalName = const void* (*)(const void*);
    using GetText = unsigned char (*)(const void*, char*, long, uint32_t);
    using Release = void (*)(const void*);
    const auto computer = reinterpret_cast<CopyComputerName>(dlsym(configuration, "SCDynamicStoreCopyComputerName"));
    const auto local = reinterpret_cast<CopyLocalName>(dlsym(configuration, "SCDynamicStoreCopyLocalHostName"));
    const auto text = reinterpret_cast<GetText>(dlsym(foundation, "CFStringGetCString"));
    const auto release = reinterpret_cast<Release>(dlsym(foundation, "CFRelease"));
    if (computer == nullptr || local == nullptr || text == nullptr || release == nullptr) return;
    for (const void* name : {computer(nullptr, nullptr), local(nullptr)}) {
        if (name == nullptr) continue;
        char utf8[512];
        if (text(name, utf8, sizeof utf8, 0x08000100)) hosts.push_back(utf8);   // kCFStringEncodingUTF8
        release(name);
    }
}
#endif

}  // namespace

ScrubInputs CollectScrubInputs() {
    ScrubInputs in;
#ifdef _WIN32
    in.windows = true;
    AddBoth(in.homes, EnvWide(L"USERPROFILE"));
    AddBoth(in.homes, EnvWide(L"HOMEDRIVE") + EnvWide(L"HOMEPATH"));
    AddBoth(in.homes, EnvWide(L"HOMESHARE"));   // a network home, \\SERVER\SHARE$
    AddShortAndLong(in.homes, EnvWide(L"USERPROFILE"));
    // A folder moved out of the home (another drive, OneDrive's own folder) is named by its variable.
    const struct {
        const wchar_t* variable;
        const char* replacement;
    } kMoved[] = {{L"APPDATA", "%APPDATA%"},
                  {L"LOCALAPPDATA", "%LOCALAPPDATA%"},
                  {L"TEMP", "%TEMP%"},
                  {L"TMP", "%TEMP%"},
                  {L"OneDrive", "%OneDrive%"},
                  {L"OneDriveConsumer", "%OneDrive%"},
                  {L"OneDriveCommercial", "%OneDrive%"}};
    for (const auto& moved : kMoved) {
        std::vector<std::string> spellings;
        AddBoth(spellings, EnvWide(moved.variable));
        AddShortAndLong(spellings, EnvWide(moved.variable));
        for (const std::string& spelling : spellings)
            if (!Under(spelling, in.homes)) in.roots.push_back({spelling, moved.replacement});
    }
    AddBoth(in.users, EnvWide(L"USERNAME"));
    wchar_t name[256];
    DWORD size = 256;
    if (GetUserNameW(name, &size)) AddBoth(in.users, name);
    // The other accounts' homes, whose names may hold spaces: beside this one's.
    const std::wstring profile = EnvWide(L"USERPROFILE");
    const size_t last = profile.find_last_of(L"\\/");
    if (last != std::wstring::npos && last > 2) {
        WIN32_FIND_DATAW entry;
        const HANDLE search = FindFirstFileW((profile.substr(0, last) + L"\\*").c_str(), &entry);
        if (search != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring other = entry.cFileName;
                if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || other[0] == L'.' || other == L"Public" ||
                    other == L"Default" || other == L"Default User" || other == L"All Users")
                    continue;
                std::vector<std::string> spellings;
                AddBoth(spellings, profile.substr(0, last + 1) + other);
                for (const std::string& spelling : spellings) in.roots.push_back({spelling, "%USERPROFILE%"});
            } while (FindNextFileW(search, &entry));
            FindClose(search);
        }
    }
    // The person's name on the sign-in screen (a Microsoft account's name, or its e-mail address, which has a rule of its own).
    AddBoth(in.people, RegistryText(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\LogonUI",
                                    L"LastLoggedOnDisplayName"));
    AddBoth(in.people, RegistryText(HKEY_CURRENT_USER, L"Software\\Microsoft\\OneDrive\\Accounts\\Business1", L"DisplayName"));
    AddBoth(in.hosts, EnvWide(L"COMPUTERNAME"));
    // The domain of an office's or a school's computers (at home it is the computer's own name).
    AddBoth(in.hosts, EnvWide(L"USERDOMAIN"));
    AddBoth(in.hosts, EnvWide(L"USERDNSDOMAIN"));
    for (COMPUTER_NAME_FORMAT format : {ComputerNameNetBIOS, ComputerNameDnsHostname, ComputerNameDnsFullyQualified}) {
        wchar_t host[256];
        size = 256;
        if (GetComputerNameExW(format, host, &size)) AddBoth(in.hosts, host);
    }
#else
    const auto env = [](const char* variable) {
        const char* value = std::getenv(variable);
        return std::string(value != nullptr ? value : "");
    };
    in.homes.push_back(env("HOME"));
    std::vector<char> buffer(4096);
    passwd entry{};
    passwd* found = nullptr;
    if (getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found) == 0 && found != nullptr) {
        if (found->pw_dir != nullptr) in.homes.push_back(found->pw_dir);
        if (found->pw_name != nullptr) in.users.push_back(found->pw_name);
        // The person's name, which some give their drives and folders: the first of the field's comma-separated parts.
        if (found->pw_gecos != nullptr) in.people.push_back(std::string(found->pw_gecos).substr(0, std::strcspn(found->pw_gecos, ",")));
    }
    for (const char* variable : {"USER", "LOGNAME", "USERNAME", "SUDO_USER"}) in.users.push_back(env(variable));
    // The home as the file system names it (a link, a private/ prefix).
    for (size_t k = in.homes.size(); k-- > 0;) {
        std::error_code ec;
        const fs::path real = fs::canonical(in.homes[k], ec);
        if (!ec) in.homes.push_back(tpw::PathText(real));
    }
    char host[256] = {0};
    if (gethostname(host, sizeof host - 1) == 0) in.hosts.push_back(host);
    in.hosts.push_back(env("HOSTNAME"));
    // The other accounts' homes, whose names may hold spaces.
#if defined(__APPLE__)
    const char* const homesFolder = "/Users/";
#else
    const char* const homesFolder = "/home/";
#endif
    for (const std::string& name : NamesIn(homesFolder))
        if (name != "Shared" && name != "Guest" && name != "lost+found") in.roots.push_back({homesFolder + name, "~"});
#if defined(__APPLE__)
    AddMacNames(in.hosts);
    // The mounted volumes' names: a name the player gave a drive is not for a log.
    for (const std::string& name : NamesIn("/Volumes")) in.roots.push_back({"/Volumes/" + name, "/Volumes/<volume>"});
#else
    // The drives a Linux desktop mounted for this account, whose names may hold spaces.
    const std::vector<std::string> accounts = in.users;
    for (const std::string media : {"/media/", "/run/media/"}) {
        for (const std::string& account : accounts) {
            if (account.empty()) continue;
            for (const std::string& name : NamesIn(media + account))
                in.roots.push_back({media + account + "/" + name, media + "<user>/<volume>"});
        }
    }
#endif
#endif
    return in;
}

void EnsureScrubIdentity() {
    static std::once_flag once;
    std::call_once(once, [] {
        if (gScrubIdentity.load() != nullptr) return;   // a test's own
        gScrubIdentity.store(new ScrubIdentity(MakeScrubIdentity(CollectScrubInputs())));
    });
}

void HideInLog(const std::u16string& text) {
    std::string utf8;
    for (size_t i = 0; i < text.size(); ++i) {
        uint32_t c = text[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
        if (c < 0x80) {
            utf8 += static_cast<char>(c);
            continue;
        }
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        utf8 += static_cast<char>((0xFF00 >> (more + 1) & 0xFF) | (c >> 6 * more));
        for (int k = more - 1; k >= 0; --k) utf8 += static_cast<char>(0x80 | (c >> 6 * k & 0x3F));
    }
    HideInLog(utf8, "<account>");
}

void HideInLog(const std::string& text, const char* shown) {
    static std::mutex lock;
    size_t letters = 0;
    bool digits = true;
    for (const char c : text) {
        letters += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
        digits = digits && scrub_detail::IsDigit(static_cast<unsigned char>(c));
    }
    if (letters < 3 || digits) return;
    const std::lock_guard<std::mutex> guard(lock);
    for (std::atomic<const PrivateName*>& held : gScrubPrivate) {
        const PrivateName* name = held.load();
        if (name != nullptr && name->text == text) return;
        if (name != nullptr) continue;
        held.store(new PrivateName{text, shown}, std::memory_order_release);
        return;
    }
}

}  // namespace tpw
