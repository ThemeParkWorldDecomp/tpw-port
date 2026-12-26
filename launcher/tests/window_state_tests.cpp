// window_state_tests.cpp: macOS is told not to reopen this program's windows after a crash (launcher/window_state.h).
// On a Mac: the setting reads as on after the call, it is a registered default only (nothing written to the preferences)
// and no NSApplication was made for it. Elsewhere the call does nothing and has nothing for the log. No window is opened.
#include <cstdio>
#include <cstring>

#include "window_state.h"

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>

extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void* pool);
extern "C" void* NSApp;   // AppKit's: the application, null until something makes it
#endif

namespace {

int gFailures = 0;

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) ++gFailures;
}

#if defined(__APPLE__)
const CFStringRef kKey = CFSTR("ApplePersistenceIgnoreState");

void* Defaults() {
    return reinterpret_cast<void* (*)(void*, SEL)>(objc_msgSend)(reinterpret_cast<void*>(objc_getClass("NSUserDefaults")),
                                                                sel_registerName("standardUserDefaults"));
}

bool ReadsOn() {
    return reinterpret_cast<BOOL (*)(void*, SEL, const void*)>(objc_msgSend)(Defaults(), sel_registerName("boolForKey:"),
                                                                            kKey) != NO;
}

// The key's value in the registration domain, the defaults a process registers for itself; null when it has none.
const void* Registered() {
    const void* domain = reinterpret_cast<const void* (*)(void*, SEL, const void*)>(objc_msgSend)(
        Defaults(), sel_registerName("volatileDomainForName:"), CFSTR("NSRegistrationDomain"));
    return domain != nullptr ? CFDictionaryGetValue(static_cast<CFDictionaryRef>(domain), kKey) : nullptr;
}

// Whether the key is in this program's preferences file.
bool Written() {
    CFPropertyListRef value =
        CFPreferencesCopyValue(kKey, kCFPreferencesCurrentApplication, kCFPreferencesCurrentUser, kCFPreferencesAnyHost);
    if (value == nullptr) return false;
    CFRelease(value);
    return true;
}
#endif

}  // namespace

int main() {
#if defined(__APPLE__)
    void* const pool = objc_autoreleasePoolPush();
    Check(Registered() == nullptr, "before the call the setting is not registered");
    Check(NSApp == nullptr, "before the call there is no application");
    const char* const line = tpw::launcher::IgnoreSavedWindowState();
    Check(ReadsOn(), "after the call ApplePersistenceIgnoreState reads as on");
    Check(Registered() == kCFBooleanTrue, "it is a registered default");
    Check(!Written(), "nothing was written to the preferences");
    Check(NSApp == nullptr, "the call made no application");
    Check(line != nullptr && std::strstr(line, "will not ask to reopen windows") != nullptr, "the log line says so");
    tpw::launcher::IgnoreSavedWindowState();
    Check(ReadsOn(), "a second call changes nothing");
    objc_autoreleasePoolPop(pool);
    Check(ReadsOn(), "it still reads as on once the pool is gone");
#else
    Check(tpw::launcher::IgnoreSavedWindowState() == nullptr, "nothing to do on this system, and nothing to log");
#endif
    std::printf("%d failure(s)\n", gFailures);
    return gFailures != 0 ? 1 : 0;
}
