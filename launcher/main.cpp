// main.cpp: the native launcher. It points the platform layer at the installed game and at
// a folder for what the game writes, then runs the game's own main (ThemeParkWorldMain,
// TPMain.cpp). Whatever is not translated or implemented yet is a generated stand-in that
// reports itself; a summary of the ones that were hit is printed at the end. Without --game
// (or TPW_GAME_DIR) the launcher's own window (launcher/ui/) opens first: the player drops
// their discs there, and Play starts the chosen edition from the verified data folder.
#include <SDL3/SDL.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <vector>

#include <dlfcn.h>
// The _WIN32 parts of this file: Windows port contributed by samueleagle91 (tpw-port PR #1).
#ifndef _WIN32
#ifndef __ANDROID__
#include <execinfo.h>
#endif
#include <sys/ucontext.h>
#endif
#include <unistd.h>
#if defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>
#endif

#include "TPMain.h"
#include "port_wasd.h"
#include "PortLightningFlash.h"
#include "tpw_probe.h"
#include "ResolutionBalance.h"
#include "OptionsBalance.h"
#include "ChallengeBalance.h"
#include "CoasterBalance.h"
#include "FS_MasterSave.h"
#include "HoardingsBalance.h"
#include "MainBalance.h"
#include "OnlineBalance.h"
#include "RideDB.h"
#include "SoundBalance.h"
#include "AudioPlaceHolder.h"
#include "UI_Base.h"
#include "InterfaceWindow.h"
#include "ui_controls.h"
#include "TPSettings.h"
#include "TPAdvisor.h"
#include "TPCamera.h"
#include "PortOpaqueAlpha.h"
#include "PortSpriteFringe.h"
#include "PortGroundPad.h"
#include "PortGlErrors.h"
#include "AdvisorScoring.h"
#include "TrueTypeRender.h"
#include "analyser.h"
#include "rsse.h"
#include "app_bundle.h"
#include "app_icon.h"
#include "asset_packs.h"
#include "sam_originals.h"
#include "game_app.h"
#include "gold_rides.h"
#include "language_pack.h"
#include "packs.h"
#include "platform.h"
#include "sound_device.h"
#include "gfx.h"
#include "handoff.h"
#include "log_export.h"
#include "path_text.h"
#ifdef TPW_PORT_FIX
#include "content_overlay.h"
#include "ps1_convert.h"
#include "ps1_disc.h"
#include "ps1_refresh.h"
#include "ps2_convert.h"
#include "tpi_content.h"
#include "tpi_convert.h"
#include "tpi_refresh.h"
#include "mods.h"
#include "ride_badges.h"
#include "Ps1PickRotation.h"
#include "Ps1SaveRepair.h"
#include "Ps2Characters.h"
#include "RideBadges.h"
#include "SavedMods.h"
#include "TpiGateFlow.h"
#endif
#ifdef _WIN32
#include "host_win.h"
#endif
#include "divide.h"
#if defined(__APPLE__)
#include "fill_notch.h"
#endif
#include "platform/arena.h"
#include "sam_check.h"
#include "platform/online_boss.h"
#include "startup.h"
#include "static_init.h"
#include "stubs.h"
#include "ui_main.h"
#include "ui_mainmenu.h"
#include "ui/backend.h"
#include "ui/held_park.h"
#include "ui/texts.h"
#include "ui/theme.h"
#include "ui/updater.h"
#include "ui/window.h"
#include "window_state.h"

extern uint64_t gMslMacAddressHigh;   // src/game/ui/ui_graph.cpp: the upper half of the 32-bit words the deques keep

namespace {
// The largest preset, 4096 x 3072 (3840 x 2160 at 16:9), rendered offscreen and scaled to the window (the maintainer,
// 2026-10-20; it was Resolution.sam's 2048 x 1536 preset, 7, from 2026-10-11). Presets 8 to 10 are the port's own.
constexpr int32_t kDefaultResolution = 10;
// The screen's shape: the nearest of 4:3, 16:10 and 16:9 to the screen's own unless --aspect asks otherwise
// (ScreenAspect, from tpw-port PR #9 by samueleagle91), and 16:9 when the screen cannot be asked (the maintainer chose
// 16:9, 2026-10-20; a fixed shape left bars on other screens). Presets 1 to 7 keep their
// height and take the width the shape gives them, so 2048 x 1536 becomes 2730 x 1536; presets 8 to 10 keep the width of
// their 16:9 size (2560, 3200, 3840) and take the height. 4:3 is the original game's layout exactly.
constexpr int kDefaultAspectWide = 16;
constexpr int kDefaultAspectHigh = 9;
bool gAbortOnStub = false;
bool gBackToLauncher = false;   // the launcher's "Back to the launcher after playing", for a game started from its window
bool gReopenLauncher = false;   // a game started from the window has quit with gBackToLauncher set (main, after its exit line)
std::string gFromLauncher;      // --from-launcher DIR: this --play run is the launcher window's Play, in its own process (game_app.h)
int gArgc = 0;                  // main's arguments, for the game's own process (StartGameApp) and ReopenLauncher
char** gArgv = nullptr;
std::string gGameIconFolder;    // the data folder whose icon.png the game's window shows (DressGameWindow)
bool gGameUs = true;            // the edition playing is the US one (DressGameWindow)
bool gTraceStubs = false;
std::string gOnlineServer;      // --online-server HOST: the online server the game connects to (updater.h ChooseOnlineServer)
std::string gOnlineServerSetting, gOnlineServerFound;   // launcher.ini's online_server (the player's) and online_server_found
#ifdef __ANDROID__
std::string gAndroidOnlineServerFound;   // validated pointer cached by the Android launcher
#endif
long gStubCalls = 0;
const char* volatile gLastStub = nullptr;
// Calls per stand-in (keyed by its name, which the stub table keeps for the whole run), so the
// report can name the ones the game leans on.
std::unordered_map<const char*, long> gStubCallsByName;

// Apply the native override after the game's balance files and saved settings load,
// before the first Process call chooses fonts and the screen size. The translated
// start-up and the original entry point remain unchanged.
#ifdef TPW_PORT_FIX
bool gStartAtSavedSize = false;   // no --resolution: the game starts at the size the options panel's slider last saved
bool gStartAtSavedShape = false;  // no --aspect either: and at the shape it saved with it
#endif
class ResolutionOverrideWorld final : public ThemeParkWorld {
public:
    explicit ResolutionOverrideWorld(int32_t preset) : mPreset(preset) {}
    bool Initialise() override {
        if (!ThemeParkWorld::Initialise()) return false;
#ifdef TPW_PORT_FIX
        // The size saved from the options panel's slider (Config.tcf is loaded by now; include/TPSettings.h), unless
        // --resolution names the start's size.
        if (gStartAtSavedSize) {
            const int32_t setting = gPlayerSettings.mCurrent.mResolution;
            int32_t exactWide = 0;
            int32_t exactHigh = 0;
            const bool exact = PortResolutionSize(setting, exactWide, exactHigh);
            // (a size saved at the shape nearest to the screen's, with the game playing at the screen's own: its height at that)
            if (exact && gStartAtSavedShape) UI_AtScreenShape(gPortScreenShapeWide, gPortScreenShapeHigh, exactWide, exactHigh);
            const int32_t saved = exact ? UI_ClosestPreset(exactWide, exactHigh, gUIWideAspect) : PortResolutionPreset(setting, mPreset);
            const int32_t shape = gStartAtSavedShape ? PortResolutionShape(setting) : -1;
            const float aspect = shape >= 0 ? UI_PlayedAspect(shape, gPortScreenShapeWide, gPortScreenShapeHigh) : gUIWideAspect;
            int32_t wide = 0;
            int32_t high = 0;
            UI_PresetSize(saved, aspect, wide, high);
#ifdef __ANDROID__
            // Android starts at Full HD (LauncherMain), so a preset saved from the options panel replaces that start size.
            const bool savedPresetReplacesDefault = gPortStartWide != 0 && PortResolutionPreset(setting, 0) != 0;
#else
            const bool savedPresetReplacesDefault = false;
#endif
            if (exact && gStartAtSavedShape && PortSizeFits(exactWide, exactHigh)) {
                mPreset = UI_ClosestPreset(exactWide, exactHigh, UI_SizeAspect(exactWide, exactHigh));
                gUIWideAspect = UI_SizeAspect(exactWide, exactHigh);
                gPortStartWide = exactWide;
                gPortStartHigh = exactHigh;
                tpw::Log("resolution: %dx%d, saved from the options panel", exactWide, exactHigh);
                tpw::LogFileF("game size: %dx%d, saved from the options panel", exactWide, exactHigh);
            } else if ((saved != mPreset || aspect != gUIWideAspect || savedPresetReplacesDefault) &&
                       PortSizeFits(wide, high)) {
                mPreset = saved;
                gUIWideAspect = aspect;
#ifdef __ANDROID__
                gPortStartWide = gPortStartHigh = 0;
#endif
                tpw::Log("resolution: %dx%d (preset %d), saved from the options panel", wide, high, mPreset);
                tpw::LogFileF("game size: %dx%d (preset %d), saved from the options panel", wide, high, mPreset);
            }
        }
#endif
        gResolutionBalance.mValues[1].mInteger = mPreset;
        return true;
    }
private:
    int32_t mPreset;
};

int ResolutionPreset(const char* size) {
    for (int i = 0; i < kUISizePresetCount; ++i)
        if (std::strcmp(size, kUISizePresets[i].mName) == 0) return i + 1;
    return 0;
}

#ifdef TPW_PORT_FIX
#include "game_size_rules.h"

// The Settings box's "Several keys at once" (TPW_PORT_FIX severalkeys, platform/gamework.cpp), read at the start. The run loop
// is told of it through PortKeyTogether, below.
bool gSeveralKeysSetting = false;

// TPW_PORT_FIX typing-order PortKeyTogether | Mac: no such settings: the key that is down is released before the next one goes down | Port: the run loop's tpw::gPortKeyTogether (platform/gamework.cpp), whether a key stays down with the next one: every key with "Several keys at once", the four with "W A S D move the camera" (PortWasdPlace, include/port_wasd.h), and none while an edit box has the keyboard (a player's or a park's name, a ride's sign, the online chat), where letters are typed one key at a time as the Mac's | Why: a letter goes to an edit box at its key-up (TPMain.cpp HandleTyping); kept down together, the letters were typed in the order they came up, so a quickly typed "dk", K pressed before D was let go, came out "kd" with "Several keys at once" on, and "as" came out "sa" with W A S D on; contributed by samueleagle91 (tpw-port PR #132)
// With "Free camera" on, its keys too (PortKeyTogetherFor, include/port_wasd.h, asks the edit box first).
bool PortKeyTogether(uint8_t macKeyCode) {
    const bool editBox = gUIKeyboardWindow != nullptr && gUIKeyboardWindow->WhatAmI() == kUIKindEditBox;
    return PortKeyTogetherFor(macKeyCode, editBox, gSeveralKeysSetting);
}

// A size of the slider's lists that is not a preset's name (1920x1080): 0 when it is not one. It is exactly that size.
bool ListedSize(const char* name, int32_t& wide, int32_t& high) {
    for (const auto& list : kUISizeLists) {
        for (const UISizeStop& size : list) {
            char text[32];
            std::snprintf(text, sizeof text, "%dx%d", size.mWidth, size.mHeight);
            if (std::strcmp(name, text) != 0) continue;
            wide = size.mWidth;
            high = size.mHeight;
            return true;
        }
    }
    return false;
}

// The desktop mode of the screen the game opens on (--display's, else the main one); null when there is no screen to ask.
// Video is started for it and stays started (the window and the game use it).
const SDL_DisplayMode* ScreenMode() {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return nullptr;
    SDL_DisplayID display = tpw::ChosenDisplay();
    if (display == 0) display = SDL_GetPrimaryDisplay();
    const SDL_DisplayMode* mode = display != 0 ? SDL_GetDesktopDisplayMode(display) : nullptr;
    return mode != nullptr && mode->w > 0 && mode->h > 0 ? mode : nullptr;
}

// The shape of that screen, as the nearest of the three the UI was laid out for: 4:3, 16:10 and 16:9 (a MacBook's
// 2056 x 1329 is 16:10, a 21:9 screen 16:9, a 5:4 or upright one 4:3). False when there is no screen to ask.
bool ScreenAspect(int& wide, int& high) {
    const SDL_DisplayMode* mode = ScreenMode();
    if (mode == nullptr) return false;
    const UISizeShape& nearest = kUISizeShapes[UI_NearestShape(mode->w, mode->h)];
    wide = nearest.mWide;
    high = nearest.mHigh;
    return true;
}

// That screen's size in pixels, even: the largest stop of the options panel's slider and of the launcher's.
bool ScreenPixels(int32_t& wide, int32_t& high) {
    const SDL_DisplayMode* mode = ScreenMode();
    if (mode == nullptr) return false;
    wide = 2 * static_cast<int32_t>(static_cast<float>(mode->w) * mode->pixel_density * 0.5f);
    high = 2 * static_cast<int32_t>(static_cast<float>(mode->h) * mode->pixel_density * 0.5f);
    return true;
}
#endif

// W:H with both whole and positive, no narrower than 4:3; 0 for anything else.
float ParseAspect(const char* text) {
    int wide = 0;
    int high = 0;
    char end = 0;
    if (std::sscanf(text, "%d:%d%c", &wide, &high, &end) != 2 || wide <= 0 || high <= 0 || wide * 3 < high * 4) return 0.0f;
    return static_cast<float>(wide) / static_cast<float>(high);
}

#ifdef TPW_PORT_FIX
// The largest preset, from `preset` down, whose size at the launcher's aspect this machine's OpenGL can render (limit:
// tpw::LargestGameSize, 0 when unknown); said once in the log when it is not `preset`.
int32_t FittingPreset(int32_t preset, int limit) {
    if (preset <= 0 || limit <= 0) return preset;
    int32_t chosen = preset;
    int32_t wide = 0;
    int32_t high = 0;
    UI_PresetSize(chosen, gUIWideAspect, wide, high);
    while (chosen > 1 && (wide > limit || high > limit)) UI_PresetSize(--chosen, gUIWideAspect, wide, high);
    if (chosen != preset) {
        int32_t wanted = 0;
        int32_t wantedHigh = 0;
        UI_PresetSize(preset, gUIWideAspect, wanted, wantedHigh);
        tpw::Log("resolution: %dx%d is larger than this machine's %d-pixel framebuffers; %dx%d (preset %d) instead", wanted,
                 wantedHigh, limit, wide, high, chosen);
    }
    return chosen;
}
#endif

int RunGame(int32_t resolution) {
    // What the Mac's runtime did before main (launcher/static_init.cpp).
    RunStaticInitialisers();
    tpw::StartupStamp("static initialisers done");
    tpw::OnStartupProgress();
    tpw::StartupStamp("ThemeParkWorldMain entered");
    if (resolution == 0) return ThemeParkWorldMain();
    ResolutionOverrideWorld world(resolution);
    world.Run();
    return 0;
}

// The log file's "exit:" line is written (main's return, a crash; startup.cpp's Pump says its own). Each ends with the
// run's tag (" [run 12]", log_file.h LogRunTag): the file is shared, and the launcher's exit comes after the game's own
// process has started its run.
volatile sig_atomic_t gExitLogged = 0;

#ifdef TPW_PORT_FIX
// The mods that are on in this run (platform/mods.h), as the crash and abort lines name them: "launcher: mods on:
// enable-strikes 1.0.0\n", written once before the game starts; empty while none is.
char gModsOnLine[512] = "";
#endif

void LogExit(int code) {
    if (gExitLogged) return;
    gExitLogged = 1;
    tpw::LogFileF("exit: code %d%s", code, tpw::LogRunTag());
}

// exit() from somewhere other than main's return (atexit): its code is not known here.
void LogExitAtExit() {
    if (gExitLogged) return;
    gExitLogged = 1;
    tpw::LogToFile("exit: through exit() (its code is not known here)", tpw::LogRunTag());
}

// A crash report's text to stderr and to the log file (write(2) only: this runs in a signal handler). stderr is left out
// when it goes into the log file itself (Windows, started from Explorer: host_win.h CaptureOutputToLog).
void CrashWrite(const char* text, int length) {
    if (length <= 0) return;
    const int fd = tpw::LogFileDescriptor();
    if (fd < 0 || !tpw::gStderrIsLogFile.load()) tpw::WriteScrubbed(2, text, static_cast<size_t>(length));
    if (fd >= 0) tpw::WriteScrubbed(fd, text, static_cast<size_t>(length));
}

#if defined(__ANDROID__)
int (*CrashBacktrace)(void**, int) = nullptr;
void (*WriteCrashFrames)(void* const*, int, int) = nullptr;
#elif !defined(_WIN32)
constexpr auto CrashBacktrace = backtrace;
constexpr auto WriteCrashFrames = backtrace_symbols_fd;
#endif

// A crash right after a stand-in returned is usually caused by it (a zero where the caller
// expected an object, or a structure result left unwritten): name the last one reached.
void OnCrash(int signal) {
    static char text[512];
    CrashWrite(text, std::snprintf(text, sizeof text, "launcher: crashed (signal %d); the last stand-in reached was: %s\n",
                                   signal, gLastStub != nullptr ? gLastStub : "(none)"));
    if (const char* running = RunningStaticInitialiser())
        CrashWrite(text, std::snprintf(text, sizeof text, "launcher: inside the static initialiser %s\n", running));
#ifdef TPW_PORT_FIX
    CrashWrite(gModsOnLine, static_cast<int>(std::strlen(gModsOnLine)));
#endif
#ifdef _WIN32
    // Where it happened: the exception and the stack that host_win.cpp kept, as module offsets.
    if (const char* fatal = tpw::win32::LastFatalException()) {
        CrashWrite("launcher: ", 10);
        CrashWrite(fatal, static_cast<int>(std::strlen(fatal)));
        CrashWrite("\n", 1);
    }
#endif
    const int fd = tpw::LogFileDescriptor();
#ifndef _WIN32
    // Where it happened (the launcher keeps its symbols); in the log file too.
#ifdef __ANDROID__
    if (CrashBacktrace != nullptr && WriteCrashFrames != nullptr)
#endif
    {
        static void* frames[48];
        const int depth = CrashBacktrace(frames, 48);
        tpw::WriteFramesScrubbed(frames, depth, WriteCrashFrames, 2, fd);
    }
#endif
    if (fd >= 0) {
        gExitLogged = 1;
        const int length = signal == SIGABRT ? std::snprintf(text, sizeof text, "exit: abort%s\n", tpw::LogRunTag())
                                             : std::snprintf(text, sizeof text, "exit: crashed (signal %d)%s\n", signal,
                                                             tpw::LogRunTag());
        if (length > 0) tpw::WriteScrubbed(fd, text, static_cast<size_t>(length));
    }
#ifdef _WIN32
    tpw::win32::DrainLog();   // what was printed last is still in the pipe that feeds the log file
#endif
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}

#ifndef _WIN32   // Windows has no sigaction: host_win.cpp records the fault itself
// The faulting instruction and address first: the backtrace's frame after _sigtramp is the caller when the fault is in a
// function without a frame record (a leaf), so it can name the wrong place.
void OnCrashInfo(int signal, siginfo_t* info, void* context) {
    uintptr_t pc = 0;
#if defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    pc = static_cast<uintptr_t>(static_cast<ucontext_t*>(context)->uc_mcontext->__ss.__pc);
#elif defined(__APPLE__) && defined(__x86_64__)
    pc = static_cast<uintptr_t>(static_cast<ucontext_t*>(context)->uc_mcontext->__ss.__rip);
#elif defined(__linux__) && defined(__x86_64__)
    pc = static_cast<uintptr_t>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP]);   // Linux: glibc's layout
#elif defined(__linux__) && defined(__aarch64__)
    pc = static_cast<uintptr_t>(static_cast<ucontext_t*>(context)->uc_mcontext.pc);
#endif
    Dl_info where{};
    const bool named = dladdr(reinterpret_cast<void*>(pc), &where) != 0 && where.dli_sname != nullptr;
    static char text[512];
    const int length = std::snprintf(text, sizeof text, "launcher: fault at address %p, instruction %p (%s + %ld)\n", info->si_addr,
                                     reinterpret_cast<void*>(pc), named ? where.dli_sname : "?",
                                     named ? static_cast<long>(pc - reinterpret_cast<uintptr_t>(where.dli_saddr)) : 0L);
    CrashWrite(text, length);
    OnCrash(signal);
}
#endif

void Usage(const char* program) {
    std::fprintf(stderr,
                 "usage: %s [options]\n"
                 "  --game DIR     the installed game: the folder that holds \"data\" (default: $TPW_GAME_DIR). Without\n"
                 "                 either, the launcher's own window opens: drop your discs on it, then press Play; the\n"
                 "                 verified files, the saves and launcher.ini are kept in the data folder (below)\n"
                 "  --play E       without the window: start edition E (us, eur, us-pc or eur-pc) from the data\n"
                 "                 folder, as Play does\n"
                 "  --from-launcher DIR  with --play: this run is the launcher window's Play, as the game's own process\n"
                 "                 (on a Mac Sim Theme Park.app or Theme Park World.app beside the launcher, on Windows Sim\n"
                 "                 Theme Park.exe or Theme Park World.exe beside tpw_launcher.exe), in the launcher's folder\n"
                 "                 DIR; \"Back to the launcher after playing\" is read from launcher.ini\n"
                 "  --game-app-test E  the window's Play's hand-over without a game (a test with no discs): start edition\n"
                 "                 E's (us or eur) own process as Play does, with a bare window named after the game for\n"
                 "                 --frames passes (300 by default) in place of the game, log what each side did, and exit:\n"
                 "                 0 when the game's process was started and showed its window\n"
                 "  --import PATH [PATH ...]  without the window: import these discs, disc images, zips, 7-Zip or RAR\n"
                 "                 archives, installers or folders into the data folder, as a drop on the window does, log\n"
                 "                 what was found and each language pack's state, and exit: 0 when the US, European and\n"
                 "                 Gold editions are all ready, 1 otherwise\n"
                 "  --verify       without the window: check every file in the data folder again, as Check again does\n"
                 "                 (a file that no longer matches is removed), log each edition's and each language\n"
                 "                 pack's state (available, partial with what is missing, or absent), and exit as\n"
                 "                 --import does\n"
                 "  --no-preload   the launcher's window reads nothing ahead while it is open (by default it reads the\n"
                 "                 first files of the edition last played, so Play starts sooner)\n"
                 "  --window-click X,Y@F  a scripted left click in the launcher's own window at point (X, Y) of it (it\n"
                 "                 opens 925 x 685 points), pressed before its drawn frame F and released before F + 1\n"
                 "  --window-wheel X,Y,N@F  a scripted turn of the wheel by N notches (below 0: down) in the launcher's\n"
                 "                 window, the pointer at point (X, Y) of it, before its drawn frame F\n"
                 "  --window-drop PATH@F  a scripted drop of the file or folder PATH on the launcher's window, as from\n"
                 "                 the Finder or Explorer: dragged over it before its drawn frame F, let go before F + 15\n"
                 "  --window-size WxH  the launcher's window opens W x H points (at least 880 x 520) instead of\n"
                 "                 925 x 685, for a test run of a window of another size\n"
                 "  --data DIR     the folder launcher.ini is in (default: the per-user folder SDL names for the\n"
                 "                 launcher, such as ~/Library/Application Support/STP-TPW Launcher on a Mac,\n"
                 "                 %%APPDATA%%\\STP-TPW Launcher on Windows, ~/.local/share/STP-TPW Launcher on Linux)\n"
                 "  --write-icon FILE  without the window: write the launcher's icon (the game's own, icon.png in the\n"
                 "                 data folder, or the stand-in until a game is imported) as this file and exit: a .ico\n"
                 "                 when the name ends in .ico, a PNG otherwise; the install script makes the icon of the\n"
                 "                 application it puts in Applications, or of the Start menu shortcut, from it\n"
                 "  --user DIR     where saves and settings go (default: a per-user folder, one for each edition; from\n"
                 "                 the launcher's window or --play, saves/us or saves/eur in the data folder)\n"
                 "  --packs DIR    the asset packs: zips of replacement game files, each at its place in the game folder\n"
                 "                 (data/init/640/Splash_American.tga), used in name order, a later one's file winning\n"
                 "                 (default: from the launcher's window or --play, packs in the data folder; else none)\n"
                 "  --language NAME  play in this language: one of the original's names (English, French, German,\n"
                 "                 Spanish, Swedish, Italian, Dutch, Polish, Danish, Japanese, TraditionalChinese,\n"
                 "                 SimplifiedChinese, Thai, Korean, Hebrew, American; any case), its files taken from\n"
                 "                 lang/NAME in the language root, laid over the game folder's language, speech and\n"
                 "                 splash pictures as the original's installer copied them (default: the edition's own,\n"
                 "                 English or American, from the game folder)\n"
                 "  --language-root DIR  the folder that holds lang/NAME/data/... (default: from the launcher's window\n"
                 "                 or --play, assets in the data folder; else none)\n"
                 "  --edition E    the edition the game folder holds: stp, Sim Theme Park (the US disc), or tpw, Theme\n"
                 "                 Park World (the UK/European disc, from devtools/import_eur.py); the window's title\n"
                 "                 follows it (default: told by the folder's data:Language, American being stp)\n"
                 "  --stp, --eur   the same as --edition stp, --edition tpw\n"
                 "  --windowed     run in a window with a title bar instead of full screen (by default the game is a real\n"
                 "                 full-screen window on its screen, a Space of its own with the menu bar and the dock\n"
                 "                 hidden, as Cmd+Ctrl+F makes it; Cmd+Ctrl+F also leaves it; on Windows and Linux Alt+Enter\n"
                 "                 switches while playing). The Settings box's Full screen, off, does the same\n"
                 "  --renderer R   Linux: what draws the game: opengl (the default: the system's OpenGL) or vulkan (the\n"
                 "                 port's own Vulkan renderer, which draws with a software device such as Mesa's lavapipe\n"
                 "                 too); launcher.ini's renderer key and the Settings box's Renderer say the same. Without\n"
                 "                 a Vulkan device the game is drawn with OpenGL whatever was asked, and the log says so\n"
                 "  --resolution WxH  the size the game starts at, named by its 4:3 size: a Resolution.sam preset (512x384,\n"
                 "                    640x480, 800x600, 1024x768, 1280x1024, 1600x1200, 2048x1536) or a larger one of the\n"
                 "                    port's (2560x1920, 3200x2400, 4096x3072; default: the size last saved from the game's\n"
                 "                    Options panel, at its saved shape, else 4096x3072). The game renders at it offscreen and the\n"
                 "                    window shows it scaled. The slider's other sizes (1920x1080, 1366x768, 1440x900 and so on)\n"
                 "                    are exactly that size and its shape, whatever --aspect says. The panel's slider and shape\n"
                 "                    buttons change the size while the game runs, and save it for the next start without this\n"
                 "                    option\n"
                 "  --aspect W:H   the screen's shape (default: the nearest of 4:3, 16:10 and 16:9 to the screen's own).\n"
                 "                 The Resolution.sam presets keep their height and are\n"
                 "                 widened (2048x1536 becomes 2730x1536 at 16:9, 2458x1536 at 16:10); the larger ones keep\n"
                 "                 the width of their 16:9 size (2560x1440, 3200x1800, 3840x2160 at 16:9; 3840x2400 at\n"
                 "                 16:10). The park is seen further to the sides, the panels keep to the screen's edges\n"
                 "                 and the 4:3 screens are pillarboxed. --aspect 4:3 is the original layout exactly, at\n"
                 "                 the 4:3 size\n"
                 "  --no-intro     skip the logo, the intro movie and the lobby: straight into a park\n"
                 "  --frames N     stop after N passes of the main loop (the launcher's own window: after N drawn frames, exit 0)\n"
                 "  --click X,Y@N  a scripted left click at game pixel (X, Y): pressed on pass N, released on pass N+1\n"
                 "                 (repeatable; the pointer stays there until the real mouse moves)\n"
                 "  --drag X0,Y0-X1,Y1@N[/K]  a scripted left drag: the pointer to (X0, Y0) on pass N, the button down on\n"
                 "                 pass N+2, K steps (default 8) to (X1, Y1), the button up on pass N+K+4 (repeatable)\n"
                 "  --move X,Y@N   a scripted pointer move to game pixel (X, Y) on pass N, no button (repeatable)\n"
                 "  --rclick X,Y@N  a scripted right click, as --click (repeatable)\n"
                 "  --wheel DX,DY@N  a scripted wheel event with SDL's precise deltas on pass N (repeatable)\n"
                 "  --cam-drag B:DX,DY@N[/K]  a scripted camera drag with button B (0 left, 1 right, 2 middle): down on pass N,\n"
                 "                 DX, DY pixels in K steps (default 8), up on pass N+K+1 (repeatable)\n"
                 "  --pad ACTION@N  a scripted virtual gamepad on pass N: attach, detach, AXIS=VALUE (leftx, lefty, rightx, righty,\n"
                 "                 lt, rt; -32768 to 32767) or BUTTON=1 or 0 (a, b, x, y, back, start, lb, rb, ...; repeatable)\n"
                 "  --key NAME@N   a scripted key: down on pass N, up on pass N+1 (esc, return, space, tab, cmd, ctrl, shift,\n"
                 "                 option or an SDL key name; repeatable)\n"
                 "  --hold NAME@N-M  a scripted key held from pass N to pass M (its modifier counts for the clicks between)\n"
                 "  --type TEXT@N  scripted typing: one character every two passes from pass N (letters, digits, space;\n"
                 "                 \\r for return)\n"
                 "  --type-env VAR@N  as --type, the text from the environment variable VAR, logged as '*' (a password)\n"
                 "  --no-movies    skip the logo and intro films\n"
                 "  --mute         no sound\n"
                 "  --online-server HOST  the online screens connect to the online server at HOST (a revived server that\n"
                 "                 speaks the original protocol), on the ports the game's online.sam names. Wins over\n"
                 "                 launcher.ini's online_server= (the Settings box's Online server).\n"
                 "                 Without either, they connect to the address the update check read from tpw-port's\n"
                 "                 online.txt, or the built-in one. No other host is reached\n"
                 "  --display D    open the window on screen D: an SDL display number (0, 1, ...) or part of the\n"
                 "                 screen's name, case-blind (\"builtin\" is the MacBook's own screen; the log lists them)\n"
                 "  --no-fit       a window as large as the game's resolution in points, drawn into directly (by default the\n"
                 "                 window is fitted to the screen and the game renders at its own resolution offscreen)\n"
                 "  --background   open the window behind the others, without taking the focus or moving the mouse\n"
                 "                 (a test run on a screen someone is working on; a click focuses it as usual). Not full\n"
                 "                 screen: a full-screen Space cannot sit behind anything, so the game's window is fitted\n"
                 "                 to the screen instead, inside the menu bar and the dock\n"
                 "  --dump-frames DIR  save the presented frames there as frame-NNNN.bmp (each one that differs from\n"
                 "                     the frame before it; the first 200; the launcher's own window's too, as\n"
                 "                     launcher-frame-NNNN.bmp)\n"
                 "  --dump-every N     with --dump-frames: save only every Nth of those frames\n"
                 "  --dump-limit N     with --dump-frames: save at most N frames (200 by default)\n"

                 "  --stub-abort   abort at the first unimplemented function (for a debugger)\n"
                 "  --stub-trace   log every call of an unimplemented function, not only the first\n"
                 "  --version      print the launcher's version and build, and exit\n"
                 "  --check-updates  ask GitHub once whether a newer version is out, print the answer, and exit 0\n"
                 "                 (changes nothing; offline, it says there was no answer)\n"
                 "Every run's log is also written to logs/launcher.log in the data folder, one file that each run adds to\n"
                 "(the newest %zu MB are kept), under a header with the run's number, the launcher's version, the system\n"
                 "and the hardware: a bug report attaches the file that the About box's Export logs saves\n",
                 std::filesystem::u8path(program).filename().u8string().c_str(), tpw::kLogKeepBytes / 1000000);
}

// The options that take a value (main's loop), so the early look below skips their values.
bool TakesValue(const std::string& arg) {
    static const char* const kWithValue[] = {"--game",  "--data",        "--play",       "--import",     "--program",    "--window-click", "--window-wheel", "--window-drop",
                                             "--window-size", "--user",  "--edition",     "--resolution", "--aspect",     "--frames",
                                             "--click", "--drag",        "--wheel",      "--cam-drag",   "--pad",   "--type",       "--type-env",   "--dump-frames", "--dump-every",
                                             "--dump-limit", "--display", "--write-icon", "--language", "--language-root",
                                             "--renderer", tpw::launcher::kFromLauncherOption, tpw::launcher::kGameAppTestOption};
    for (const char* option : kWithValue)
        if (arg == option) return true;
    return false;
}

// The data folder whose icon.png is the launcher's icon before the window opens the folder (--write-icon, and the
// launcher's own bundle on a Mac, app_bundle.h): --data's, else the per-user one when it is there, with launcher.ini's
// data_folder followed as the window follows it (assets/importer.h ResolveDataRoot). Empty when there is none yet.
std::string IconDataFolder(const std::string& dataDir) {
    const std::string pref = dataDir.empty() ? tpw::launcher::ExistingDataFolder() : dataDir;
    return pref.empty() ? pref : tpw::assets::ResolveDataRoot(pref);
}

// A line on the player's own screen, with the log's rules (platform/log_scrub.h): what --check-updates and --write-icon say
// is pasted into bug reports too, and names the install folder.
void Say(std::FILE* to, const std::string& line) {
    tpw::EnsureScrubIdentity();
    const std::string shown = tpw::Scrub(tpw::gScrubIdentity.load(), line) + "\n";
    std::fwrite(shown.data(), 1, shown.size(), to);
}

// --version and --help answer before the log file is opened (no file for them): the exit code, or -1 to run. `dataDir`
// gets --data's value, where the log file goes.
int EarlyOptions(int argc, char** argv, std::string& dataDir) {
    std::string writeIcon;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            std::printf("%s\nbuild: %s\n", tpw::ui::kProductNameWithVersion, TPW_LAUNCHER_BUILD);
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            Usage(argv[0]);
            return 0;
        }
        if (arg == "--check-updates") {   // the update check of the window (updater.h), once, in the open
            const tpw::ui::update::Current current =
                tpw::ui::update::DescribeCurrent(tpw::ui::kLauncherVersion, tpw::launcher::ProgramFolder());
            std::printf("%s (build: %s)\nasks: the newest release, then the online server's address\n",
                        tpw::ui::kProductNameWithVersion, TPW_LAUNCHER_BUILD);
            if (current.install.Found()) Say(stdout, "installed by the install script in " + current.install.dir);
            if (current.image.appImage)
                Say(stdout, "the AppImage " + current.image.file +
                                (current.image.canUpdate ? ", which Update and Relaunch replaces" : ", which cannot be replaced: ") +
                                current.image.why);
            const auto start = std::chrono::steady_clock::now();
            const tpw::ui::update::Answer answer = tpw::ui::update::Check(current, tpw::ui::update::Questions());
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            char after[40];
            std::snprintf(after, sizeof after, "after %.1f s", seconds);
            if (!answer.answered) Say(stdout, "answer: none (" + answer.why + ") " + after);
            else if (answer.found.empty()) std::printf("answer: up to date, after %.1f s\n", seconds);
            else std::printf("answer: %s is out, after %.1f s\n", answer.found.c_str(), seconds);
            if (answer.answered) {   // then the online server's address, as the window's check asks it (nothing is kept)
                const tpw::net::OnlinePointer pointer = tpw::net::OnlineServerPointer();
                if (pointer.ok) std::printf("online server: %s (tpw-port's online.txt)\n", pointer.server.c_str());
                else Say(stdout, "online server: online.txt not used (" + pointer.why + "); built-in " + tpw::net::kOnlineServerBuiltIn);
            }
            return 0;
        }
        if (TakesValue(arg) && i + 1 < argc) {
            if (arg == "--data") dataDir = argv[i + 1];
            if (arg == "--write-icon") writeIcon = argv[i + 1];
            ++i;
        }
    }
    if (!writeIcon.empty()) {   // the icon as a PNG or a .ico, for the install script (app_icon.h WriteAppIcon)
        std::string what, err;
        if (!tpw::launcher::WriteAppIcon(IconDataFolder(dataDir), writeIcon, what, err)) {
            Say(stderr, "launcher: --write-icon: " + err);
            return 1;
        }
        Say(stdout, writeIcon + ": " + what);
        return 0;
    }
    return -1;
}

// The --user folder of a run that names its game folder with --game and has no --data (devtools/run_launcher.sh's
// default, a developer's or a test's run), else empty.
std::string GameRunUserFolder(int argc, char** argv) {
    bool game = false;
    std::string user, data;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (!TakesValue(arg) || i + 1 >= argc) continue;
        if (arg == "--game") game = true;
        if (arg == "--user") user = argv[i + 1];
        if (arg == "--data") data = argv[i + 1];
        ++i;
    }
    return game && data.empty() ? user : std::string();
}

// Opens the log file (platform/log_file.h, logs/launcher.log) in the data folder's logs/: --data's folder, else, for a
// --game run with --user, that folder's logs/ (so a test run's lines stay out of the player's own log), else the
// per-user one (SDL's pref path, as ChooseFromDataFolder finds it); when that cannot be made, in the temporary folder.
// stderr's first line names it.
void OpenLog(int argc, char** argv, const std::string& dataDir) {
    const std::string firstLine = std::string(tpw::ui::kProductNameWithVersion) + " (build: " + TPW_LAUNCHER_BUILD + ")";
    std::filesystem::path folder;
    std::string why;
    const std::string gameUser = GameRunUserFolder(argc, argv);
    if (!dataDir.empty()) {
        folder = std::filesystem::path(dataDir) / "logs";
    } else if (!gameUser.empty()) {
        folder = std::filesystem::path(gameUser) / "logs";
    } else if (char* pref = SDL_GetPrefPath("", tpw::ui::kDataFolderName)) {
        folder = std::filesystem::path(pref) / "logs";
        SDL_free(pref);
    } else {
        why = std::string("no per-user folder: ") + SDL_GetError();
    }
    if (!folder.empty() && tpw::OpenLogFile(folder, firstLine, argc, argv, why)) {
        tpw::PrintLine("log: ", tpw::LogFilePath().c_str());
        return;
    }
    std::error_code ec;
    const std::filesystem::path temp = std::filesystem::temp_directory_path(ec) / tpw::ui::kDataFolderName / "logs";
    std::string tempWhy;
    if (!ec && tpw::OpenLogFile(temp, firstLine, argc, argv, tempWhy)) {
        tpw::PrintLine("log: ", tpw::LogFilePath().c_str());
        tpw::LogRawF("launcher: the log file is in the temporary folder: the data folder's logs/ cannot be used (%s)",
                     why.c_str());
        return;
    }
    tpw::LogRawF("launcher: no log file this run (%s; %s)\n", why.c_str(),
                 ec ? ec.message().c_str() : tempWhy.c_str());
}

// ---- the launcher's window and its data folder (launcher-design section 4: assets/{us,eur,gold}, saves/{us,eur},
// launcher.ini)

// Copies an edition's saves from the folder earlier builds used into the data folder's saves/us or saves/eur, once:
// only while that folder does not exist yet. The folders looked at, in this order, are SDL's pref path for
// "tpw-decomp" ("Theme Park World" or "Theme Park World UK") and the data folder this launcher was first called
// "Midway" (its saves/us or saves/eur); the first one that exists is used. The old folder is left as it was. SDL's pref
// path is <base>/<app>/ without an organisation and <base>/<org>/<app>/ with one, on every system, so the old folders
// are found beside the launcher's own.
void AdoptOldSaves(const std::filesystem::path& prefPath, const std::filesystem::path& saves, bool us) {
    std::error_code ec;
    if (std::filesystem::exists(saves, ec)) return;
    std::filesystem::path base = prefPath;
    if (!base.has_filename()) base = base.parent_path();   // the pref path ends in a separator
    const std::filesystem::path parent = base.parent_path();
    const std::filesystem::path candidates[] = {
        parent / "tpw-decomp" / (us ? "Theme Park World" : "Theme Park World UK"),
        parent / "Midway" / "saves" / (us ? "us" : "eur"),
    };
    for (const std::filesystem::path& old : candidates) {
        if (!std::filesystem::is_directory(old, ec)) continue;
        std::filesystem::create_directories(saves.parent_path(), ec);
        std::filesystem::copy(old, saves, std::filesystem::copy_options::recursive, ec);
        if (ec) tpw::Log("saves: could not copy \"%s\" to \"%s\": %s", tpw::PathText(old).c_str(), tpw::PathText(saves).c_str(), ec.message().c_str());
        else tpw::Log("saves: copied from \"%s\" (the folder earlier builds used; it is left as it was)", tpw::PathText(old).c_str());
        return;
    }
}

// The application menu's title (the bold name beside the Apple menu): "Sim Theme Park" for the US edition, "Theme Park
// World" for the European one, so the menu bar names the game being played rather than the launcher (the maintainer, 2026-10-22);
// while the launcher's own window is up, the launcher's name with its version (kProductNameWithVersion, the maintainer, 2026-10-23).
// Set through the Objective-C runtime (as platform/window.cpp sends orderBack:) on the menu SDL made when its video
// started: [[[[NSApp mainMenu] itemAtIndex:0] submenu] setTitle:]. Nothing is created here: without a running
// NSApplication (the --play path, whose video starts later in the game's own window code) the title is left alone and
// the log says why; creating NSApplication this early would come before SDL's own application class. The Dock's,
// Cmd-Tab's and Force Quit's names are not set here: Cmd-Tab and Force Quit take CFBundleName from the Info.plist of the
// application bundle the process runs from, and the Dock names that bundle: the launcher's own (launcher/app_bundle.h,
// "STP/TPW Launcher") while the launcher's window is up, the game's ("Sim Theme Park" or "Theme Park World") once the
// window's Play has started the game as the application of its own (launcher/game_app.h). The Dock's icon is
// launcher/app_icon.h for the launcher and the game bundle's own .icns for the game.
void NameAppMenu(const char* name) {
#if defined(__APPLE__)
    const char* reason = nullptr;
    void** appVar = reinterpret_cast<void**>(dlsym(RTLD_DEFAULT, "NSApp"));
    void* app = appVar != nullptr ? *appVar : nullptr;
    using SendId = void* (*)(void*, SEL);
    using SendIndex = void* (*)(void*, SEL, long);
    using SendCount = long (*)(void*, SEL);
    using SendText = void* (*)(void*, SEL, const char*);
    using SendSet = void (*)(void*, SEL, void*);
    using SendUtf8 = const char* (*)(void*, SEL);
    void* menu = nullptr;
    void* item = nullptr;
    void* submenu = nullptr;
    void* title = nullptr;
    void* stringClass = reinterpret_cast<void*>(objc_getClass("NSString"));
    if (app == nullptr) reason = "no application yet: the game's window starts it later";
    else if ((menu = reinterpret_cast<SendId>(objc_msgSend)(app, sel_registerName("mainMenu"))) == nullptr)
        reason = "the application has no main menu";
    else if (reinterpret_cast<SendCount>(objc_msgSend)(menu, sel_registerName("numberOfItems")) < 1)
        reason = "the main menu is empty";
    else if ((item = reinterpret_cast<SendIndex>(objc_msgSend)(menu, sel_registerName("itemAtIndex:"), 0)) == nullptr)
        reason = "the main menu has no first item";
    else if ((submenu = reinterpret_cast<SendId>(objc_msgSend)(item, sel_registerName("submenu"))) == nullptr)
        reason = "the first menu item has no submenu";
    else if (stringClass == nullptr ||
             (title = reinterpret_cast<SendText>(objc_msgSend)(stringClass, sel_registerName("stringWithUTF8String:"),
                                                               name)) == nullptr)
        reason = "no NSString for the name";
    if (reason != nullptr) {
        tpw::Log("app name: not changed (%s)", reason);
        return;
    }
    reinterpret_cast<SendSet>(objc_msgSend)(submenu, sel_registerName("setTitle:"), title);
    void* now = reinterpret_cast<SendId>(objc_msgSend)(submenu, sel_registerName("title"));
    const char* text = now != nullptr ? reinterpret_cast<SendUtf8>(objc_msgSend)(now, sel_registerName("UTF8String")) : nullptr;
    if (text != nullptr && std::strcmp(text, name) == 0) tpw::Log("app name: %s", name);
    else tpw::Log("app name: not changed (the menu kept \"%s\")", text != nullptr ? text : "");
#elif defined(_WIN32)
    tpw::Log("app name: not changed (Windows has no menu bar for it: the taskbar and the Task Manager name the program "
             "after its version resource; port_CONTRIBUTING.md, \"The game's own process\")");
    (void)name;
#else
    tpw::Log("app name: not changed (only the macOS menu bar has one)");
    (void)name;
#endif
}

// The launcher's settings kept on Play and when the window closes (launcher_ui.h KeepSettings), with the Mods box's
// switches: "0" (off) is kept too.
#ifdef TPW_PORT_FIX
// A content mod's folder (mod.json's "content"): assets/<content> in the data folder, which the player's own disc is
// converted into. Empty for a mod without content.
std::filesystem::path ModContentFolder(const tpw::ui::ImporterBackend& backend, const tpw::mods::Mod& mod) {
    if (mod.content.empty()) return {};
    return std::filesystem::path(backend.DataFolder()) / "assets" / mod.content;
}

// Whether a mod can be on: one without content always, a content mod once its folder holds its content (the Mods box
// shows it locked until then): a ride for the PlayStation rides (platform/content_overlay.h), the stamp and all three
// worlds for the Theme Park Inc worlds (platform/tpi_content.h), the converter's stamp for the PS2's models
// (assets/ps2_convert.h).
bool ModContentReady(const tpw::ui::ImporterBackend& backend, const tpw::mods::Mod& mod) {
    if (mod.content.empty()) return true;
    if (mod.content == "tpi") return tpw::TpiContentReady(ModContentFolder(backend, mod));
    if (mod.content == "ps2")
        return tpw::assets::ReadPs2ConverterStamp(backend.DataFolder()) == tpw::assets::kPs2ConverterVersion;
    return !tpw::FindContentRides(ModContentFolder(backend, mod)).empty();
}

// A content mod's content as the Game data box names it: the PlayStation rides' titles, or the Theme Park Inc worlds'.
std::vector<std::string> ModContentNames(const tpw::ui::ImporterBackend& backend, const tpw::mods::Mod& mod) {
    if (mod.content == "tpi") return tpw::FindTpiWorlds(ModContentFolder(backend, mod));
    if (mod.content == "ps2") return {};
    std::vector<std::string> names;
    for (const tpw::ContentRide& ride : tpw::FindContentRides(ModContentFolder(backend, mod)))
        names.push_back(!ride.title.empty() ? ride.title : ride.folder.substr(ride.folder.find_last_of('/') + 1));
    return names;
}

// The Mods box's line under a content mod until then: what unlocks it, on one line of the box. ps1 is the content made
// by converting a PlayStation disc (platform/content_overlay.h), tpi the one made by converting a Theme Park Inc disc or
// its installed folder (platform/tpi_content.h).
std::string ModLockedText(const tpw::mods::Mod& mod) {
    return tpw::ui::ContentModLockedText(mod.content);
}
#endif

#ifdef TPW_PORT_FIX
// The mods as a saved park's record knows them (include/SavedMods.h): each one's numbers in the list of tpw-mods
// (NUMBERS.md) and whether it is on, which `on` says.
void TellSavedMods(const tpw::ui::ImporterBackend& backend, const std::vector<const tpw::mods::Mod*>& on) {
    savedmods::gMods.clear();
    for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) {
        savedmods::Mod known;
        known.id = mod.id;
        known.name = mod.name;
        known.version = mod.version;
        known.level = static_cast<uint8_t>(mod.saves);
        known.state = std::find(on.begin(), on.end(), &mod) != on.end() ? savedmods::State::kOn
                      : ModContentReady(backend, mod)                   ? savedmods::State::kOff
                                                                        : savedmods::State::kNoFiles;
        for (const tpw::mods::NumberClaim& claim : tpw::mods::Numbers())
            if (claim.owner == mod.id) known.numbers.push_back({claim.kind == tpw::mods::NumberKind::kType, claim.first, claim.last});
        if (mod.content == "tpi") known.inPark = [] { return tpw::TpiWorldInPlay(); };
        savedmods::gMods.push_back(known);
    }
    savedmods::gModsKnown = true;
}

// A refused park's mods, noted in launcher.ini for the launcher's offer (held_park.h). A park refused for other things
// leaves the note of an earlier one as it is.
std::string gHeldParkPrefPath;
void NoteHeldPark(const savedmods::Refused& refused) {
    tpw::launcher::HeldPark park;
    for (const savedmods::Missing& mod : refused.mods) {
        if (mod.state == savedmods::State::kNotHere) park.absent.push_back(mod.name);
        else park.mods.push_back(mod.id);
    }
    park.goldRides = refused.goldRides;
    park.others = refused.others;
    if (park.Empty()) return;
    std::string err;
    if (!tpw::ui::ImporterBackend::SaveIniExtra(gHeldParkPrefPath, tpw::launcher::kHeldParkKey, tpw::launcher::HeldParkValue(park), err))
        tpw::Log("mods: cannot note the refused park for the launcher: %s", err.c_str());
}

// tpw-port #125's two switches for a driver the Mac's does not behave like (PortGroundPad.h, PortGlErrors.h): set by hand
// in launcher.ini or the environment, never in the launcher's Settings, read once at the start of a game. The environment
// wins over launcher.ini.
constexpr const char* kGroundPadKey = "ground_pad_nearer";
constexpr const char* kGroundPadVariable = "TPW_GROUND_PAD_NEARER";
constexpr const char* kGlErrorsKey = "gl_error_drain";
constexpr const char* kGlErrorsVariable = "TPW_GL_ERROR_DRAIN";
std::string gGroundPadIni, gGlErrorsIni;   // launcher.ini's values, kept by ChooseFromDataFolder

void LogGlErrorTaken(uint32_t error, int32_t taken) {
    tpw::Log("gl_error_drain: OpenGL error 0x%04x was pending before a texture bind (%d so far%s)", error, taken,
             taken == tpw::glerrors::kLogged ? "; no more are logged" : "");
}

void SetDriverSwitches() {
    const char* const padVariable = std::getenv(kGroundPadVariable);
    const bool padFromVariable = padVariable != nullptr && *padVariable != 0;
    const std::string pad = padFromVariable ? padVariable : gGroundPadIni;
    tpw::groundpad::nearerSteps = static_cast<float>(tpw::groundpad::StepsSetting(pad.c_str()));
    if (tpw::groundpad::nearerSteps > 0.0f)
        tpw::Log("ground_pad_nearer: the bases of rides and shops are drawn %d depth steps nearer than the ground (%s)",
                 static_cast<int>(tpw::groundpad::nearerSteps), padFromVariable ? kGroundPadVariable : "launcher.ini");
    else if (!pad.empty() && pad != "0")
        tpw::Log("ground_pad_nearer: %s=%s is not 0 to %d; off", padFromVariable ? kGroundPadVariable : kGroundPadKey,
                 pad.c_str(), static_cast<int>(tpw::groundpad::kMostSteps));
    const char* const errorsVariable = std::getenv(kGlErrorsVariable);
    const bool errorsFromVariable = errorsVariable != nullptr && *errorsVariable != 0;
    const std::string errors = errorsFromVariable ? errorsVariable : gGlErrorsIni;
    tpw::glerrors::drain = errors == "1";
    tpw::glerrors::log = LogGlErrorTaken;
    if (tpw::glerrors::drain)
        tpw::Log("gl_error_drain: OpenGL errors pending before a texture bind are taken first and the first %d logged (%s)",
                 static_cast<int>(tpw::glerrors::kLogged), errorsFromVariable ? kGlErrorsVariable : "launcher.ini");
    else if (!errors.empty() && errors != "0")
        tpw::Log("gl_error_drain: %s=%s is not 0 or 1; off", errorsFromVariable ? kGlErrorsVariable : kGlErrorsKey,
                 errors.c_str());
}
#endif

void KeepLauncherSettings(const tpw::ui::ImporterBackend& backend, const std::string& prefPath) {
    std::vector<std::string> more;
#ifdef TPW_PORT_FIX
    for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) more.push_back(tpw::mods::Key(mod));
    more.push_back(kGroundPadKey);   // tpw-port #125's switches, set by hand
    more.push_back(kGlErrorsKey);
#endif
    tpw::ui::KeepSettings(backend, prefPath, more);
}

// The game's window, made (platform/handoff.h SetGameWindowMadeHook): the game's icon (icon.png in the data folder, or the
// stand-in), and on Windows, in the game's own process, the game's taskbar identity (game_app.h TagGameWindow). A Mac's
// game bundle carries its icon itself.
void DressGameWindow(SDL_Window* window) {
    tpw::launcher::ApplyAppIcon(gGameIconFolder, window);
#if defined(_WIN32)
    if (!tpw::launcher::CurrentGameBundle().empty()) tpw::launcher::TagGameWindow(window, gGameUs);
#endif
}

// --game-app-test us|eur: the window's Play's hand-over (launcher/game_app.h) without a game, which CI has no discs for.
// The launcher's side starts the game's own process as Play does, waits for its window as Play does and exits (0 when
// the window came up); the game's side (--from-launcher, which the launcher adds) opens a bare window named after the
// game, dressed as the game's is (DressGameWindow), for --frames passes, then reads "Back to the launcher after
// playing" as the game does, so main opens the launcher again after it as after a game.
int GameAppTest(const tpw::Config& config, const std::string& dataDir, const std::string& edition) {
    if (edition != "us" && edition != "eur") {
        tpw::LogRawF("launcher: %s wants us or eur: %s\n", tpw::launcher::kGameAppTestOption, edition.c_str());
        return 2;
    }
    const bool us = edition == "us";
    std::string prefPath = dataDir;
    if (prefPath.empty()) {
        if (char* pref = SDL_GetPrefPath("", tpw::ui::kDataFolderName)) {
            prefPath = pref;
            SDL_free(pref);
        }
    }
    tpw::ui::ImporterBackend backend(prefPath);
    std::string err;
    if (prefPath.empty() || !backend.Open(err)) {
        tpw::LogRawF("launcher: game app test: the data folder \"%s\" cannot be used: %s\n", prefPath.c_str(), err.c_str());
        return 1;
    }
#if defined(__APPLE__) || defined(_WIN32)
    if (gFromLauncher.empty()) {
        tpw::launcher::GameApp app;
        std::string why;
        if (!tpw::launcher::StartGameApp(gArgc, gArgv, us, edition, backend.DataFolder(), !config.background, app, why)) {
            tpw::Log("game app test: %s not started (%s)", tpw::launcher::GameAppName(us), why.c_str());
            return 1;
        }
        tpw::Log("game app test: %s started as %s (process %d; %s)", tpw::launcher::GameAppName(us), app.bundle.c_str(),
                 app.pid, app.made.c_str());
        const auto opened = std::chrono::steady_clock::now();
        bool up = true;
        while (!tpw::launcher::GameAppFinishedLaunching(app)) {
            if (std::chrono::steady_clock::now() - opened > std::chrono::seconds(30)) {
                up = false;
                break;
            }
            SDL_Delay(16);
        }
        tpw::Log("game app test: %s, %.0f ms after it was started; the launcher closes",
                 up ? "the game's window is up" : "the game's window is still not up after 30 s",
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - opened).count());
        tpw::launcher::ReleaseGameApp(app);
        return up ? 0 : 1;
    }
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        tpw::Log("game app test: no video (%s)", SDL_GetError());
        return 1;
    }
    gGameIconFolder = backend.DataFolder();
    gGameUs = us;
    SDL_Window* window = SDL_CreateWindow(tpw::launcher::GameAppName(us), 800, 600, SDL_WINDOW_HIDDEN);
    if (window == nullptr) {
        tpw::Log("game app test: no window (%s)", SDL_GetError());
        return 1;
    }
    DressGameWindow(window);
    SDL_ShowWindow(window);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    const int passes = config.maxFrames > 0 ? config.maxFrames : 300;
    int pass = 0;
    for (bool quit = false; pass < passes && !quit; ++pass) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = true;
        if (renderer != nullptr) {
            SDL_SetRenderDrawColor(renderer, 0x2e, 0x7d, 0x32, 0xff);
            SDL_RenderClear(renderer);
            SDL_RenderPresent(renderer);
        }
        SDL_Delay(16);
    }
    gReopenLauncher = backend.Setting(tpw::ui::kBackToLauncherKey) == "1";
    tpw::Log("game app test: the game's window \"%s\" was up for %d passes; back to the launcher after playing: %s",
             tpw::launcher::GameAppName(us), pass, gReopenLauncher ? "on" : "off");
    if (renderer != nullptr) SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return 0;
#else
    (void)config;
    (void)us;
    tpw::Log("game app test: the game plays in the launcher's process on this system (launcher/game_app.h)");
    return 1;
#endif
}

// The Settings box's Language for `edition` (launcher_ui.h LanguageKey), as the window's Play hands it on: the kept one
// while the data folder still offers it (LanguageChoices), else empty, the edition's own; that fallback is logged.
std::string SettingsLanguage(const tpw::ui::ImporterBackend& backend, tpw::assets::Edition edition) {
    const char* key = tpw::ui::LanguageKey(edition);
    const std::string kept = backend.Setting(key);
    const std::vector<tpw::ui::LanguageChoice> choices = tpw::ui::LanguageChoices(edition, backend.Languages());
    const int i = tpw::ui::LanguageChoiceIndex(choices, kept);
    if (i > 0) return choices[static_cast<size_t>(i)].name;
    if (!kept.empty() && kept != choices[0].name)
        tpw::Log("language: launcher.ini's %s=%s is not in the data folder now (or not complete); the edition's own, %s, "
                 "is used", key, kept.c_str(), choices[0].name.c_str());
    return {};
}

// The game's description tables, by the .sam files it reads with each (World.cpp, TPGlobals.cpp, RideDB.cpp,
// FS_MasterSave.cpp, ChallengeHQ.cpp, AdvisorScoring.cpp), for the edited files' read check (assets/sam_check.h).
void RegisterSamTables() {
    static_assert(sizeof(tpw::assets::SamRow) == sizeof(BalanceDescription), "a SamRow is a BalanceDescription");
    auto add = [](std::initializer_list<const char*> names, const BalanceDescription* rows, size_t count) {
        for (const char* name : names)
            tpw::assets::SetSamTable(name, reinterpret_cast<const tpw::assets::SamRow*>(rows), count);
    };
    add({"standard.sam", "easy_standard.sam", "online_standard.sam"}, gMainBalanceDescriptions,
        std::size(gMainBalanceDescriptions));
    add({"global.sam"}, gGlobalParkDataBalanceDescriptions, std::size(gGlobalParkDataBalanceDescriptions));
    add({"hoardings.sam", "endhoardings.sam"}, gHoardingsBalanceDescriptions, std::size(gHoardingsBalanceDescriptions));
    add({"sound.sam"}, gSoundBalanceDescriptions, std::size(gSoundBalanceDescriptions));
    add({"online.sam", "onlineoverride.sam"}, gOnlineBalanceDescriptions, std::size(gOnlineBalanceDescriptions));
    add({"low.sam", "med.sam", "high.sam"}, gOptionsBalanceDescriptions, std::size(gOptionsBalanceDescriptions));
    add({"_resolution.sam"}, gResolutionBalanceDescriptions, std::size(gResolutionBalanceDescriptions));
    add({"challenges.sam"}, gChallengeBalanceDescriptions, std::size(gChallengeBalanceDescriptions));
    add({"coaster.sam"}, gCoasterBalanceDescriptions, std::size(gCoasterBalanceDescriptions));
    add({"rides.sam", "shops.sam", "sideshow.sam", "features.sam", "upgrades.sam", "online_rides.sam"},
        gRideBalanceDescriptions, std::size(gRideBalanceDescriptions));
    add({"advisor.sam"}, gAdvisorBalanceDescriptions, std::size(gAdvisorBalanceDescriptions));
    tpw::launcher::RegisterSamOriginals();   // the originals a damaged .sam is repaired from (sam_originals.h)
}

// The .sam files kept as the player's edit (assets/importer.h EditedFiles), one line each.
void LogEditedFiles(const char* tag, const tpw::ui::ImportBackend& backend) {
    for (tpw::assets::Edition edition : {tpw::assets::kEditionUs, tpw::assets::kEditionEur}) {
        for (const tpw::assets::EditedFile& file : backend.EditedFiles(edition)) {
            std::string read = file.unreadableLine > 0
                                   ? "line " + std::to_string(file.unreadableLine) + " can't be read (the game stops there)"
                                   : "the game reads it to the end";
            tpw::Log("%s: edited %s/%s: %s; %s", tag, tpw::assets::EditionName(edition), file.dest.c_str(), read.c_str(),
                     file.original ? "the original is kept" : "no original kept yet (drop the disc again)");
        }
    }
}

#if defined(__APPLE__)
// The Settings box's "Fill Around Camera" is on and its hint counts in this run (ChooseFromDataFolder): a full-screen
// start takes the screen's own shape (LauncherMain).
bool gFillNotch = false;
#endif

// No --game: the edition comes from the data folder, through the launcher's window or --play. Fills in the game
// folder, the edition, the user folder, the packs and the language (each unless an option named it already) and
// returns -1 to start the game; any other value is the launcher's exit code (0 when the window was closed).
int ChooseFromDataFolder(tpw::Config& config, std::filesystem::path& packs,
                         std::filesystem::path& languageRoot, std::string& language, const std::string& dataDir,
                         const std::string& play, bool rendererGiven) {
    std::string prefPath = dataDir;
    if (prefPath.empty()) {
        char* pref = SDL_GetPrefPath("", tpw::ui::kDataFolderName);
        if (pref == nullptr) {
            tpw::LogRawF("launcher: no per-user folder for the launcher's data: %s\n", SDL_GetError());
            return 1;
        }
        prefPath = pref;
        SDL_free(pref);
    }
    tpw::ui::ImporterBackend backend(prefPath);
    backend.SetLog([](const char* line) { tpw::Log("%s", line); });
    std::string err;
    const auto openStart = std::chrono::steady_clock::now();
    if (!backend.Open(err)) {
        tpw::LogRawF("launcher: the data folder (launcher.ini in \"%s\") cannot be used: %s\n", prefPath.c_str(),
                     err.c_str());
        return 1;
    }
    {   // the startup check (assets/importer.h OpenCheck): what it compared, rehashed and removed, and how long it took
        const double ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - openStart).count();
        const tpw::assets::OpenCheck check = backend.importer()->LastOpenCheck();
        if (!check.hadRecord)
            tpw::Log("data folder opened in %.1f ms; startup check: no record yet, written for %llu files", ms,
                     static_cast<unsigned long long>(check.checked));
        else
            tpw::Log("data folder opened in %.1f ms; startup check: %llu files compared, %llu rehashed, %llu removed", ms,
                     static_cast<unsigned long long>(check.checked), static_cast<unsigned long long>(check.rehashed),
                     static_cast<unsigned long long>(check.Removed()));
        if (check.Removed() > 0) tpw::Log("startup check: %s", check.Notice().c_str());
        if (!check.edited.empty()) tpw::Log("startup check: %s", check.Kept().c_str());
        LogEditedFiles("startup check", backend);
    }
#ifdef TPW_PORT_FIX
    // The PlayStation rides converted by an older converter (launcher/ps1_refresh.h): converted again from the disc the
    // importer remembered, before the window reads the mods' rides and before the game's folder is laid out. The Theme
    // Park Inc worlds the same (launcher/tpi_refresh.h), from the remembered disc or installed folder. Once per content.
    {
        bool ps1Done = false, tpiDone = false;
        for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) {
            const std::filesystem::path dataRoot = std::filesystem::u8path(backend.DataFolder());
            if (mod.content == "ps1" && !ps1Done) {
                ps1Done = true;
                const tpw::launcher::Ps1Refresh done = tpw::launcher::RefreshPs1Rides(
                    ModContentFolder(backend, mod), dataRoot, backend.IniExtra(tpw::assets::kPs1DiscPathKey),
                    backend.IniExtra(tpw::assets::kPs1DiscSha256Key),
                    [&dataRoot](const std::string& path, std::string& reason) {
                        std::shared_ptr<tpw::assets::Blob> blob = tpw::assets::OpenFileBlob(path, reason);
                        if (!blob) return false;
                        tpw::assets::Ps1Disc disc;
                        if (tpw::assets::RecognisePs1(blob, disc, reason) != tpw::assets::Ps1Status::Supported) {
                            if (reason.empty()) reason = "not a supported PlayStation disc any more";
                            return false;
                        }
                        return tpw::assets::ConvertPs1(disc, dataRoot, reason);
                    });
                if (!done.line.empty()) tpw::Log("%s", done.line.c_str());
            } else if (mod.content == "tpi" && !tpiDone) {
                tpiDone = true;
                const tpw::launcher::TpiRefresh done = tpw::launcher::RefreshTpiWorlds(
                    ModContentFolder(backend, mod), dataRoot, backend.IniExtra(tpw::assets::kTpiDiscPathKey),
                    backend.IniExtra(tpw::assets::kTpiDiscSha256Key),
                    [&dataRoot](const std::string& path, std::string& reason) {
                        return tpw::assets::ConvertTpiFromPath(path, dataRoot, reason);
                    });
                if (!done.line.empty()) tpw::Log("%s", done.line.c_str());
            }
        }
    }
#endif
    tpw::ui::LaunchChoice choice;
    if (!play.empty()) {
        tpw::assets::EditionFromName(play.c_str(), choice.edition);   // one of the four the option takes
        choice.skipIntro = backend.Setting(tpw::ui::kSkipIntroKey) == "1";
        // the tiles' Gold Edition switch, as the window's Play reads it: on while the Gold data is there and not switched off
        choice.gold = backend.Status(tpw::assets::kEditionGold).unlocked &&
                      backend.Setting(tpw::ui::GoldKey(choice.edition)) != "0";
        const tpw::assets::EditionStatus status = backend.Status(choice.edition);
        if (!status.unlocked) {
            tpw::LogRawF(
                         "launcher: --play %s: %zu of %zu required files of that edition are in \"%s\"\n"
                         "launcher: open the launcher without --game and --play, and drop your discs on its window\n",
                         play.c_str(), status.requiredPresent, status.required, backend.DataFolder().c_str());
            return 1;
        }
        // The launcher window's Play in the game's own process (--from-launcher): its "Back to the launcher after
        // playing" as the window would have read it; the window's Play already kept the choice in launcher.ini.
        if (!gFromLauncher.empty()) choice.backToLauncher = backend.Setting(tpw::ui::kBackToLauncherKey) == "1";
        else backend.SetLastChoice(tpw::assets::EditionName(choice.edition), err);
        // the Settings box's Language, as the window's Play reads it (a Mac's game application is started this way)
        choice.language = SettingsLanguage(backend, choice.edition);
        tpw::launcher::BeginStartup(backend, choice.edition);
    } else {
        // The window opens where the game's would: on the --display screen, behind the others with --background.
        tpw::ui::WindowPlacement placement;
        placement.background = config.background;
        placement.maxFrames = config.maxFrames;   // --frames, --dump-frames, --dump-every, --dump-limit: the window's too
        placement.dumpDir = tpw::PathText(config.dumpFramesDir);
        placement.dumpEvery = config.dumpEvery;
        placement.dumpLimit = config.dumpLimit;
        placement.clicks = tpw::launcher::gWindowClicks;   // --window-click
        placement.wheels = tpw::launcher::gWindowWheels;   // --window-wheel
        placement.drops = tpw::launcher::gWindowDrops;     // --window-drop
        placement.width = tpw::launcher::gWindowWidth;     // --window-size
        placement.height = tpw::launcher::gWindowHeight;
        // The window's report lines and its screens go to the log file too; its About box shows the logs folder.
        placement.log = [](const char* line) { tpw::LogRaw(line); };
        placement.videoStarted = [] { tpw::LogDisplayOnce(); };
        // While the launcher window is up the menu bar names it with its version; Play renames it after the game below.
        placement.windowShown = [] { NameAppMenu(tpw::ui::kProductNameWithVersion); };
        // The Dock's (taskbar's) icon: the game's own from the data folder once a disc was imported (launcher/app_icon.h).
        // Once it may have changed, the icon of the application or shortcut the installer made too (not at the start,
        // which the last install or update wrote it for: an .icns takes a tenth of a second or more to make).
        placement.windowIcon = [](SDL_Window* window, const char* dataFolder, bool changed) {
            tpw::launcher::ApplyAppIcon(dataFolder, window);
            if (changed) tpw::launcher::RefreshInstalledIcon(dataFolder);
        };
        placement.programFolder = tpw::launcher::ProgramFolder();   // the update check: where install.sh put the launcher
        if (!tpw::LogFilePath().empty()) placement.logsFolder = std::filesystem::path(tpw::LogFilePath()).parent_path().u8string();   // UTF-8: SDL_OpenURL takes it
        placement.showLogs = [](const std::string& logsFolder) {
            const std::filesystem::path file = std::filesystem::u8path(logsFolder) / tpw::kLogFileName;
            std::error_code ec;
            return std::filesystem::is_regular_file(file, ec) && tpw::RevealFile(file);
        };
        placement.exportLogs = [](const std::string& logsFolder) {
            // The log file's runs (the game's own process's too), newest first, scrubbed again, in one file in Downloads
            // (platform/log_export.h).
            tpw::ExportProgram program;
            program.version = tpw::ui::kLauncherVersion;
            program.firstLine = std::string(tpw::ui::kProductNameWithVersion) + " (build: " + TPW_LAUNCHER_BUILD + ")";
            const tpw::LogExportResult done =
                tpw::ExportLogs(std::filesystem::u8path(logsFolder) / tpw::kLogFileName, tpw::DownloadsFolder(), std::time(nullptr),
                                program);
            tpw::LogFileF("export logs: %s", done.ok ? done.file.u8string().c_str() : done.message.c_str());
            tpw::ui::LogsExport shown;
            shown.ok = done.ok;
            shown.message = done.message;
            shown.folder = done.folder.u8string();
            return shown;
        };
#ifdef TPW_PORT_FIX
        static_assert(static_cast<int>(tpw::ui::ModSaves::kPermanent) == static_cast<int>(tpw::mods::SaveLevel::kPermanent) &&
                          static_cast<int>(tpw::ui::ModSaves::kNeedsMod) == static_cast<int>(tpw::mods::SaveLevel::kNeedsMod),
                      "the window's levels are the catalog's, in its order");
        // The header's Mods button: the build's mods (platform/mods.h's catalog, none in a build without a mods folder).
        placement.mods = true;
        placement.modsReader = [&backend] {
            std::vector<tpw::ui::ModRow> rows;
            for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) {
                tpw::ui::ModRow row;
                row.id = mod.id;
                row.name = mod.name;
                row.version = mod.version;
                row.author = mod.author;
                row.text = mod.text;
                row.category = mod.category;
                row.summary = mod.summary;
                row.editions[0] = (mod.editions & tpw::mods::kUs) != 0;
                row.editions[1] = (mod.editions & tpw::mods::kEuropean) != 0;
                row.editions[2] = (mod.editions & tpw::mods::kGold) != 0;
                row.saves = static_cast<tpw::ui::ModSaves>(mod.saves);
                row.conflicts = mod.conflicts;
                row.content = mod.content;
                // A content mod's rides (or the Theme Park Inc worlds), read once: the Game data box names them, and the
                // content not being whole keeps the mod locked (ModContentReady).
                if (!mod.content.empty()) {
                    row.rides = ModContentNames(backend, mod);
                    if (!ModContentReady(backend, mod)) row.locked = ModLockedText(mod);
                    // Content an older converter wrote (launcher/ps1_refresh.h, tpi_refresh.h): the home asks for the
                    // disc again.
                    if (mod.content == "ps1")
                        row.stale = tpw::launcher::Ps1RidesStale(ModContentFolder(backend, mod),
                                                                 std::filesystem::u8path(backend.DataFolder()));
                    else if (mod.content == "tpi")
                        row.stale = tpw::launcher::TpiWorldsStale(ModContentFolder(backend, mod),
                                                                  std::filesystem::u8path(backend.DataFolder()));
                }
                rows.push_back(row);
            }
            return rows;
        };
        // The Settings box's Game options: the files the game keeps its Options panel's settings in, for each edition as
        // the game would run it below. --resolution and --aspect are one start's and are not shown or saved here.
        placement.gameSettings = true;
        placement.gameSource.sizes = PortGameSizeRules(kDefaultResolution, [] {
            static int shape = -1;
            if (shape >= 0) return shape;
            int wide = 0, high = 0;
            shape = 0;
            if (ScreenAspect(wide, high))
                for (int i = 0; i < kUISizeShapeCount; ++i)
                    if (kUISizeShapes[i].mWide == wide && kUISizeShapes[i].mHigh == high) shape = i;
            return shape;
        }, [] {
            static tpw::ui::GameSize screen;
            if (screen.width == 0) ScreenPixels(screen.width, screen.height);
            return screen;
        });
        placement.gameSource.userFolder = [&backend, &prefPath, given = config.userDir](int edition) {
            if (!given.empty()) return given;
            const std::filesystem::path saves = std::filesystem::path(backend.DataFolder()) / "saves" / (edition == 0 ? "us" : "eur");
            AdoptOldSaves(prefPath, saves, edition == 0);   // before anything is written there: it needs no such folder yet
            return saves;
        };
        // sound.sam as the game finds it: the user folder's before the game folder's (FindHostPath).
        placement.gameSource.soundSam = [&backend, userFolder = placement.gameSource.userFolder](int edition) {
            std::error_code ec;
            std::filesystem::path file = userFolder(edition) / "data" / "sound.sam";
            if (std::filesystem::exists(file, ec)) return file;
            for (const tpw::assets::Edition one : {edition == 0 ? tpw::assets::kEditionUs : tpw::assets::kEditionEur,
                                                   edition == 0 ? tpw::assets::kEditionUsPc : tpw::assets::kEditionEurPc}) {
                file = std::filesystem::path(backend.importer()->GameFolder(one)) / "data" / "sound.sam";
                if (std::filesystem::exists(file, ec)) return file;
            }
            return std::filesystem::path();
        };
#endif
        if (!config.display.empty()) {
            if (config.background) {   // before SDL's video starts, as the game's window sets them
                SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
                SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
            }
            // Video stays started (the window and then the game use it; display numbers hold while it runs).
            if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
                tpw::LogDisplayOnce();
                placement.display = tpw::ChosenDisplay();
            }
        }
        const tpw::ui::WindowOutcome outcome = tpw::launcher::OpenLauncherWindow(backend, choice, err, placement);
        if (outcome == tpw::ui::WindowOutcome::Quit) KeepLauncherSettings(backend, prefPath);
        switch (outcome) {
            case tpw::ui::WindowOutcome::Quit: return 0;
            case tpw::ui::WindowOutcome::Failed:
                tpw::LogRawF("launcher: the launcher's window failed: %s\n", err.c_str());
                return 1;
            case tpw::ui::WindowOutcome::Play: break;
        }
        // The window's Play took the Language from the same list; a kept one it no longer offers is logged here.
        if (choice.language.empty()) SettingsLanguage(backend, choice.edition);
    }
    // "Skip the intro films" is as --no-movies; "Back to the launcher after playing" opens the launcher again when a
    // game started from its window quits (ReopenLauncher).
    KeepLauncherSettings(backend, prefPath);
#if defined(__APPLE__) || defined(_WIN32)
    // The window's Play: the game plays as an application of its own, "Sim Theme Park" or "Theme Park World"
    // (launcher/game_app.h; port_CONTRIBUTING.md, "The game's own process"), so the Dock, Cmd-Tab and Force Quit (the
    // taskbar, Alt+Tab and the Task Manager) name the game. This process opens it, keeps its Starting screen up until the
    // game's application has started (on Windows, until its window is shown) and exits; the game's own log file takes it
    // from there. Only when the bundle (the game's program) cannot be made or started does the game play in this process.
    if (play.empty()) {
        const bool usApp = tpw::assets::IsUsGame(choice.edition);
        tpw::launcher::GameApp app;
        std::string why;
        if (tpw::launcher::StartGameApp(gArgc, gArgv, usApp, tpw::assets::EditionName(choice.edition), backend.DataFolder(), !config.background, app, why)) {
            tpw::Log("data folder: %s", backend.DataFolder().c_str());
            tpw::LogFileF("play: %s (%s), from the launcher window's Play, handed to %s (process %d; %s); game folder %s",
                          usApp ? "Sim Theme Park, the US edition" : "Theme Park World, the European edition",
                          tpw::assets::EditionName(choice.edition), app.bundle.c_str(), app.pid, app.made.c_str(),
                          backend.importer()->GameFolder(choice.edition).c_str());
            const auto opened = std::chrono::steady_clock::now();
            const char* ended = "the game's application is up";
#if defined(_WIN32)
            ended = "the game's window is up";
#endif
            while (!tpw::launcher::GameAppFinishedLaunching(app)) {
                if (std::chrono::steady_clock::now() - opened > std::chrono::seconds(30)) {
                    ended = "the game's application is still starting after 30 s";
                    break;
                }
                if (!tpw::ui::DrawStartingWindow(-1.0f)) {   // the bar without a number: the files are read by the game
                    ended = "the window was closed while the game was starting";
                    break;
                }
                SDL_Delay(16);
            }
            tpw::Log("game app: %s, %.0f ms after it was opened; the launcher closes",
                     ended, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - opened).count());
            tpw::launcher::ReleaseGameApp(app);
            tpw::ui::CloseStartingWindow();
            tpw::CancelPreload();
            tpw::WaitPreload();
            return 0;
        }
        tpw::Log("game app: not opened (%s); the game plays in the launcher's process", why.c_str());
    }
#endif
    gBackToLauncher = choice.backToLauncher;
    gGameIconFolder = backend.DataFolder();   // and on a Mac the icon of the launcher's bundle it opens again (ReopenLauncher)
#if !defined(__APPLE__)
    gGameUs = tpw::assets::IsUsGame(choice.edition);
    tpw::SetGameWindowMadeHook(&DressGameWindow);
#endif
    // The Settings box's "Full screen" (on unless launcher.ini says 0): off is --windowed, a window with a title bar.
    if (backend.Setting(tpw::ui::kFullScreenKey) == "0") {
        config.debugOptions[1] = 0;
        tpw::Log("full screen off (the launcher's Settings): the game plays in a window");
    }
#if defined(__APPLE__)
    // The Settings box's "Fill Around Camera" (off unless launcher.ini says 1; launcher/fill_notch.h): full screen around
    // a MacBook's camera notch too. SDL reads it when video starts: here in the game's own process (game_app.h), before
    // its window; a game that plays in the launcher's process (no game application) started video for the launcher's
    // window, so there it has no effect, and the log says so.
    {
        const bool videoStarted = (SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) != 0;
        if (tpw::launcher::UseFillNotch(tpw::launcher::FillNotchSetting(backend.Setting(tpw::ui::kFillNotchKey)))) {
            gFillNotch = !videoStarted;
            tpw::Log("fill notch: on (the launcher's Settings)%s",
                     videoStarted ? ", but video has already started: no effect in this run" : "");
        } else
            tpw::Log("fill notch: off (the launcher's Settings)");
    }
#endif
    // launcher.ini's renderer key, which the Settings box's Renderer row writes (Linux: vulkan or opengl, as --renderer
    // asks; --renderer wins when both are given).
    if (!rendererGiven) {
        const std::string renderer = backend.Setting(tpw::ui::kRendererKey);
        if (renderer == "vulkan" || renderer == "opengl") {
            tpw::gfx::Request(renderer == "vulkan" ? tpw::gfx::Api::Vulkan : tpw::gfx::Api::OpenGL);
            tpw::Log("renderer: %s (launcher.ini)", renderer.c_str());
        } else if (!renderer.empty()) {
            tpw::Log("renderer: launcher.ini's renderer=%s is neither vulkan nor opengl; the default is kept", renderer.c_str());
        }
    }
    // The Park rules box (tpw-port PR #23: more visitors per bus, a higher visitor limit) left the port, which changes
    // only how the game is shown and driven, never how a park plays; it is to become a tpw-mods mod. A launcher.ini that
    // still has its keys keeps them, and they are ignored.
    for (const char* key : {"visitor_arrivals", "visitor_limit"}) {
        const std::string value = backend.Setting(key);
        if (!value.empty())
            tpw::Log("park rules: launcher.ini's %s=%s is ignored (Park rules are no longer part of the port)", key,
                     value.c_str());
    }
#ifdef TPW_PORT_FIX
    // The Settings box's "Smooth wheel zoom" (Will_HandleCameraMessages); off, the original's step, by default.
    gUISmoothWheelZoom = backend.Setting(tpw::ui::kSmoothZoomKey) == "1" ? 1 : 0;
    if (gUISmoothWheelZoom != 0) tpw::Log("smooth wheel zoom (the launcher's Settings)");
    // The Settings box's "Zoom out further" (HandleCamera, include/TPCamera.h): off, the original's limit, by default.
    gPortFarZoom = backend.Setting(tpw::ui::kFarZoomKey) == "1";
    if (gPortFarZoom) tpw::Log("zoom out further (the launcher's Settings)");
    // tpw-port #125's switches, set by hand in launcher.ini (SetDriverSwitches reads them at the start of the game).
    gGroundPadIni = backend.Setting(kGroundPadKey);
    gGlErrorsIni = backend.Setting(kGlErrorsKey);
    // The Settings box's "Draw distance" (CMapWho::Render, include/TPCamera.h): Farther by default, Original the original's.
    static_assert(kPortDrawOriginal == 0 && kPortDrawFarther == 1 && kPortDrawWhole == 2 &&
                      tpw::ui::kDrawDistanceDefault == kPortDrawFarther,
                  "the Draw distance row's choices are gPortDrawDistance's steps");
    gPortDrawDistance = tpw::ui::DrawDistanceSetting(backend.Setting(tpw::ui::kDrawDistanceKey));
    tpw::Log("draw distance: %s (the launcher's Settings)", tpw::ui::kDrawDistanceValues[gPortDrawDistance]);
    {   // the Settings box's interface size (UI_SetRealScreenRez)
        const std::string size = backend.Setting(tpw::ui::kInterfaceSizeKey);
        gUIScale = size == "85" ? 0.85f : size == "70" ? 0.7f : 1.0f;
        if (gUIScale != 1.0f) tpw::Log("interface size: %s%%", size.c_str());
    }
    // The Settings box's "Varied sounds" (SoundRandom, include/AudioPlaceHolder.h): on unless launcher.ini says 0.
    gPortPcSoundPicks = backend.Setting(tpw::ui::kPcSoundPicksKey) != "0";
    tpw::Log("sound picks: %s (the launcher's Settings)", gPortPcSoundPicks ? "varied, as on the PC" : "the Mac's");
    // The Settings box's "Stereo panning" (CSprocketsModule::SetChannelInfo, platform/sound_device.h): off, every sound centred.
    tpw::gPortSoundPan = backend.Setting(tpw::ui::kSoundPanKey) == "1";
    if (tpw::gPortSoundPan) tpw::Log("stereo panning (the launcher's Settings)");
    // The Settings box's "Several keys at once" (UGamework::Run, platform/gamework.cpp): off, one key at a time. The run loop asks
    // PortKeyTogether (TPW_PORT_FIX typing-order), so tpw::gPortSeveralKeys stays off.
    gSeveralKeysSetting = backend.Setting(tpw::ui::kSeveralKeysKey) == "1";
    if (gSeveralKeysSetting) tpw::Log("several keys at once (the launcher's Settings)");
    // The Settings box's "W A S D move the camera" (PortWasdCameraKey, include/port_wasd.h): off, the original's keys.
    gPortWasdCamera = backend.Setting(tpw::ui::kWasdCameraKey) == "1";
    if (gPortWasdCamera) tpw::Log("W A S D move the camera (the launcher's Settings)");
    // The Settings box's "Hide lightning flash" (CRain::__RenderLightning, include/PortLightningFlash.h): off, the original's flash.
    gPortNoLightningFlash = backend.Setting(tpw::ui::kHideLightningFlashKey) == "1";
    if (gPortNoLightningFlash) tpw::Log("hide lightning flash (the launcher's Settings)");
    // A held A is released before the next key goes down, as every other key is, with the setting or without it (TPW_PORT_FIX
    // keya, platform/gamework.cpp); with it, a key-up the run loop cannot match lets go of the camera key that key still holds
    // (TPW_PORT_FIX wasd-stuck).
    tpw::gPortReleaseKeyA = true;
    tpw::gPortStrayKeyUp = gPortWasdCamera ? PortWasdStrayKeyUp : nullptr;
    // And keys stay down together: every key with "Several keys at once", two of the four for the diagonals (TPW_PORT_FIX
    // wasd-diagonal, platform/gamework.cpp), but none while an edit box has the keyboard (TPW_PORT_FIX typing-order).
    tpw::gPortKeyTogether = gSeveralKeysSetting || gPortWasdCamera ? PortKeyTogether : nullptr;
    // The Settings box's "Free camera" and its settings (TPW_PORT_FIX freecam, include/PortFreeCamera.h): off, the original's
    // camera. With it the run loop gives the camera its wheel, drags and pinch (platform/platform.h), and keeps its keys
    // down together as the W A S D keys are.
    gPortFreeCamera = backend.Setting(tpw::ui::kFreeCameraKey) == "1";
#ifdef __ANDROID__
    // The Android overlay turns the camera on per park. Set up its options and physical pointer hooks at launch.
    const bool configureFreeCamera = true;
#else
    const bool configureFreeCamera = gPortFreeCamera;
#endif
    if (configureFreeCamera) {
        gPortFreeSwipeZooms = tpw::ui::FreeSwipeZooms(backend.Setting(tpw::ui::kFreeSwipeKey));
        gPortFreeInvertLook = backend.Setting(tpw::ui::kFreeInvertKey) == "1";
        gPortFreeLookSensitivity = static_cast<float>(tpw::ui::FreeQuarters(backend.Setting(tpw::ui::kFreeSensitivityKey))) / 4.0f;
        gPortFreeFlySpeed = static_cast<float>(tpw::ui::FreeQuarters(backend.Setting(tpw::ui::kFreeFlySpeedKey))) / 4.0f;
        gPortFreeSmoothing = backend.Setting(tpw::ui::kFreeSmoothingKey) != "0";
        gPortFreeThroughGround = backend.Setting(tpw::ui::kFreeThroughGroundKey) == "1";
        gPortFreeModifiers = []() -> int32_t {
            return PortFreeGameModifiers(
                tpw::MacModifiersFromSDL(static_cast<uint16_t>(SDL_GetModState() | tpw::ScriptedSDLModifiers())));
        };
        gPortFreeTableKey = PortFreeHookTableKey;
        tpw::gPortWheel = PortFreeHookWheel;
        tpw::gPortDragStart = PortFreeHookDragStart;
        tpw::gPortDragMove = PortFreeHookDragMove;
        tpw::gPortDragGoing = PortFreeHookDragGoing;
        tpw::gPortDragEnd = PortFreeHookDragEnd;
        tpw::gPortPinch = PortFreeHookPinch;
        if (gPortFreeCamera) {
            tpw::gPortKeyTogether = PortKeyTogether;   // and none while an edit box has the keyboard (typing-order)
            tpw::gPortStrayKeyUp = PortWasdStrayKeyUp;
            tpw::gPortReleaseKeyA = true;   // A, one of the flight keys, is released before the next key, as W A S D release it
        }
        tpw::Log("free camera (the launcher's Settings): swipe %s, invert %d, sensitivity %.2f, fly speed %.2f, smoothing %d, "
                 "through the ground %d",
                 gPortFreeSwipeZooms ? "zooms" : "moves", gPortFreeInvertLook ? 1 : 0, gPortFreeLookSensitivity,
                 gPortFreeFlySpeed, gPortFreeSmoothing ? 1 : 0, gPortFreeThroughGround ? 1 : 0);
        // Its "Gamepad" (TPW_PORT_FIX gamepad, include/PortFreeCamera.h), on unless launcher.ini says 0: the run loop opens
        // SDL's gamepads and gives the camera their sticks, triggers and buttons. Off, the game opens no gamepad.
#ifndef __ANDROID__
        static_assert(kPortFreePadLeftX == int{SDL_GAMEPAD_AXIS_LEFTX} && kPortFreePadRightY == int{SDL_GAMEPAD_AXIS_RIGHTY} &&
                          kPortFreePadLeftTrigger == int{SDL_GAMEPAD_AXIS_LEFT_TRIGGER} &&
                          kPortFreePadRightTrigger == int{SDL_GAMEPAD_AXIS_RIGHT_TRIGGER} &&
                          kPortFreePadAxisCount == int{SDL_GAMEPAD_AXIS_COUNT},
                      "the free camera's gamepad axes are SDL's");
        static_assert(kPortFreePadNorth == SDL_GAMEPAD_BUTTON_NORTH && kPortFreePadBack == SDL_GAMEPAD_BUTTON_BACK &&
                          kPortFreePadLeftShoulder == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER &&
                          kPortFreePadRightShoulder == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
                      "the free camera's gamepad buttons are SDL's");
        gPortFreePadOn = backend.Setting(tpw::ui::kFreeGamepadKey) != "0";
        if (gPortFreePadOn) {
            tpw::gPortPadAxis = PortFreeHookPadAxis;
            tpw::gPortPadButton = PortFreeHookPadButton;
            tpw::gPortPadGone = PortFreeHookPadGone;
        }
        tpw::Log("free camera gamepad: %s", gPortFreePadOn ? "on" : "off");
#endif
    }
    gOnlineServerSetting = backend.Setting(tpw::ui::kOnlineServerKey);
    gOnlineServerFound = backend.Setting(tpw::ui::kOnlineServerFoundKey);
#ifdef __ANDROID__
    if (!gAndroidOnlineServerFound.empty()) gOnlineServerFound = gAndroidOnlineServerFound;
#endif
    // The Settings box's Graphics section: the original's options files' values the player chose (EngineStartup_OptionsFile).
    for (const tpw::ui::SamOption& option : tpw::ui::SamOptions()) {
        const std::string value = backend.Setting(option.key);
        const int choice = tpw::ui::SamChoice(option, value);
        if (choice >= 0) {
            gPortSamOptions[option.slot] = option.values[static_cast<size_t>(choice)];
            tpw::Log("graphics: %s %s (the launcher's Settings)", option.title, option.shown[static_cast<size_t>(choice)].c_str());
        } else if (!value.empty() && value != "default") {
            tpw::Log("graphics: launcher.ini's %s=%s is not one of its choices; the detail level's own is kept", option.key,
                     value.c_str());
        }
    }
#endif
    {   // The Settings box's "Frame rate limit" (gfx::gFrameLimit): 0, Monitor, unless launcher.ini names a limit.
        const std::string value = backend.Setting(tpw::ui::kFrameRateKey);
        tpw::gfx::gFrameLimit = tpw::ui::FrameRateSetting(value);
        if (tpw::gfx::gFrameLimit != 0)
            tpw::Log("frame rate limit: at most %d frames a second (the launcher's Settings)", tpw::gfx::gFrameLimit);
        else if (!value.empty() && value != "0")
            tpw::Log("frame rate limit: launcher.ini's %s=%s is not a limit of %d or more; Monitor is kept",
                     tpw::ui::kFrameRateKey, value.c_str(), tpw::ui::kFrameRateLowest);
    }
    if (choice.skipIntro) {
        config.movies = false;
        tpw::Log("intro films: skipped (the launcher's Settings)");
    }
    const bool us = tpw::assets::IsUsGame(choice.edition);   // the Windows editions share their game's saves and name
    const std::string edition = us ? "stp" : "tpw";
    if (!config.edition.empty() && config.edition != edition)
        tpw::Log("edition: %s was asked for, but the data folder's %s edition was chosen", config.edition.c_str(),
                 tpw::assets::EditionName(choice.edition));
    config.gameDir = backend.importer()->GameFolder(choice.edition);
    config.edition = edition;
    NameAppMenu(us ? "Sim Theme Park" : "Theme Park World");
    if (config.userDir.empty()) {
        const std::filesystem::path saves = std::filesystem::path(backend.DataFolder()) / "saves" / (us ? "us" : "eur");
        AdoptOldSaves(prefPath, saves, us);
        config.userDir = saves;
    }
    if (packs.empty()) packs = std::filesystem::path(backend.DataFolder()) / "packs";
    // The languages are kept in assets/lang/<Name>, apart from the game folders (platform/language_pack.h). The Settings
    // box's Language is as --language, which goes first.
    if (languageRoot.empty()) languageRoot = std::filesystem::path(backend.DataFolder()) / "assets";
    if (language.empty() && !choice.language.empty()) {
        language = choice.language;
        tpw::Log("language: %s (the launcher's Settings)", language.c_str());
    } else if (!language.empty() && !choice.language.empty() && language != choice.language) {
        tpw::Log("language: --language %s goes before the launcher's Settings (%s)", language.c_str(),
                 choice.language.c_str());
    }
    tpw::Log("data folder: %s", backend.DataFolder().c_str());
    tpw::LogFileF("play: %s (%s), from %s; game folder %s", us ? "Sim Theme Park, the US edition" : "Theme Park World, the European edition",
                  tpw::assets::EditionName(choice.edition),
                  play.empty()                ? "the launcher window's Play"
                  : !gFromLauncher.empty()    ? "the launcher window's Play, as the game's own application"
                                              : "--play",
                  tpw::PathText(config.gameDir).c_str());
    // The Gold Edition switch (launcher_ui.h GoldKey). The Gold data is kept in assets/gold, apart from the game folder
    // chosen above; with the switch on, its rides are laid over the game folder (platform/gold_rides.h), each at the
    // place the PC Gold installer copied it to, and the game finds them as it scans the ride folders.
    if (choice.gold) {
        const std::filesystem::path gold = backend.importer()->GameFolder(tpw::assets::kEditionGold);
        size_t missing = 0;
        const size_t rides = tpw::UseGoldRides(gold, &missing);
        if (missing == 0) tpw::Log("Gold rides: on, %zu rides overlaid from assets/gold", rides);
        else tpw::Log("Gold rides: on, %zu rides overlaid from assets/gold (%zu of the listed rides are missing)", rides, missing);
    }
    else if (backend.Status(tpw::assets::kEditionGold).unlocked) tpw::Log("Gold rides: off (data present, switched off)");
    else tpw::Log("Gold rides: no data");
#ifdef TPW_PORT_FIX
    // The Mods box's mods (platform/mods.h): each one that is on, is for this edition (and for the Gold rides when they
    // are on) and does not conflict with one before it switches its hooks on. With none on the game is the original.
    {
        const uint8_t editions = static_cast<uint8_t>((us ? tpw::mods::kUs : tpw::mods::kEuropean) |
                                                      (choice.gold ? tpw::mods::kGold : 0));
        tpw::mods::Hooks hooks;
        std::vector<const tpw::mods::Mod*> on;
        std::vector<std::filesystem::path> content;   // the PlayStation rides' folders (and any other ride content)
        std::filesystem::path tpiContent;             // the TPI Worlds and Rides mod's folder, when it is on
        std::vector<std::filesystem::path> ps1Content;   // the content of the mod that switched ps1_badge on
        std::vector<std::filesystem::path> repairContent;   // the content of the mod that switched ps1_save_repair on
        std::vector<std::filesystem::path> pickContent;   // the content of the mod that switched ps1_pick_rotation on
        std::filesystem::path ps2Content;   // the PS2's models, with their mod on
        std::string line;
        // Every content mod, on or off, for the message of a park that needs its rides (include/platform/missing_rides.h).
        std::vector<tpw::ContentMod> known;
        for (const tpw::mods::Mod& mod : tpw::mods::Catalog())
            if (!mod.content.empty() && mod.content != "ps2") known.push_back({mod.name, ModContentFolder(backend, mod)});
        tpw::KnowContentMods(known);
        // And the number list's owners: the build's mods by their names, those still to come by the list's.
        std::vector<tpw::RideNumberOwner> owners;
        for (const tpw::mods::NumberClaim& claim : tpw::mods::Numbers()) {
            if (claim.owner == "original") continue;
            tpw::RideNumberOwner owner{claim.kind == tpw::mods::NumberKind::kType, claim.first, claim.last, claim.name, false};
            for (const tpw::mods::Mod& mod : tpw::mods::Catalog())
                if (mod.id == claim.owner) owner.name = mod.name, owner.here = true;
            owners.push_back(owner);
        }
        tpw::KnowRideNumberOwners(owners);
        for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) {
            if (backend.Setting(tpw::mods::Key(mod)) != "1") continue;
            if (!ModContentReady(backend, mod)) {
                tpw::Log("mods: %s %s is on but locked (no content in assets/%s); left off", mod.id.c_str(),
                         mod.version.c_str(), mod.content.c_str());
                continue;
            }
            if ((mod.editions & editions) != editions) {
                tpw::Log("mods: %s %s is on but not for this edition; left off", mod.id.c_str(), mod.version.c_str());
                continue;
            }
            const tpw::mods::Mod* clash = nullptr;
            for (const tpw::mods::Mod* other : on) {
                if (std::find(mod.conflicts.begin(), mod.conflicts.end(), other->id) != mod.conflicts.end() ||
                    std::find(other->conflicts.begin(), other->conflicts.end(), mod.id) != other->conflicts.end())
                    clash = other;
            }
            if (clash != nullptr) {
                tpw::Log("mods: %s %s is on but conflicts with %s; left off", mod.id.c_str(), mod.version.c_str(),
                         clash->id.c_str());
                continue;
            }
            const bool ps1Badge = hooks.ps1Badge;
            const bool ps1SaveRepair = hooks.ps1SaveRepair;
            const bool ps1PickRotation = hooks.ps1PickRotation;
            mod.switchOn(hooks);
            if (hooks.ps1Badge && !ps1Badge && !mod.content.empty()) ps1Content.push_back(ModContentFolder(backend, mod));
            if (hooks.ps1SaveRepair && !ps1SaveRepair && !mod.content.empty())
                repairContent.push_back(ModContentFolder(backend, mod));
            if (hooks.ps1PickRotation && !ps1PickRotation && !mod.content.empty())
                pickContent.push_back(ModContentFolder(backend, mod));
            on.push_back(&mod);
            if (mod.content == "tpi") tpiContent = ModContentFolder(backend, mod);
            else if (mod.content == "ps2") ps2Content = ModContentFolder(backend, mod);
            else if (!mod.content.empty()) content.push_back(ModContentFolder(backend, mod));
            tpw::Log("mods: %s %s on", mod.id.c_str(), mod.version.c_str());
            line += (line.empty() ? "" : ", ") + mod.id + " " + mod.version;
        }
        tpw::mods::Apply(hooks);
        TellSavedMods(backend, on);
        gHeldParkPrefPath = backend.PrefPath();
        savedmods::gTellRefused = NoteHeldPark;
        // The PS2's models (include/Ps2Characters.h), read from the data folder with their mod on.
        Ps2InstallRuntime();
        gPs2CharactersRoot = gModPs2Characters ? ps2Content.u8string() : std::string();
        if (gModPs2Characters) tpw::Log("mods: ps2_characters on, models in %s", gPs2CharactersRoot.c_str());
        // The content mods' rides, laid over the game folder (platform/content_overlay.h).
        if (!content.empty()) {
            std::vector<std::string> refused;
            const size_t rides = tpw::UseContentRides(content, config.gameDir, &refused);
            tpw::Log("mods: %zu content rides overlaid", rides);
            for (const std::string& why : refused) tpw::Log("mods: content ride left out: %s", why.c_str());
        }
        // The Theme Park Inc worlds, laid over the game folder with their mod on (platform/tpi_content.h), taken away
        // otherwise so a build's earlier run leaves nothing behind.
        const size_t worlds = tpw::UseTpiContent(tpiContent);
        if (!tpiContent.empty()) tpw::Log("mods: tpi-worlds on, %zu worlds", worlds);
        // The rides the ps1_save_repair hook may touch (include/Ps1SaveRepair.h): those of the mod that switched it on,
        // whatever "Show Ride Badges" says.
        gPs1SaveRepairRides = tpw::ContentRideKeys(tpw::ContentRides(), repairContent);
        if (gModPs1SaveRepair) tpw::Log("mods: ps1_save_repair on for %zu rides", gPs1SaveRepairRides.size());
        // The rides the ps1_pick_rotation hook turns when picked from Buy Ride (include/Ps1PickRotation.h): those of the
        // mod that switched it on.
        gPs1PickRotationRides = tpw::ContentRideKeys(tpw::ContentRides(), pickContent);
        if (gModPs1PickRotation) tpw::Log("mods: ps1_pick_rotation on for %zu rides", gPs1PickRotationRides.size());
        if (!line.empty())
            std::snprintf(gModsOnLine, sizeof gModsOnLine, "launcher: mods on: %s\n", line.c_str());
        // The Settings box's "Show Ride Badges" (include/RideBadges.h, platform/ride_badges.h): on unless launcher.ini
        // says 0; after the Gold rides and the content rides above, whose rides it tags.
        tpw::UseRideBadges(tpw::RideBadgesSetting(backend.Setting(tpw::ui::kRideBadgesKey)), config.gameDir, ps1Content);
        if (gPortRideBadges)
            tpw::Log("ride badges: on, %zu Gold rides, %zu PlayStation rides (the launcher's Settings)",
                     gRideBadgeGold.size(), gRideBadgePs1.size());
        else
            tpw::Log("ride badges: off (the launcher's Settings)");
    }
#endif
    return -1;
}

// --import: the drop on the launcher's window without the window, for a terminal or a test machine with no one to drop
// anything: the same importer on the same data folder (ChooseFromDataFolder's), its progress every ten seconds and its
// report in the log. Returns the exit code: 0 when the US, European and Gold editions are all ready, 1 otherwise.
// --import's and --verify's data folder: launcher.ini in `dataDir`, or in the per-user folder. False (logged) when it
// cannot be used (null).
std::unique_ptr<tpw::ui::ImporterBackend> OpenDataFolder(const std::string& dataDir) {
    std::string prefPath = dataDir;
    if (prefPath.empty()) {
        char* pref = SDL_GetPrefPath("", tpw::ui::kDataFolderName);
        if (pref == nullptr) {
            tpw::LogRawF("launcher: no per-user folder for the launcher's data: %s\n", SDL_GetError());
            return nullptr;
        }
        prefPath = pref;
        SDL_free(pref);
    }
    auto backend = std::make_unique<tpw::ui::ImporterBackend>(prefPath);
    backend->SetLog([](const char* line) { tpw::Log("%s", line); });
    std::string err;
    if (!backend->Open(err)) {
        tpw::LogRawF("launcher: the data folder (launcher.ini in \"%s\") cannot be used: %s\n", prefPath.c_str(),
                     err.c_str());
        return nullptr;
    }
    return backend;
}

// One line per edition (its state, its required files, what is still missing from which disc) and one per language
// pack (assets::LanguageStatus::Line), each after `tag`. True when the US, European and Gold editions are all ready (the
// Windows editions are logged too, and do not count).
bool LogEditionsAndLanguages(const char* tag, const tpw::ui::ImporterBackend& backend) {
    bool ready = true;
    for (tpw::assets::Edition edition : {tpw::assets::kEditionUs, tpw::assets::kEditionEur, tpw::assets::kEditionGold,
                                         tpw::assets::kEditionUsPc, tpw::assets::kEditionEurPc}) {
        const tpw::assets::EditionStatus status = backend.Status(edition);
        std::string still;
        for (int disc = 0; disc < 3; ++disc) {
            if (status.missing[disc] == 0) continue;
            still += still.empty() ? "; still missing: " : ", ";
            still += std::to_string(status.missing[disc]) + " from " +
                     tpw::ui::DiscName(edition, static_cast<tpw::assets::DiscSource>(disc));
        }
        tpw::Log("%s: %s: %s, %zu of %zu required files%s", tag, tpw::assets::EditionName(edition), status.StateWord(),
                 status.requiredPresent, status.required, still.c_str());
        if (!tpw::assets::IsWindowsEdition(edition)) ready = ready && status.unlocked;
    }
    for (const tpw::assets::LanguageStatus& language : backend.Languages())
        tpw::Log("%s: language %s", tag, language.Line().c_str());
    LogEditedFiles(tag, backend);
    return ready;
}

int ImportFromOptions(const std::string& dataDir, const std::vector<std::string>& paths) {
    const std::unique_ptr<tpw::ui::ImporterBackend> opened = OpenDataFolder(dataDir);
    if (!opened) return 1;
    tpw::ui::ImporterBackend& backend = *opened;
    std::string err;
    tpw::Log("import: into the data folder %s", backend.DataFolder().c_str());
    for (const std::string& path : paths) tpw::Log("import: %s", path.c_str());
    const auto start = std::chrono::steady_clock::now();
    if (!backend.Start(paths, err)) {
        tpw::LogRawF("launcher: --import cannot start: %s\n", err.c_str());
        return 1;
    }
    auto seconds = [&start] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    };
    uint64_t written = 0;
    auto take = [&written](const std::vector<tpw::assets::ImportProgress>& events) {
        for (const tpw::assets::ImportProgress& p : events)
            if (p.kind == tpw::assets::ImportProgress::Kind::Written) ++written;
    };
    double nextLine = 10.0;
    while (backend.Running()) {
        SDL_Delay(100);
        take(backend.Drain());
        if (seconds() < nextLine) continue;
        nextLine += 10.0;
        const tpw::assets::ImportProgress latest = backend.Latest();
        if (latest.kind == tpw::assets::ImportProgress::Kind::Hashing)
            tpw::Log("import: %.0f s: file %llu of %llu, %llu of %llu MB read, %llu written", seconds(),
                     static_cast<unsigned long long>(latest.n), static_cast<unsigned long long>(latest.total),
                     static_cast<unsigned long long>(latest.bytes >> 20),
                     static_cast<unsigned long long>(latest.totalBytes >> 20), static_cast<unsigned long long>(written));
        else
            tpw::Log("import: %.0f s: opening what was given, %llu files found so far", seconds(),
                     static_cast<unsigned long long>(latest.total));
    }
    const tpw::assets::ImportReport report = backend.Wait();
    take(backend.Drain());
    tpw::Log("import: finished in %.1f s: %s", seconds(), report.Summary().c_str());
    tpw::Log("import: %llu files seen in %llu containers, %llu matched, %llu written, %llu already there, %llu unknown",
             static_cast<unsigned long long>(report.entries), static_cast<unsigned long long>(report.containers),
             static_cast<unsigned long long>(report.matched), static_cast<unsigned long long>(report.written),
             static_cast<unsigned long long>(report.alreadyThere), static_cast<unsigned long long>(report.unknownFiles));
    for (const std::string& error : report.errors) tpw::Log("import: error: %s", error.c_str());
    for (const std::string& line : report.playStation) tpw::Log("import: %s", line.c_str());
    for (const std::string& line : report.themeParkInc) tpw::Log("import: %s", line.c_str());
    for (const std::string& line : report.themeParkIncAddOn) tpw::Log("import: %s", line.c_str());
    for (const std::string& line : report.playStation2) tpw::Log("import: %s", line.c_str());
    for (const std::string& dest : report.differentVersions) tpw::Log("import: a different version (not used): %s", dest.c_str());
    if (report.cancelled || report.aborted) tpw::Log("import: stopped before the end%s", report.aborted ? " by a write error" : "");
    tpw::launcher::RefreshInstalledIcon(backend.DataFolder());   // the import may have written the game's icon
    const bool ready = LogEditionsAndLanguages("import", backend);
    return ready && !report.cancelled && !report.aborted ? 0 : 1;
}

// --verify: Check again without the window: every present file of every edition and language pack hashed again (one
// that no longer matches is removed, as the window's Check again does; an edited .sam is kept), then the same lines as
// --import's end.
// Returns 0 when the US, European and Gold editions are all ready, 1 otherwise.
int VerifyFromOptions(const std::string& dataDir) {
    const std::unique_ptr<tpw::ui::ImporterBackend> opened = OpenDataFolder(dataDir);
    if (!opened) return 1;
    tpw::ui::ImporterBackend& backend = *opened;
    tpw::Log("verify: the data folder %s", backend.DataFolder().c_str());
    const std::string notice = backend.StartupNotice();
    if (!notice.empty()) tpw::Log("verify: on opening: %s", notice.c_str());
    const std::string kept = backend.importer()->LastOpenCheck().Kept();
    if (!kept.empty()) tpw::Log("verify: on opening: %s", kept.c_str());
    for (tpw::assets::Edition edition : {tpw::assets::kEditionUs, tpw::assets::kEditionEur, tpw::assets::kEditionGold,
                                         tpw::assets::kEditionLanguages, tpw::assets::kEditionUsPc,
                                         tpw::assets::kEditionEurPc}) {
        std::string err;
        const long removed = backend.VerifyEdition(edition, err);
        if (removed < 0) {
            tpw::LogRawF("launcher: --verify: %s cannot be checked: %s\n", tpw::assets::EditionName(edition), err.c_str());
            return 1;
        }
        if (removed > 0) tpw::Log("verify: %s: %ld files no longer matched and were removed", tpw::assets::EditionName(edition), removed);
    }
    return LogEditionsAndLanguages("verify", backend) ? 0 : 1;
}

// "Back to the launcher after playing": the launcher starts again, with this run's arguments (which opened its window),
// as a process of its own, since the game's state lasts for the whole process and cannot be started twice in one. It runs
// from main, after the log file's "exit:" line has the game's code. From tpw-port PR #22 by samueleagle91. On a Mac
// the game is its own application (game_app.h): the launcher's bundle beside it is opened as the active application,
// with this run's arguments less the --play and --from-launcher the window's Play added; should that fail, the bare
// program is started with them, and runs from the launcher's bundle itself (app_bundle.h). On Windows the same:
// tpw_launcher.exe beside the game's program (game_app_win.cpp OpenLauncherApp), then SDL's process start of it.
void ReopenLauncher(int argc, char** argv) {
    std::vector<std::string> kept;
    std::vector<const char*> args;
#if defined(__APPLE__) || defined(_WIN32)
    if (const std::string gameBundle = tpw::launcher::CurrentGameBundle(); !gameBundle.empty()) {
        std::string why;
        if (tpw::launcher::OpenLauncherApp(argc, argv, gGameIconFolder, why)) return;
        tpw::Log("launcher: cannot open the launcher's application again (%s); the program is started instead", why.c_str());
        kept = tpw::launcher::LauncherArguments(argc, argv);
#if defined(_WIN32)
        // tpw_launcher.exe, beside the game's program (this process's program is its copy under the game's name)
        const std::string program = (std::filesystem::u8path(gameBundle).parent_path() / "tpw_launcher.exe").u8string();
#else
        // the bare program, beside the game's bundle (this process's program is the hard link under the game's name)
        const std::string program = tpw::PathText(std::filesystem::path(gameBundle).parent_path() / "tpw_launcher");
#endif
        kept.insert(kept.begin(), program);
        for (const std::string& arg : kept) args.push_back(arg.c_str());
    }
#endif
    if (args.empty()) args.assign(argv, argv + argc);
    args.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data());
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (process == nullptr) {
        tpw::Log("launcher: cannot open the launcher again (%s)", SDL_GetError());
        return;
    }
    tpw::Log("launcher: opened again (Settings: back to the launcher after playing)");
    SDL_DestroyProcess(process);   // the launcher runs on
}

void Report() {
    std::vector<const char*> names(static_cast<size_t>(tpw_stub_count()) + 1);
    const int hit = tpw_stub_hits(names.data(), static_cast<int>(names.size()));
    tpw::LogRawF("launcher: %d of %d stand-ins were reached (%ld calls in all)\n", hit, tpw_stub_count(),
                 gStubCalls);
    std::vector<std::pair<long, const char*>> byCalls;
    for (const auto& entry : gStubCallsByName) byCalls.emplace_back(entry.second, entry.first);
    std::sort(byCalls.begin(), byCalls.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& entry : byCalls) tpw::LogRawF("launcher: %10ld calls  %s\n", entry.first, entry.second);
}
}  // namespace

void tpw_stub_called(const char* name, bool platform, bool first) {
    ++gStubCalls;
    ++gStubCallsByName[name];
    gLastStub = name;
    if (first || gTraceStubs)
        tpw::LogLine(platform ? "unimplemented platform call: " : "not wired up yet (does nothing): ", name);
    if (gAbortOnStub) std::abort();
}

namespace {
int LauncherMain(int argc, char** argv) {
    tpw::EnsureScrubIdentity();   // before anything is logged: the log files never hold the player's name (platform/log_scrub.h)
    tpw::DivideLikeTheMac();      // x86 (Windows, Linux, the Intel Mac) traps what the Mac's own processors divide (divide.h)
    // a trap (a hardened library check), an illegal instruction and an abort (a failed stack check is a silent one) get
    // the backtrace too
#ifdef _WIN32
    for (int crash : {SIGSEGV, SIGILL, SIGABRT}) std::signal(crash, OnCrash);   // Windows has no SIGBUS or SIGTRAP
    tpw::win32::RecordFatalExceptions();   // for the crash report (OnCrash)
    // Started from Explorer (a Windows app has no console): what the process prints goes into the log file too, which
    // main opened before this; the game's own process, which the launcher starts with no standard streams then
    // (game_app.h), does the same, into the same file.
    if (!tpw::win32::HasStandardError()) tpw::win32::CaptureOutputToLog();
#else
#ifdef __ANDROID__
    // Android added these libc functions in API 33. Resolve them before installing the handler.
    CrashBacktrace = reinterpret_cast<decltype(CrashBacktrace)>(dlsym(RTLD_DEFAULT, "backtrace"));
    WriteCrashFrames = reinterpret_cast<decltype(WriteCrashFrames)>(dlsym(RTLD_DEFAULT, "backtrace_symbols_fd"));
#endif
    for (int crash : {SIGSEGV, SIGBUS, SIGTRAP, SIGILL, SIGABRT}) {
        struct sigaction action{};
        action.sa_sigaction = OnCrashInfo;
        action.sa_flags = SA_SIGINFO;
        sigemptyset(&action.sa_mask);
        sigaction(crash, &action, nullptr);
    }
#endif
    // Before the arguments are read and before anything uses SDL: too late once the application exists (window_state.h).
    if (const char* note = tpw::launcher::IgnoreSavedWindowState()) tpw::Log("%s", note);
    tpw::Config& config = tpw::config();
    int32_t resolution = kDefaultResolution;
    bool resolutionGiven = false;   // --resolution; without it the game starts at the size last saved from the options panel
#ifdef TPW_PORT_FIX
    int32_t namedWide = 0;          // --resolution named a size of the slider's lists off the presets: exactly that size, and its shape
    int32_t namedHigh = 0;
#endif
    int aspectWide = kDefaultAspectWide;
    int aspectHigh = kDefaultAspectHigh;
    bool aspectGiven = false;   // --aspect; without it the screen's own shape (ScreenAspect)
    bool rendererGiven = false;   // --renderer; without it launcher.ini's renderer key, else the build's default (gfx.h)
    if (const char* dir = std::getenv("TPW_GAME_DIR")) config.gameDir = dir;
    std::filesystem::path packs;     // --packs: the asset packs' folder (asset_packs.h)
    std::string language;            // --language: the language laid over the game folder (language_pack.h)
    std::filesystem::path languageRoot;   // --language-root: the folder holding lang/<Name>
    std::string dataDir, play;       // --data, --play: the launcher's data folder (no --game)
    std::vector<std::string> imports;   // --import: the paths to import into it, with no window
    bool verify = false;                // --verify: check the data folder again, with no window
    bool gameGiven = false;             // --game (TPW_GAME_DIR alone does not stop --import)
    std::string appTest;                // --game-app-test: the edition whose hand-over is tested (GameAppTest)
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                Usage(argv[0]);
                LogExit(2);
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--game") {
            config.gameDir = value();
            gameGiven = true;
        }
        else if (arg == "--data") dataDir = value();
        else if (arg == tpw::launcher::kFromLauncherOption) gFromLauncher = value();
        else if (arg == tpw::launcher::kGameAppTestOption) appTest = value();
        else if (arg == "--play") {
            play = value();
            if (play != "us" && play != "eur" && play != "us-pc" && play != "eur-pc") {
                tpw::LogRawF("launcher: --play wants us, eur, us-pc or eur-pc: %s\n", play.c_str());
                return 2;
            }
        }
        else if (arg == "--import") {
            imports.push_back(value());
            while (i + 1 < argc && argv[i + 1][0] != '-') imports.push_back(argv[++i]);   // the paths after it
        }
        else if (arg == "--verify") verify = true;
        // An older script's --program is taken and left unused.
        else if (arg == "--program") tpw::Log("launcher: --program %s is not used", value());
        else if (arg == "--no-preload") tpw::launcher::gNoPreload = true;
        else if (arg == "--window-click") {
            const char* spec = value();
            tpw::ui::WindowPlacement::Click click{};
            if (std::sscanf(spec, "%f,%f@%d", &click.x, &click.y, &click.frame) != 3 || click.frame < 1) {
                tpw::LogRawF("launcher: --window-click wants X,Y@F (window point and drawn frame from 1): %s\n",
                             spec);
                return 2;
            }
            tpw::launcher::gWindowClicks.push_back(click);
        }
        else if (arg == "--window-wheel") {
            const char* spec = value();
            tpw::ui::WindowPlacement::Wheel wheel{};
            if (std::sscanf(spec, "%f,%f,%f@%d", &wheel.x, &wheel.y, &wheel.notches, &wheel.frame) != 4 || wheel.frame < 1) {
                tpw::LogRawF("launcher: --window-wheel wants X,Y,NOTCHES@F (window point, turns, drawn frame from 1): %s\n",
                             spec);
                return 2;
            }
            tpw::launcher::gWindowWheels.push_back(wheel);
        }
        else if (arg == "--window-drop") {
            const std::string spec = value();
            const size_t at = spec.rfind('@');
            tpw::ui::WindowPlacement::Drop drop;
            drop.frame = at == std::string::npos ? 0 : std::atoi(spec.c_str() + at + 1);
            if (at == std::string::npos || at == 0 || drop.frame < 1) {
                tpw::LogRawF("launcher: --window-drop wants PATH@F (a file or folder and a drawn frame from 1): %s\n",
                             spec.c_str());
                return 2;
            }
            drop.path = spec.substr(0, at);
            tpw::launcher::gWindowDrops.push_back(drop);
        }
        else if (arg == "--window-size") {
            const char* spec = value();
            if (std::sscanf(spec, "%dx%d", &tpw::launcher::gWindowWidth, &tpw::launcher::gWindowHeight) != 2 ||
                tpw::launcher::gWindowWidth < 1 || tpw::launcher::gWindowHeight < 1) {
                tpw::LogRawF("launcher: --window-size wants WxH (points): %s\n", spec);
                return 2;
            }
        }
        else if (arg == "--user") config.userDir = value();
        else if (arg == "--packs") packs = value();
        else if (arg == "--language") {
            const char* name = value();
            language = tpw::LanguageName(name);
            if (language.empty()) {
                tpw::LogRawF("launcher: --language wants one of the original's language names (English, French, German, Spanish,\n"
                             "launcher: Swedish, Italian, Dutch, Polish, Danish, Japanese, TraditionalChinese, SimplifiedChinese,\n"
                             "launcher: Thai, Korean, Hebrew, American): %s\n", name);
                return 2;
            }
        }
        else if (arg == "--language-root") languageRoot = value();
        else if (arg == "--edition") {
            config.edition = value();
            if (config.edition != "stp" && config.edition != "tpw") {
                tpw::LogRawF("launcher: --edition wants stp or tpw: %s\n", config.edition.c_str());
                return 2;
            }
        }
        else if (arg == "--eur") config.edition = "tpw";
        else if (arg == "--stp") config.edition = "stp";
        else if (arg == "--windowed") config.debugOptions[1] = 0;
        else if (arg == "--resolution") {
            const char* size = value();
            resolution = ResolutionPreset(size);
#ifdef TPW_PORT_FIX
            if (resolution == 0 && ListedSize(size, namedWide, namedHigh)) resolution = UI_ClosestPreset(namedWide, namedHigh, 0.0f);
#endif
            if (resolution == 0) {
                tpw::LogRawF("launcher: unsupported resolution: %s\n", size);
                Usage(argv[0]);
                return 2;
            }
            resolutionGiven = true;
            tpw::Log("resolution override: %s", size);
        }
        else if (arg == "--aspect") {
            const char* shape = value();
            if (ParseAspect(shape) == 0.0f || std::sscanf(shape, "%d:%d", &aspectWide, &aspectHigh) != 2) {
                tpw::LogRawF("launcher: --aspect wants W:H, no narrower than 4:3 (16:9, 16:10, 4:3): %s\n", shape);
                return 2;
            }
            aspectGiven = true;
        }
        else if (arg == "--no-intro") config.debugOptions[3] = 0;
        else if (arg == "--frames") config.maxFrames = std::atoi(value());
        else if (arg == "--click") {
            const char* spec = value();
            tpw::Config::ScriptedClick click{};
            if (std::sscanf(spec, "%d,%d@%d", &click.x, &click.y, &click.pass) != 3 || click.pass < 1) {
                tpw::LogRawF("launcher: --click wants X,Y@N (game pixel and pass number from 1): %s\n", spec);
                return 2;
            }
            config.clicks.push_back(click);
        }
        else if (arg == "--move" || arg == "--rclick") {
            const char* spec = value();
            int32_t x = 0, y = 0, pass = 0;
            if (std::sscanf(spec, "%d,%d@%d", &x, &y, &pass) != 3 || pass < 1) {
                tpw::LogRawF("launcher: %s wants X,Y@N (game pixel and pass number from 1): %s\n", arg.c_str(), spec);
                return 2;
            }
            if (arg == "--move") config.moves.push_back({pass, x, y});
            else config.rightClicks.push_back({pass, x, y});
        }
        else if (arg == "--key" || arg == "--hold") {
            const std::string spec = value();
            const size_t at = spec.rfind('@');
            tpw::Config::ScriptedKey key{};
            int32_t down = 0, up = 0;
            const int read = at == std::string::npos ? 0 : std::sscanf(spec.c_str() + at + 1, "%d-%d", &down, &up);
            key.scancode = at == std::string::npos ? 0 : tpw::ScancodeFromKeyName(spec.substr(0, at).c_str());
            key.down = down;
            key.up = arg == "--key" ? down + 1 : up;
            if (key.scancode == 0 || down < 1 || (arg == "--key" ? read != 1 : read != 2 || up <= down)) {
                tpw::LogRawF("launcher: %s wants NAME@N%s (esc, return, space, tab, cmd, ctrl, shift, option or an SDL key name): %s\n",
                             arg.c_str(), arg == "--key" ? "" : "-M", spec.c_str());
                return 2;
            }
            config.keys.push_back(key);
        }
        else if (arg == "--wheel") {
            const char* spec = value();
            tpw::Config::ScriptedWheel wheel{};
            if (std::sscanf(spec, "%f,%f@%d", &wheel.x, &wheel.y, &wheel.pass) != 3 || wheel.pass < 1) {
                tpw::LogRawF("launcher: --wheel wants DX,DY@N: %s\n", spec);
                return 2;
            }
            config.wheels.push_back(wheel);
        }
        else if (arg == "--pad") {
            const std::string spec = value();
            tpw::Config::ScriptedPad pad{};
            static const char* const kAxes[] = {"leftx", "lefty", "rightx", "righty", "lt", "rt"};   // SDL_GamepadAxis order
            static const char* const kButtons[] = {"a",  "b",  "x",  "y",  "back", "guide", "start", "l3",
                                                   "r3", "lb", "rb", "up", "down", "left",  "right"};   // SDL_GamepadButton
            const size_t at = spec.rfind('@');
            const std::string action = spec.substr(0, at == std::string::npos ? 0 : at);
            pad.pass = at == std::string::npos ? 0 : std::atoi(spec.c_str() + at + 1);
            const size_t eq = action.find('=');
            const std::string name = action.substr(0, eq), level = eq == std::string::npos ? "" : action.substr(eq + 1);
            pad.kind = -1;
            if (eq == std::string::npos) {
                pad.kind = name == "attach" ? 0 : name == "detach" ? 1 : -1;
            } else {
                for (int i = 0; i < 6; ++i)
                    if (name == kAxes[i]) pad.kind = 2, pad.index = i;
                for (int i = 0; i < 15; ++i)
                    if (name == kButtons[i]) pad.kind = 3, pad.index = i;
                char* end = nullptr;
                pad.value = static_cast<int32_t>(std::strtol(level.c_str(), &end, 10));
                if (level.empty() || *end != 0 || pad.value < -32768 || pad.value > 32767) pad.kind = -1;
            }
            if (pad.kind < 0 || pad.pass < 1) {
                tpw::LogRawF("launcher: --pad wants attach@N, detach@N, AXIS=VALUE@N or BUTTON=1@N: %s\n", spec.c_str());
                return 2;
            }
            config.pads.push_back(pad);
        }
        else if (arg == "--cam-drag") {
            const char* spec = value();
            tpw::Config::ScriptedCamDrag drag{};
            drag.steps = 8;
            const int read = std::sscanf(spec, "%d:%f,%f@%d/%d", &drag.button, &drag.dx, &drag.dy, &drag.pass, &drag.steps);
            if (read < 4 || drag.pass < 1 || drag.steps < 1 || drag.button < 0 || drag.button > 2) {
                tpw::LogRawF("launcher: --cam-drag wants B:DX,DY@N or B:DX,DY@N/STEPS (B 0, 1 or 2): %s\n", spec);
                return 2;
            }
            config.camDrags.push_back(drag);
        }
        else if (arg == "--drag") {
            const char* spec = value();
            tpw::Config::ScriptedDrag drag{};
            drag.steps = 8;
            const int read = std::sscanf(spec, "%d,%d-%d,%d@%d/%d", &drag.x0, &drag.y0, &drag.x1, &drag.y1, &drag.pass, &drag.steps);
            if (read < 5 || drag.pass < 1 || drag.steps < 1) {
                tpw::LogRawF("launcher: --drag wants X0,Y0-X1,Y1@N or X0,Y0-X1,Y1@N/STEPS: %s\n", spec);
                return 2;
            }
            config.drags.push_back(drag);
        }
        else if (arg == "--type") {
            const std::string spec = value();
            const size_t at = spec.rfind('@');
            tpw::Config::ScriptedTyping typing{};
            if (at == std::string::npos || (typing.pass = std::atoi(spec.c_str() + at + 1)) < 1) {
                tpw::LogRawF("launcher: --type wants TEXT@N (the text and the pass number from 1)\n");
                return 2;
            }
            const std::string raw = spec.substr(0, at);
            for (size_t i = 0; i < raw.size(); ++i) {   // the two characters "\\r" stand for return
                if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == 'r') {
                    typing.text += '\r';
                    ++i;
                } else {
                    typing.text += raw[i];
                }
            }
            config.typing.push_back(typing);
        }
        else if (arg == "--type-env") {
            const std::string spec = value();
            const size_t at = spec.rfind('@');
            tpw::Config::ScriptedTyping typing{};
            const char* text = at == std::string::npos ? nullptr : std::getenv(spec.substr(0, at).c_str());
            if (text == nullptr || (typing.pass = std::atoi(spec.c_str() + at + 1)) < 1) {
                tpw::LogRawF("launcher: --type-env wants VAR@N (a set environment variable and the pass number from 1): %s\n",
                             spec.c_str());
                return 2;
            }
            typing.text = text;
            typing.hidden = true;
            config.typing.push_back(typing);
        }
        else if (arg == "--probe") {
            config.probe = true;
            tpw_probe::gLog = [](const char* text) { tpw::Log("%s", text); };
        }
        else if (arg == "--dump-frames") config.dumpFramesDir = value();
        else if (arg == "--dump-every") config.dumpEvery = std::atoi(value());
        else if (arg == "--dump-limit") config.dumpLimit = std::atoi(value());
        else if (arg == "--no-movies") config.movies = false;
        else if (arg == "--mute") config.mute = true;
        else if (arg == "--online-server") gOnlineServer = value();
        else if (arg == "--display") config.display = value();
        else if (arg == "--background") config.background = true;
        else if (arg == "--no-fit") config.fit = false;
        else if (arg == "--renderer") {
            const std::string name = value();
            if (name != "vulkan" && name != "opengl") {
                tpw::LogRawF("launcher: --renderer wants vulkan or opengl: %s\n", name.c_str());
                return 2;
            }
            rendererGiven = true;
            tpw::gfx::Request(name == "vulkan" ? tpw::gfx::Api::Vulkan : tpw::gfx::Api::OpenGL);
        }
        else if (arg == "--stub-abort") gAbortOnStub = true;
        else if (arg == "--stub-trace") gTraceStubs = true;
        else {
            Usage(argv[0]);
            return arg == "--help" || arg == "-h" ? 0 : 2;
        }
    }
    RegisterSamTables();   // --import and --verify check and repair .sam files too
    if (!imports.empty()) {
        if (verify) {
            tpw::LogRawF("launcher: --import and --verify are separate runs\n");
            return 2;
        }
        if (gameGiven || !play.empty()) {
            tpw::LogRawF("launcher: --import fills the launcher's data folder and exits; it takes no --game or --play\n");
            return 2;
        }
        return ImportFromOptions(dataDir, imports);
    }
    if (verify) {
        if (gameGiven || !play.empty()) {
            tpw::LogRawF("launcher: --verify checks the launcher's data folder and exits; it takes no --game or --play\n");
            return 2;
        }
        return VerifyFromOptions(dataDir);
    }
    // Started detached from a shell, as the themepark command and the installer start it, the launcher's window (and
    // the game's with --play or --game) opened behind the Terminal without the keyboard: macOS 14 and later ignore an
    // app's own activation, and SDL's start-up activation (the Dock first, then this app) is off by default there.
    // Asked for before the first SDL video start (the launcher window's or the game's), which reads the hint. A
    // --background run stays behind.
    if (!config.background) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "0");
    if (!appTest.empty()) {
        const int exitCode = GameAppTest(config, dataDir, appTest);
        SDL_Quit();
        return exitCode;
    }
    if (config.gameDir.empty()) {
        const int exitCode =
            ChooseFromDataFolder(config, packs, languageRoot, language, dataDir, play, rendererGiven);
        if (exitCode >= 0) {
            SDL_Quit();
            return exitCode;
        }
    } else if (!dataDir.empty() || !play.empty()) {
        tpw::LogRawF("launcher: --data and --play start from the launcher's data folder; --game names the game itself\n");
        return 2;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(config.gameDir / "data", ec)) {
        tpw::LogRawF("launcher: no game found in \"%s\" (it must hold the game's \"data\" folder)\n",
                     tpw::PathText(config.gameDir).c_str());
        return 1;
    }
    if (config.edition.empty()) config.edition = tpw::EditionOf(config.gameDir);
    if (config.userDir.empty()) {
        // the two editions keep apart: their saves hold text in their own language
        if (char* pref = SDL_GetPrefPath("tpw-decomp", config.edition == "stp" ? "Theme Park World" : "Theme Park World UK")) {
            config.userDir = pref;
            SDL_free(pref);
        } else {
            config.userDir = "tpw-user";
        }
    }
    std::filesystem::create_directories(config.userDir, ec);
    tpw::Log("game folder: %s", tpw::PathText(config.gameDir).c_str());
    tpw::Log("edition: %s", config.edition == "stp" ? "SimTheme Park (stp)" : "Theme Park World (tpw)");
    tpw::Log("user folder: %s", tpw::PathText(config.userDir).c_str());
#ifdef TPW_PORT_FIX
    // TPW_PORT_FIX online-server: the online screens against a revived online server (platform/online_boss.cpp, the
    // original protocol): the connection made on its own thread and the answers given on the game's (UGamework::Run), every reply
    // length bounded, a reply that is not "Bs" or answers no request dropping the connection, the login's e-mail copied in the
    // room it has, the message records under a lock. The server is the player's (the option or the Settings box), else
    // the automatic one (tpw-port's online.txt, read by the update check, or the built-in).
    const tpw::ui::OnlineServerChoice server =
        tpw::ui::ChooseOnlineServer(gOnlineServer, gOnlineServerSetting, gOnlineServerFound);
    for (const std::string& line : server.skipped) tpw::Log("online: %s; not used", line.c_str());
    // A server of the player's own can be their home's address: not in the log.
    if (server.Named() && server.host != tpw::net::kOnlineServerBuiltIn && server.host != gOnlineServerFound)
        tpw::HideInLog(server.host, "<own server>");
    tpw::online::boss::SetServer(server.host);
    tpw::Log("online: the online server is %s, from %s (the ports are online.sam's)", server.host.c_str(),
             server.Describe());
#else
    if (!gOnlineServer.empty() || !gOnlineServerSetting.empty())
        tpw::Log("online: the online server needs TPW_PORT_FIX; the game cannot connect");
#endif
    if (!packs.empty()) {
        tpw::launcher::UsePacks(packs);
#ifdef TPW_PORT_FIX
        // Only when a pack is in use: a pack's logo or loading picture may be of another shape (src/engine/tb_splash.cpp).
        gPortPackPictures = !tpw::PackDirs().empty();
#endif
    }
    // The language (platform/language_pack.h): its folder lang/<Name> in the language root, laid over the game folder.
    // The edition's own (English in the European game folder, American in the US one) needs no folder.
    if (!language.empty()) {
        const std::string own = config.edition == "stp" ? "American" : "English";
        if (tpw::UseLanguagePack(languageRoot, language, own))
            tpw::Log("language: %s, from %s", language.c_str(), tpw::PathText(tpw::LanguagePackFolder()).c_str());
        else if (language == own)
            tpw::Log("language: %s, the edition's own", language.c_str());
        else {
            tpw::LogRawF("launcher: --language %s: no folder lang/%s in the language root \"%s\" (--language-root)\n",
                         language.c_str(), language.c_str(), tpw::PathText(languageRoot).c_str());
            return 1;
        }
    }

    // The preload is waited for behind the bar; a start with --game is counted from here.
    tpw::launcher::StartGame();

    // 4:3 leaves the game's own sizes alone (the 1280 x 1024 preset stays 5:4); anything wider widens the screen.
#ifdef TPW_PORT_FIX
    bool screenShape = false;
#if defined(__APPLE__)
    // Fill Around Camera in full screen: the whole panel, so its own shape (launcher/fill_notch.h); the options panel's
    // shape nearest to it plays at it (gPortScreenShapeWide, include/TPSettings.h).
    if (!aspectGiven && gFillNotch) {
        const SDL_DisplayMode* screen = ScreenMode();
        screenShape = screen != nullptr &&
                      tpw::launcher::StartShape(true, config.debugOptions[1] != 0 && !config.background, screen->w, screen->h,
                                                aspectWide, aspectHigh);
        if (screenShape) {
            gPortScreenShapeWide = aspectWide;
            gPortScreenShapeHigh = aspectHigh;
        }
    }
#endif
    if (!aspectGiven && !screenShape && !ScreenAspect(aspectWide, aspectHigh)) {
        aspectWide = kDefaultAspectWide;
        aspectHigh = kDefaultAspectHigh;
    }
    gUIWideAspect = aspectWide * 3 == aspectHigh * 4 ? 0.0f : static_cast<float>(aspectWide) / static_cast<float>(aspectHigh);
    tpw::Log("aspect: %d:%d%s", aspectWide, aspectHigh,
             gUIWideAspect == 0.0f ? " (the original 4:3 layout)" : screenShape ? " (the screen's own, Fill Around Camera)" : "");
    gUIHighPresets = 1;
    // The Esc menu's "Enter Full Screen" / "Exit Full Screen" button (include/ui_mainmenu.h): the window's own switch, shown
    // only while it can act (platform/window.cpp; never with --background). For this run only: the Settings box's Full screen
    // still says how the next game starts.
    gPortFullScreenHooks.canToggle = tpw::CanToggleFullScreen;
    gPortFullScreenHooks.isFullScreen = tpw::IsFullScreen;
    gPortFullScreenHooks.toggle = tpw::ToggleFullScreen;
    // The park map's destroy callback at the quit asks the advisor of a world already deleted (include/ui_main.h).
    gPortNoWorldAdvisorGuard = true;
    // The key tables get a character key as the layout's plain key, the PC's virtual key, so Option and Shift cheats match (TPMain.h).
    gPortPlainKey = tpw::PlainKeyCharacter;
    // The world sprite passes preserve opaque depth and blend soft edges (PortSpriteFringe.h).
    tpw::spritefringe::enabled = true;
    // The cut-out textures' alpha test on a card whose filtered alpha falls short of 1.0 (PortOpaqueAlpha.h).
    tpw::opaquealpha::enabled = true;
#ifdef TPW_PORT_FIX
    // tpw-port #125's switches for a driver the Mac's does not behave like, off unless set by hand.
    SetDriverSwitches();
#endif
    // The fixes of samueleagle91 (tpw-port PRs #2, #5, #7, #12 and #13): the advisor's aspect (TPAdvisor.h), the Options
    // panel as a 4:3 panel (UI_Base.h), the signs' text (TrueTypeRender.h) and the spawns from the script code (analyser.h).
    gPortAdvisorAspect = true;
    gPortWidePanel = true;
    gPortSignText = true;
    // A translation written in Cyrillic draws its signs in code page 1251 (TrueTypeRender.h, platform/language_pack.h).
    gPortSignCodePage = tpw::LanguagePackCodePage();
    gPortScriptCode = true;
    // The ride context read as the tag_sMesh it is (rsse.h; samueleagle91, tpw-port PR #25).
    gPortRideCtx = true;
    // The 2D map's pointer, zoom and view in the unit space and at the interface size (UI_Base.h; samueleagle91, tpw-port
    // PR #24).
    gPortWideMap = true;
    // The pointer that leaves the game's window leaves its UI's windows too, so the camera's edge scroll stops (UI_Base.h;
    // samueleagle91, tpw-port PR #120).
    tpw::gPortPointerLeft = UI_DevicePointerOut;
    // The preset is the size the game renders at, not the window's; a machine whose framebuffers are smaller gets the
    // largest preset that fits. TPW_LARGEST_GAME_SIZE stands in for the machine's limit, to check the fallback.
    if (resolution > 0) {
        const char* forced = std::getenv("TPW_LARGEST_GAME_SIZE");
        const int limit = forced != nullptr ? std::atoi(forced) : tpw::LargestGameSize();
#if defined(__ANDROID__)
        // Start at Full HD unless the player has saved a size or supplied an explicit size or aspect.
        if (!resolutionGiven && !aspectGiven) {
            namedWide = 1920;
            namedHigh = 1080;
        }
#endif
        if (namedWide > 0 && (limit <= 0 || (namedWide <= limit && namedHigh <= limit))) {
            gPortStartWide = namedWide;
            gPortStartHigh = namedHigh;
            gUIWideAspect = UI_SizeAspect(namedWide, namedHigh);
            resolution = UI_ClosestPreset(namedWide, namedHigh, gUIWideAspect);
            aspectWide = namedWide;
            aspectHigh = namedHigh;
            tpw::Log("resolution: %dx%d, whatever the aspect", namedWide, namedHigh);
        } else {
            resolution = FittingPreset(resolution, limit);
        }
        ScreenPixels(gPortScreenWide, gPortScreenHigh);
        // The options panel's slider changes the size while the game runs and keeps the choice in Config.tcf, which the next
        // start opens at; --resolution names one start's size and leaves the saved choice alone (include/TPSettings.h).
        gPortLiveResolution = true;
        gUIFullWindows = new std::unordered_set<const InterfaceWindow*>;
        gPortLargestGameSize = limit;
        gStartAtSavedSize = !resolutionGiven;
        gStartAtSavedShape = !aspectGiven;
    }
#else
    tpw::Log("aspect: 4:3 (a build without the port's fixes has the original layout only)");
    if (resolution > 7) {
        tpw::Log("resolution: a build without the port's fixes has Resolution.sam's presets only; 2048x1536");
        resolution = 7;
    }
#endif

    // The size the game renders at, for the log file (the preset's size at the aspect above).
#ifdef TPW_PORT_FIX
    {
        int32_t gameWide = 0;
        int32_t gameHigh = 0;
        if (resolution > 0) UI_PresetSize(resolution, gUIWideAspect, gameWide, gameHigh);
        if (gPortStartWide > 0) {
            gameWide = gPortStartWide;
            gameHigh = gPortStartHigh;
        }
        tpw::LogFileF("game size: %dx%d (preset %d), aspect %d:%d, %s, %s", gameWide, gameHigh, resolution, aspectWide,
                      aspectHigh, config.debugOptions[1] != 0 && !config.background ? "full screen" : "in a window",
                      config.fit ? "scaled to the window" : "drawn into the window directly");
    }
#else
    tpw::LogFileF("game size: preset %d, aspect 4:3", resolution);
#endif

    tpw::LogFileF("renderer: %s asked for; %s in use%s", tpw::gfx::Name(tpw::gfx::Requested()),
                  tpw::gfx::Name(tpw::gfx::Chosen()),
                  tpw::gfx::Available(tpw::gfx::Api::Vulkan) ? "" : " (this build has OpenGL only)");
#ifdef TPW_PORT_FIX
    // TPW_PORT_FIX setsync RunGame | Mac: the settings files had one writer | Port: the game holds the user folder's lock while it runs | Why: the launcher's Settings box writes the same files, and never while the game can (launcher/ui/game_settings.h)
    tpw::ui::GameFileLock gameFiles;
    if (!gameFiles.Take(config.userDir, 1000))
        tpw::Log("settings: another game or launcher has %s; playing anyway", config.userDir.u8string().c_str());
#endif
    const int result = RunGame(resolution);
#ifdef TPW_PORT_FIX
    gameFiles.Release();
#endif
    Report();
    gReopenLauncher = gBackToLauncher;
    tpw::SoundDevice::StopWatchers();   // a module still alive here: SDL_Quit destroys the streams its watcher pulls
    SDL_Quit();
    return result;
}
}  // namespace

#ifdef __ANDROID__
void SetAndroidOnlineServerFound(const char* host) {
    if (tpw::net::ValidHost(host)) gAndroidOnlineServerFound = host;
}

void InitAndroidSamTables() {
    static const bool registered = [] { RegisterSamTables(); return true; }();
    (void)registered;
}

int TpwLauncherMain(int argc, char** argv) {
#else
int main(int argc, char** argv) {
#endif
    // --version and --help need no log file; every other run opens one before anything logs, and ends it with how the
    // run ended (exit: code N here; a crash or an abort writes its own from the signal handler).
    gArgc = argc;
    gArgv = argv;
    std::string dataDir;
    const int early = EarlyOptions(argc, argv, dataDir);
    if (early >= 0) return early;
    // The game's own process on a Mac (launcher/game_app.h): macOS opened it in no folder of ours, so it moves to the
    // launcher's working folder first, and every relative path in the arguments means what it meant to the launcher.
    const std::string fromLauncher = tpw::launcher::FromLauncherFolder(argc, argv);
    const bool moved = !fromLauncher.empty() && chdir(fromLauncher.c_str()) == 0;
    // macOS: a run with a window goes on from the application bundle beside the program (launcher/app_bundle.h), with the
    // same arguments and process; it comes back here only when it cannot, and the log opens once either way.
    std::string bundleNote;
    tpw::launcher::RunFromAppBundle(argc, argv, IconDataFolder(dataDir), bundleNote);
    OpenLog(argc, argv, dataDir);
#ifdef _WIN32
    // UTF-8 (65001) from Windows 10 1903 (launcher/win/tpw_launcher.manifest); any other is an older Windows or a lost manifest.
    tpw::Log("windows: process code page %u", GetACP());
#endif
    std::atexit(LogExitAtExit);
    RegisterSamTables();
    // The arena starts on a 4 GB boundary (platform/arena.cpp): its offsets are then the low halves of its addresses, and the
    // translation's words read through gMslMacAddressHigh (the deques' block tables) name the same bytes as its Ptr32s.
    if (const uintptr_t arena = reinterpret_cast<uintptr_t>(tpw::ArenaBase()); (arena & 0xffffffffu) == 0)
        gMslMacAddressHigh = static_cast<uint64_t>(arena) >> 32;
    else
        tpw::Log("arena: at %p, not on a 4 GB boundary (the online chat's queue cannot work)", reinterpret_cast<void*>(arena));
    if (bundleNote.empty()) bundleNote = tpw::launcher::TakeBundleNote();
    if (!bundleNote.empty()) tpw::Log("app bundle: %s", bundleNote.c_str());
#if defined(__APPLE__)
    if (const std::string gameBundle = tpw::launcher::CurrentGameBundle(); !gameBundle.empty())
        tpw::Log("app bundle: running from %s (the game's own application: the Dock, Cmd-Tab and Force Quit name the game)", gameBundle.c_str());
#elif defined(_WIN32)
    if (const std::string gameExe = tpw::launcher::CurrentGameBundle(); !gameExe.empty()) {
        // Before any window: the taskbar groups a window by the AppUserModelID its process has when the window is made.
        tpw::Log("game program: running from %s (the game's own: the taskbar, Alt+Tab and the Task Manager name the game)",
                 gameExe.c_str());
        tpw::launcher::NameGameProcess(std::filesystem::u8path(gameExe).filename().u8string() == tpw::launcher::GameExeName(true));
    }
#endif
    if (!fromLauncher.empty())
        tpw::Log("from the launcher window's Play, in its folder %s%s", fromLauncher.c_str(),
                 moved ? "" : " (which could not be moved to: relative paths are taken from this process's folder)");
    const int code = LauncherMain(argc, argv);
    LogExit(code);
    if (gReopenLauncher) ReopenLauncher(argc, argv);
    // "Update and Relaunch" of an AppImage: the new one is started and watched from here, with the window gone.
    namespace appimage = tpw::ui::appimage;
    if (appimage::Relaunch next; appimage::TakeRelaunch(next))
        appimage::Finish(next, appimage::KeptArguments(argc, argv), appimage::ProcessStarter(next.place),
                         [](const std::string& line) { tpw::Log("%s", line.c_str()); });
    return code;
}
