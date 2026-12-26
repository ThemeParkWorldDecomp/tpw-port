// window.h: the launcher's own window: about 925 x 685 points, resizable, sharp on high-density screens, running the
// screens of launcher_ui.h until the player presses Play or closes it. Closed, it is gone when this returns; after Play it
// stays on the Starting screen until the game's window is shown (CloseStartingWindow). launcher/main.cpp opens it when
// no --game is given.
#pragma once
#include <string>
#include <vector>

#include "backend.h"
#include "launcher_ui.h"

namespace tpw::ui {

enum class WindowOutcome {
    Play,    // `choice` says what to start
    Quit,    // the window was closed (or an update relaunches: the update script waits for this process to end)
    Failed,  // `err` says why
};

// Where the window opens: centred on an SDL display (0: SDL's choice), and in front or, for a test run on a screen
// someone is working on, behind the other windows without taking the focus (the launcher's --display and --background).
struct WindowPlacement {
    SDL_DisplayID display = 0;
    bool background = false;
    // A test run (the launcher's --frames, --dump-frames, --dump-every and --dump-limit, as the game's window has
    // them): quit with Quit after this many drawn frames (0: never), and save the drawn frames as frame-NNNN.bmp in
    // dumpDir (empty: none), each one that differs from the one before it, every dumpEvery'th of those, at most
    // dumpLimit pictures.
    int maxFrames = 0;
    std::string dumpDir;
    int dumpEvery = 1;
    int dumpLimit = 200;
    // Scripted left clicks in this window (the launcher's --window-click X,Y@F): at point (x, y) of the window, pressed
    // before drawn frame F (from 1) and released before frame F + 1.
    struct Click {
        int frame;
        float x, y;
    };
    std::vector<Click> clicks;
    // Scripted wheel turns (the launcher's --window-wheel X,Y,NOTCHES@F): the pointer at (x, y), before drawn frame F.
    struct Wheel {
        float x = 0, y = 0, notches = 0;
        int frame = 0;
    };
    std::vector<Wheel> wheels;
    // Scripted drops (the launcher's --window-drop PATH@F): the file or folder dragged over the window before drawn frame
    // F and let go before frame F + 15, as a drop from the Finder or Explorer.
    struct Drop {
        std::string path;
        int frame = 0;
    };
    std::vector<Drop> drops;
    // The window's size at open, in points (the launcher's --window-size WxH, a test run); 0: the start size.
    int width = 0, height = 0;
    // The launcher's log (launcher/main.cpp: stderr and the log file, platform/log_file.h) for the window's own report
    // lines (a scripted click, a dumped frame, Play); null: stderr only. The line comes without a newline.
    void (*log)(const char* line) = nullptr;
    // Called once when this window starts SDL's video itself (the log file's display line); null: nothing.
    void (*videoStarted)() = nullptr;
    // Called once the window is on screen (macOS: the application menu is named after the launcher from then on).
    void (*windowShown)() = nullptr;
    // Called with the window as soon as it is made (before it is shown; `changed` false) and again each time an import
    // ends or the data folder changes (`changed` true), with the data folder of the moment: the launcher's Dock or
    // taskbar icon, and once it may have changed the installer's application or Start menu shortcut too
    // (launcher/app_icon.h: the game's own icon.png, or the stand-in). Null: nothing.
    void (*windowIcon)(SDL_Window* window, const char* dataFolder, bool changed) = nullptr;
    // The folder holding the bare program, for the update check (updater.h FindInstall): on macOS the folder that holds
    // the .app the launcher runs from (launcher/app_bundle.h ProgramFolder); empty: SDL_GetBasePath.
    std::string programFolder;
    // The folder of the log file, which the About box's Show logs opens (empty: no such button).
    std::string logsFolder;
    // What the About box's Show logs calls first, to select the log file in the file manager (null: it opens the folder).
    ShowLogsFn showLogs = nullptr;
    // What the About box's Export logs calls (null: no such button).
    ExportLogsFn exportLogs = nullptr;
    // The build's mods (a build with the port's fixes: launcher/main.cpp, platform/mods.h), which the header's Mods
    // button shows; `mods` false: no such button.
    bool mods = false;
    std::vector<ModRow> modRows;
    std::function<std::vector<ModRow>()> modsReader;
    // The game's own settings (a build with the port's fixes: launcher/main.cpp), which the Settings box's Game options
    // section shows and changes; `gameSettings` false: no such section.
    bool gameSettings = false;
    GameSettingsSource gameSource;
};

// Initialises SDL's video subsystem if it is not yet, and leaves it initialised. On Play the window is not closed: it
// stays on the Starting screen (the screen it was on, dimmed, with a progress bar) until CloseStartingWindow.
WindowOutcome RunLauncherWindow(ImportBackend& backend, LaunchChoice& choice, std::string& err,
                                const WindowPlacement& placement = {});

// After Play: draws the Starting screen once with the bar at `fraction` (-1: moving without a number), after taking every
// waiting event off SDL's queue (the game's window is not shown yet; only the launcher window's close and quit are acted
// on). False when the player closed the window or quit. True and nothing drawn when there is no such window (--play).
// The OpenGL context current on the thread stays current.
bool DrawStartingWindow(float fraction);
// Closes the window RunLauncherWindow left open on Play (nothing when there is none).
void CloseStartingWindow();

}  // namespace tpw::ui
