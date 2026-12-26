// window_state.cpp: see window_state.h.
#include "window_state.h"

#if defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>

// The Objective-C runtime's autorelease pools, which clang calls for @autoreleasepool (no public header declares them).
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void* pool);
#endif

namespace tpw::launcher {

const char* IgnoreSavedWindowState() {
#if defined(__APPLE__)
    using SendId = void* (*)(void*, SEL);
    using SendUtf8 = void* (*)(void*, SEL, const char*);
    using SendBool = void* (*)(void*, SEL, BOOL);
    using SendPair = void* (*)(void*, SEL, void*, void*);
    using SendSet = void (*)(void*, SEL, void*);
    using AskBool = BOOL (*)(void*, SEL, void*);
    void* const defaultsClass = reinterpret_cast<void*>(objc_getClass("NSUserDefaults"));
    void* const stringClass = reinterpret_cast<void*>(objc_getClass("NSString"));
    void* const numberClass = reinterpret_cast<void*>(objc_getClass("NSNumber"));
    void* const dictionaryClass = reinterpret_cast<void*>(objc_getClass("NSDictionary"));
    if (defaultsClass == nullptr || stringClass == nullptr || numberClass == nullptr || dictionaryClass == nullptr)
        return "window state: not changed (no Foundation), macOS may ask to reopen windows after a crash";
    // This runs before the application exists, so no pool is in place yet. The objects made here are released with this
    // one; NSUserDefaults keeps what it was given, and standardUserDefaults itself lives as long as the process.
    void* const pool = objc_autoreleasePoolPush();
    bool on = false;
    void* const defaults = reinterpret_cast<SendId>(objc_msgSend)(defaultsClass, sel_registerName("standardUserDefaults"));
    void* const key = reinterpret_cast<SendUtf8>(objc_msgSend)(stringClass, sel_registerName("stringWithUTF8String:"),
                                                               "ApplePersistenceIgnoreState");
    void* const yes = reinterpret_cast<SendBool>(objc_msgSend)(numberClass, sel_registerName("numberWithBool:"), YES);
    if (defaults != nullptr && key != nullptr && yes != nullptr) {
        void* const entry = reinterpret_cast<SendPair>(objc_msgSend)(
            dictionaryClass, sel_registerName("dictionaryWithObject:forKey:"), yes, key);
        reinterpret_cast<SendSet>(objc_msgSend)(defaults, sel_registerName("registerDefaults:"), entry);
        on = reinterpret_cast<AskBool>(objc_msgSend)(defaults, sel_registerName("boolForKey:"), key) != NO;
    }
    objc_autoreleasePoolPop(pool);
    return on ? "window state: macOS will not ask to reopen windows after a crash"
              : "window state: this Mac's own setting (ApplePersistenceIgnoreState) stands, macOS may ask to reopen "
                "windows after a crash";
#else
    return nullptr;
#endif
}

}  // namespace tpw::launcher
