// platform_tests.cpp: checks of the platform layer that need no window: path mapping over
// a scratch game folder and user folder, directory searches, the CD check and debug
// options calls, key tables, string helpers. Run by ctest ("platform"); exits nonzero on
// the first failure.
#include <unistd.h>
#include <SDL3/SDL.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "Ptr32.h"
#include "dialogs.h"
#include "email.h"
#include "content_overlay.h"
#ifdef TPW_PORT_FIX
#include "SavedMods.h"
#endif
#include "gold_rides.h"
#include "tpi_content.h"
#include "language_pack.h"
#include "packs.h"
#include "TbAudioSystem.h"
#include "platform.h"
#include "platform/arena.h"
#include "platform/indirectx.h"
#include "platform/ltms.h"
#include "platform/macdoze.h"
#include "platform/macdoze_system.h"
#include "platform/msl.h"
#include "platform/samsutils.h"
#include "platform/upixels.h"
#include "ui_ime.h"
#include "TbIRLE4bitFont.h"
#include "UI_Base.h"
#include "fit.h"
#include "guest_panel.h"
#include "handoff.h"
#include "gdi_text.h"
#include "resource_fork.h"
#include "CMpegBase.h"
#include "FS_MasterSave.h"
#include "CSprocketsModule.h"
#include "TbSoundBank.h"
#include "TbSoundPipeChannel.h"
#include "sound_device.h"
#include "sound_module.h"

namespace fs = std::filesystem;

static int gChecks = 0;

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        ++gChecks;                                                                          \
        if (!(condition)) {                                                                 \
            std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);     \
            std::exit(1);                                                                   \
        }                                                                                   \
    } while (0)

static void Touch(const fs::path& path, const char* text = "x") {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

// Two host paths that name the same entry. On a file system that ignores case a lookup
// may answer in the caller's spelling instead of the disk's, so paths are compared folded
// (ASCII letters only, in the host's own characters: string() throws on Windows for a
// Hebrew or Japanese name the ANSI code page lacks).
static bool Same(const fs::path& a, const fs::path& b) {
    auto fold = [](const fs::path& path) {
        auto text = path.lexically_normal().native();
        for (auto& c : text)
            if (c >= 'A' && c <= 'Z') c = static_cast<fs::path::value_type>(c - 'A' + 'a');
        return text;
    };
    return !a.empty() && fold(a) == fold(b);
}

static std::string Join(const std::vector<std::string>& parts) {
    std::string out;
    for (const std::string& part : parts) out += "/" + part;
    return out;
}

// setenv and unsetenv, which Windows' C runtime has as _putenv_s (an empty value removes the variable there). SDL reads
// its own copy of the environment (SDL_AUDIO_DRIVER, the sound hooks), made the first time anything asks it, so that copy
// is set too (as in tests/host_no_sound_device.cpp).
static void SetEnv(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value, true);
}

static void UnsetEnv(const char* name) {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
    SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), name);
}

static void TestPaths(const fs::path& scratch) {
    tpw::Config& config = tpw::config();
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    config.logToStderr = false;
    Touch(config.gameDir / "data" / "ui" / "Here2000.txt", "");
    Touch(config.gameDir / "data" / "Language" / "American" / "strings.txt");
    Touch(config.gameDir / "data" / "sound.sam");
    Touch(config.gameDir / "data" / "sound.sam.finfo");   // the disc dump's side files
    Touch(config.gameDir / "data" / "sound.sam.rsrc");
    Touch(config.gameDir / "data" / "notes.rsrc");        // a real file that happens to end in .rsrc
    fs::create_directories(config.userDir);

    // Mac, Windows and host separators, the project and CD prefixes, "." and doubled separators.
    CHECK(Join(tpw::SplitGamePath("data:ui:Here2000.txt")) == "/data/ui/Here2000.txt");
    CHECK(Join(tpw::SplitGamePath("data\\ui\\Here2000.txt")) == "/data/ui/Here2000.txt");
    CHECK(Join(tpw::SplitGamePath(":data::ui/Here2000.txt")) == "/data/ui/Here2000.txt");
    CHECK(Join(tpw::SplitGamePath("TPW:Theme Park Data:data:sound.sam")) == "/data/sound.sam");
    CHECK(Join(tpw::SplitGamePath("Theme Park:Theme Park Data:data:ui:Here2000.txt")) == "/data/ui/Here2000.txt");
    CHECK(Join(tpw::SplitGamePath(".:data:.:sound.sam")) == "/data/sound.sam");
    CHECK(tpw::SplitGamePath("").empty());
    CHECK(tpw::SplitGamePath(tpw::kProjectDirMac).empty());

    // Lookups ignore case and find folders as well as files.
    CHECK(Same(tpw::FindHostPath("DATA:UI:here2000.TXT"), config.gameDir / "data" / "ui" / "Here2000.txt"));
    CHECK(Same(tpw::FindHostPath("data:language"), config.gameDir / "data" / "Language"));
    CHECK(tpw::FindHostPath("data:missing.sam").empty());
    CHECK(Same(tpw::FindHostPath(""), config.userDir));

    // Writing goes to the user folder, which then wins the lookup; the game folder is untouched.
    const fs::path saved = tpw::HostPathForWriting("save:config.tcf");
    CHECK(Same(saved, config.userDir / "save" / "config.tcf"));
    CHECK(fs::is_directory(config.userDir / "save"));
    Touch(saved);
    CHECK(Same(tpw::FindHostPath("Save:Config.tcf"), saved));
    CHECK(Same(tpw::HostPathForWriting("SAVE:users:1Tess:gms.dat"), config.userDir / "save" / "users" / "1Tess" / "gms.dat"));
    CHECK(!fs::exists(config.userDir / "save" / "users" / "1Tess" / "gms.dat") && fs::is_directory(config.userDir / "save" / "users" / "1Tess"));
    Touch(tpw::HostPathForWriting("data:sound.sam"), "override");
    CHECK(Same(tpw::FindHostPath("data:sound.sam"), config.userDir / "data" / "sound.sam"));
    CHECK(!fs::exists(config.gameDir / "save"));

    // Attributes and folders, the Win32 way.
    CHECK(NS_MacDoze::GetFileAttributes("data:ui:Here2000.txt") == 0x80);
    CHECK(NS_MacDoze::GetFileAttributes("DATA") == 0x10);
    CHECK(NS_MacDoze::GetFileAttributes("data:nothing") == 0xffffffffu);
    CHECK(NS_MacDoze::CreateDirectory("save:users", nullptr) == 0);        // made above
    CHECK(NS_MacDoze::CreateDirectory("save:online", nullptr) == 1);
    CHECK(fs::is_directory(config.userDir / "save" / "online"));
    CHECK(NS_MacDoze::CreateDirectory("data", nullptr) == 0);              // exists in the game folder

    // Listings merge both folders, user entries first, without the dump's side files.
    const auto data = tpw::ListGameFolder("data:");
    std::string names;
    for (const tpw::DirEntry& entry : data) names += entry.name + (entry.isDirectory ? "/ " : " ");
    CHECK(names == "sound.sam Language/ notes.rsrc ui/ ");
    CHECK(tpw::ListGameFolder("data:nowhere").empty());

    // A name with characters Windows refuses (a park saved as "Test?") is written, found and listed under that name; a
    // file named with a '%' before stays found.
    const fs::path park = tpw::HostPathForWriting("save:users:1Tess:jungle:Test?<\"|*>%.TPWS");
    Touch(park);
    CHECK(fs::exists(park));
    CHECK(Same(tpw::FindHostPath("SAVE:users:1Tess:jungle:test?<\"|*>%.tpws"), park));
    Touch(config.userDir / "save" / "users" / "1Tess" / "jungle" / "100%.TPWS");
    CHECK(Same(tpw::FindHostPath("save:users:1Tess:jungle:100%.TPWS"),
               config.userDir / "save" / "users" / "1Tess" / "jungle" / "100%.TPWS"));
    std::string parks;
    for (const tpw::DirEntry& entry : tpw::ListGameFolder("save:users:1Tess:jungle:")) parks += entry.name + " ";
    CHECK(parks == "100%.TPWS Test?<\"|*>%.TPWS ");
}

// Asset packs (packs.h) come after the user folder and before the game folder, the first pack before the next, and only
// with the files a pack may hold: never another kind of file, nor a folder named like a game file.
static void TestPacks(const fs::path& scratch) {
    CHECK(tpw::PackMayHold("data/init/640/Splash_American.tga"));
    CHECK(tpw::PackMayHold("DATA/INIT/640/SPLASH_AMERICAN.TGA"));
    CHECK(tpw::PackMayHold("data/fonts/x.ttf.rsrc"));   // a resource fork goes by its file
    CHECK(!tpw::PackMayHold("data/levels/fantasy/global.sam"));
    CHECK(!tpw::PackMayHold("data/extra.txt"));
    CHECK(!tpw::PackMayHold("data/init/README"));
    CHECK(!tpw::PackMayHold("data/init/.x.tga"));
    CHECK(!tpw::PackMayHold("data/levels/fantasy/features/bfbin.wad/x.tga"));   // a folder whose name holds a dot
    CHECK(!tpw::PackMayHold("data/levels/fantasy/global.sam/x.tga"));
    CHECK(!tpw::PackMayHold("data/.hidden/x.tga"));
    // A sound bank and its index alike, and only in the folders the game keeps the banks in.
    for (const char* folder : {"data/global/sound/", "data/global/Speech/", "data/levels/fantasy/Sound/",
                               "data/levels/jungle/Speech/", "data/levels/space/Music/"}) {
        CHECK(tpw::PackMayHold(std::string(folder) + "bank.sdt"));
        CHECK(tpw::PackMayHold(std::string(folder) + "bank.map"));
    }
    for (const char* folder : {"data/", "data/init/", "data/levels/fantasy/", "data/levels/fantasy/features/",
                               "data/levels/Sound/"}) {
        CHECK(!tpw::PackMayHold(std::string(folder) + "bank.sdt"));
        CHECK(!tpw::PackMayHold(std::string(folder) + "bank.map"));
    }
    // A translation (tpw-port issue #128): a language folder's own files, the speech's lip movements and the interface's
    // wad, each only where the game keeps it.
    for (const char* file : {"data/Language/English/UITEXT.str", "DATA/LANGUAGE/AMERICAN/THOUGHTS.STR",
                             "data/Language/English/swears.txt", "data/Language/English/alloweds.txt",
                             "data/Language/English/bankrupt.MD2", "data/Language/English/MBToUni.dat",
                             "data/Language/English/residx.dat", "data/Language/German/UniToMB.dat",
                             "data/global/Speech/lips.WAD", "data/global/speech/lips.wad",
                             "data/levels/fantasy/speech/lips/sp_001.LIP", "data/levels/space/Speech/lips/sp_002.lip",
                             "data/ui.wad", "DATA/UI.WAD", "data/Language/English/UITEXT.str.rsrc"})
        CHECK(tpw::PackMayHold(file));
    for (const char* file : {"data/Language/UITEXT.str", "data/Language/English/more/UITEXT.str", "data/UITEXT.str",
                             "data/levels/fantasy/UITEXT.str", "data/x.dat", "data/global/x.txt", "data/x.md2",
                             "data/Language/English/x.sam", "data/Language/English/x.wad", "data/language/.str",
                             "data/global/Speech/other.wad", "data/global/lips.wad", "data/lobby.wad", "data/levels/ui.wad",
                             "data/levels/fantasy/features/bfbin.wad", "data/levels/fantasy/lips/sp_001.lip",
                             "data/levels/fantasy/speech/sp_001.lip", "data/levels/fantasy/features/lips/sp_001.lip",
                             "data/levels/speech/lips/sp_001.lip", "data/global/Speech/lips/lips.wad",
                             "data/levels/fantasy/speech/lips/sp_001.wad"})
        CHECK(!tpw::PackMayHold(file));

    tpw::Config& config = tpw::config();
    const fs::path gameDir = config.gameDir;   // TestPaths' folders, which later tests use
    const fs::path userDir = config.userDir;
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    const fs::path first = scratch / "pack-b";
    const fs::path second = scratch / "pack-a";
    const fs::path features = fs::path("data") / "levels" / "fantasy" / "features";
    Touch(config.gameDir / "data" / "init" / "640" / "Splash_American.tga");
    Touch(config.gameDir / "data" / "sound.sam");
    Touch(config.gameDir / features / "bfbin.wad");
    Touch(config.userDir / "data" / "sound.sam");
    Touch(first / "data" / "init" / "640" / "splash_american.tga");
    Touch(first / "data" / "logo.tga");
    Touch(first / "data" / "sound.sam");
    Touch(first / "data" / "extra.txt");
    Touch(first / features / "BFBIN.WAD" / "x.tga");   // put there by hand, or unpacked by older rules
    Touch(second / "DATA" / "init" / "640" / "Splash_American.tga");
    Touch(config.gameDir / "data" / "Language" / "English" / "UITEXT.str");
    Touch(config.gameDir / "data" / "ui.wad");
    Touch(second / "data" / "Language" / "English" / "uitext.str");
    Touch(second / "data" / "Language" / "English" / "extra.sam");
    Touch(first / "data" / "ui.wad");
    tpw::PackDirs() = {first, second};

    CHECK(tpw::IsGameFile("data/levels/fantasy/features/bfbin.wad"));
    CHECK(tpw::IsGameFile("DATA/Levels/fantasy/features/BFBIN.WAD"));
    CHECK(!tpw::IsGameFile("data/levels/fantasy/features"));   // a folder
    CHECK(!tpw::IsGameFile("data/nowhere.wad"));

    CHECK(Same(tpw::FindHostPath("data:init:640:Splash_American.tga"), first / "data" / "init" / "640" / "splash_american.tga"));
    CHECK(Same(tpw::FindHostPath("data:sound.sam"), config.userDir / "data" / "sound.sam"));   // the user folder still wins
    CHECK(tpw::FindHostPath("data:extra.txt").empty());   // in a pack, but not a file a pack may hold
    CHECK(Same(tpw::FindHostPath("data:Language:English:UITEXT.str"),
               second / "data" / "Language" / "English" / "uitext.str"));   // a translation's text
    CHECK(Same(tpw::FindHostPath("data:ui.wad"), first / "data" / "ui.wad"));
    CHECK(tpw::FindHostPath("data:Language:English:extra.sam").empty());
    std::string english;
    for (const tpw::DirEntry& entry : tpw::ListGameFolder("data:Language:English:")) english += entry.name + " ";
    CHECK(english == "uitext.str ");
    {
        // The edition's own language beside a pack's translation (old_text_tables.cpp): the game folder's files only.
        tpw::WithoutPacks gameFolder;
        CHECK(Same(tpw::FindHostPath("data:Language:English:UITEXT.str"),
                   config.gameDir / "data" / "Language" / "English" / "UITEXT.str"));
        CHECK(Same(tpw::FindHostPath("data:ui.wad"), config.gameDir / "data" / "ui.wad"));
        std::string own;
        for (const tpw::DirEntry& entry : tpw::ListGameFolder("data:Language:English:")) own += entry.name + " ";
        CHECK(own == "UITEXT.str ");
    }
    CHECK(Same(tpw::FindHostPath("data:ui.wad"), first / "data" / "ui.wad"));   // the packs again once it is gone
    CHECK(Same(tpw::FindHostPath("data:levels:fantasy:features:bfbin.wad"), config.gameDir / features / "bfbin.wad"));
    const auto data = tpw::ListGameFolder("data:");
    std::string names;
    for (const tpw::DirEntry& entry : data) names += entry.name + (entry.isDirectory ? "/ " : " ");
    CHECK(names == "sound.sam logo.tga ui.wad init/ Language/ levels/ ");
    const auto listed = tpw::ListGameFolder("data:levels:fantasy:features");
    CHECK(listed.size() == 1 && listed[0].name == "bfbin.wad" && !listed[0].isDirectory);

    tpw::PackDirs().clear();
    CHECK(Same(tpw::FindHostPath("data:init:640:Splash_American.tga"), config.gameDir / "data" / "init" / "640" / "Splash_American.tga"));
    config.gameDir = gameDir;
    config.userDir = userDir;
}

// The films: the game opens them by their Mac CD names (Data:Movies:bf.mov); a folder with the PC CD's films instead
// (BF.TGQ) gives those, while a .mov anywhere, the user folder, a pack or the game folder, still comes first.
static void TestFilms(const fs::path& scratch) {
    tpw::Config& config = tpw::config();
    const fs::path gameDir = config.gameDir;
    const fs::path userDir = config.userDir;
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    const fs::path movies = config.gameDir / "data" / "Movies";
    const fs::path pack = scratch / "pack";
    Touch(movies / "BF.TGQ");
    Touch(movies / "bub.mov");
    Touch(movies / "bub.tgq");
    Touch(movies / "JUG.TGQ");
    Touch(movies / "Grav.mov.tgq");
    Touch(movies / "init.tga.tgq");
    Touch(pack / "data" / "Movies" / "jug.mov");
    Touch(config.userDir / "data" / "Movies" / "roc.mov");
    Touch(movies / "ROC.TGQ");
    tpw::PackDirs() = {pack};

    CHECK(Same(tpw::FindHostPath("Data:Movies:bf.mov"), movies / "BF.TGQ"));
    CHECK(Same(tpw::FindHostPath("DATA:MOVIES:BF.MOV"), movies / "BF.TGQ"));
    CHECK(Same(tpw::FindHostPath("Data:Movies:bf.tgq"), movies / "BF.TGQ"));
    CHECK(Same(tpw::FindHostPath("Data:Movies:bub.mov"), movies / "bub.mov"));               // the .mov first
    CHECK(Same(tpw::FindHostPath("Data:Movies:jug.mov"), pack / "data" / "Movies" / "jug.mov"));   // a pack's .mov too
    CHECK(Same(tpw::FindHostPath("Data:Movies:roc.mov"), config.userDir / "data" / "Movies" / "roc.mov"));
    CHECK(tpw::FindHostPath("Data:Movies:mir.mov").empty());
    CHECK(tpw::FindHostPath("Data:Movies:grav.mov").empty());     // only a name's .mov becomes .tgq
    CHECK(tpw::FindHostPath("Data:Movies:init.tga").empty());     // and only a film's
    CHECK(tpw::FindHostPath("Data:Movies:.mov").empty());
    // What MOVIE_Play hands QuickTime: the spec of the .mov name, standing for the .tgq.
    unsigned char path[256];
    SamsUtilities::UString::c2pcpy(path, "Data:Movies:plan.mov");
    FSSpec spec{};
    CHECK(FSMakeFSSpec(0, 0, path, &spec) == -43);
    Touch(movies / "Plan.tgq");
    CHECK(FSMakeFSSpec(0, 0, path, &spec) == 0);
    CHECK(Same(tpw::HostPathOfSpec(&spec), movies / "Plan.tgq"));

    tpw::PackDirs().clear();
    config.gameDir = gameDir;
    config.userDir = userDir;
}

// The Gold rides (gold_rides.h): RideConfig.txt's list lays each .wad over the game folder at the installer's place,
// a Gold copy of a base ride in the base file's place, a new ride among the base ones, and the user folder and the
// asset packs still first; off, nothing changes.
static void TestGoldRides(const fs::path& scratch) {
    // The list as the CD writes it: CR LF, lines in threes, backslashes. A blank line, a folder with a trailing
    // separator and a missing flag line do not throw the rest off.
    const auto parsed = tpw::ParseRideConfig("x\r\n_snake_1.wad\r\ndata\\levels\\jungle\\rides\r\n"
                                             "x\r\n_wormhol_33.wad\r\ndata\\levels\\space\\rides\r\n\r\n"
                                             "x\r\n_newride_40.wad\r\nDATA/levels/space/features/\r\n"
                                             "_strengt_34.wad\r\ndata\\levels\\space\\sideshow\r\n");
    CHECK(parsed.size() == 4);
    CHECK(parsed[0].name == "_snake_1.wad" && parsed[0].folder == "data/levels/jungle/rides");
    CHECK(parsed[1].name == "_wormhol_33.wad" && parsed[1].folder == "data/levels/space/rides");
    CHECK(parsed[2].name == "_newride_40.wad" && parsed[2].folder == "data/levels/space/features");
    CHECK(parsed[3].name == "_strengt_34.wad" && parsed[3].folder == "data/levels/space/sideshow");
    CHECK(tpw::ParseRideConfig("").empty());

    tpw::Config& config = tpw::config();
    const fs::path gameDir = config.gameDir;
    const fs::path userDir = config.userDir;
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    const fs::path gold = scratch / "gold";
    const fs::path rides = fs::path("data") / "levels" / "space" / "rides";
    const fs::path features = fs::path("data") / "levels" / "space" / "features";
    Touch(config.gameDir / rides / "_wormhol_33.wad", "base wormhole");
    Touch(config.gameDir / rides / "_wormhol_33.wad.finfo");   // the dump's side file stays hidden
    Touch(config.gameDir / rides / "_alpha_50.wad", "base alpha");
    Touch(config.gameDir / rides / "_zeta_51.wad", "base zeta");
    Touch(config.gameDir / features / "_pulsar_29.wad", "base pulsar");
    Touch(config.gameDir / "data" / "levels" / "space" / "global.sam");
    Touch(config.userDir / features / "_pulsar_29.wad", "user pulsar");
    Touch(gold / "_WORMHOL_33.WAD", "gold wormhole, longer");   // the CD's names in any case
    Touch(gold / "_newride_40.wad", "gold new ride");
    Touch(gold / "_pulsar_29.wad", "gold pulsar");
    Touch(gold / "_shooter_13.wad", "gold shooter");   // a folder the base game here lacks
    Touch(gold / "RideConfig.txt",
          "x\r\n_wormhol_33.wad\r\ndata\\levels\\space\\rides\r\n"
          "x\r\n_newride_40.wad\r\ndata\\levels\\space\\rides\r\n"
          "x\r\n_pulsar_29.wad\r\ndata\\levels\\space\\features\r\n"
          "x\r\n_shooter_13.wad\r\ndata\\levels\\hallow\\sideshow\r\n"
          "x\r\n_lost_99.wad\r\ndata\\levels\\space\\rides\r\n");   // listed, but not on the disc

    size_t missing = 0;
    CHECK(tpw::UseGoldRides(gold, &missing) == 4);
    CHECK(missing == 1);
    CHECK(tpw::GoldRides().size() == 4 && tpw::GoldRides()[0].name == "_wormhol_33.wad");
    CHECK(Same(tpw::GoldRides()[0].host, gold / "_WORMHOL_33.WAD"));

    // Lookups: the Gold copy in the base file's place, a new ride at its place, the user folder still first, a listed
    // ride that is not on the disc as if it were not listed, and the rest of the game folder as before.
    CHECK(Same(tpw::FindHostPath("data:levels:space:rides:_wormhol_33.wad"), gold / "_WORMHOL_33.WAD"));
    CHECK(Same(tpw::FindHostPath("TPW:Theme Park Data:data\\levels\\space\\rides\\_WORMHOL_33.wad"), gold / "_WORMHOL_33.WAD"));
    CHECK(Same(tpw::FindHostPath("data:levels:space:rides:_newride_40.wad"), gold / "_newride_40.wad"));
    CHECK(Same(tpw::FindHostPath("data:levels:hallow:sideshow:_shooter_13.wad"), gold / "_shooter_13.wad"));
    CHECK(Same(tpw::FindHostPath("data:levels:space:features:_pulsar_29.wad"), config.userDir / features / "_pulsar_29.wad"));
    CHECK(tpw::FindHostPath("data:levels:space:rides:_lost_99.wad").empty());
    CHECK(Same(tpw::FindHostPath("data:levels:space:rides:_alpha_50.wad"), config.gameDir / rides / "_alpha_50.wad"));
    CHECK(tpw::FindHostPath("data:levels:space:rides:RideConfig.txt").empty());   // the list itself is not a game file
    CHECK(NS_MacDoze::GetFileAttributes("data\\levels\\space\\rides\\_newride_40.wad") != 0xFFFFFFFFu);

    // Listings: the folder as the installer would have left it, sorted as one, the Gold copy with its own size.
    auto names = [](const std::vector<tpw::DirEntry>& entries) {
        std::string text;
        for (const tpw::DirEntry& entry : entries) text += entry.name + (entry.isDirectory ? "/ " : " ");
        return text;
    };
    const auto listed = tpw::ListGameFolder("data:levels:space:rides");
    CHECK(names(listed) == "_alpha_50.wad _newride_40.wad _wormhol_33.wad _zeta_51.wad ");
    CHECK(listed[2].size == std::strlen("gold wormhole, longer") && listed[1].size == std::strlen("gold new ride"));
    CHECK(listed[0].size == std::strlen("base alpha") && !listed[1].isDirectory && listed[2].fileTime != 0);
    CHECK(names(tpw::ListGameFolder("data:levels:space:features")) == "_pulsar_29.wad ");   // the user's, once
    CHECK(tpw::ListGameFolder("data:levels:space:features")[0].size == std::strlen("user pulsar"));
    CHECK(names(tpw::ListGameFolder("data:levels:space")) == "features/ global.sam rides/ ");
    // The way to a ride the base lacks; the user folder's space/ is first, as always.
    CHECK(names(tpw::ListGameFolder("data:levels")) == "space/ hallow/ ");
    CHECK(names(tpw::ListGameFolder("data:levels:hallow:sideshow")) == "_shooter_13.wad ");
    CHECK(tpw::ListGameFolder("data:levels:hallow:rides").empty());
    // The game's directory search, which the ride database scans the folders with, sees the same.
    NS_MacDoze::_WIN32_FIND_DATAA found{};
    NS_MacDoze::InternalHandle* search = NS_MacDoze::FindFirstFile("data\\levels\\space\\rides\\*.wad", &found);
    CHECK(search != reinterpret_cast<NS_MacDoze::InternalHandle*>(-1));
    std::string searched = found.cFileName;
    while (NS_MacDoze::FindNextFile(search, &found)) searched += std::string(" ") + found.cFileName;
    NS_MacDoze::FindClose(search);
    CHECK(searched == "_alpha_50.wad _newride_40.wad _wormhol_33.wad _zeta_51.wad");

    // A pack's file still comes before a Gold ride (and before the game folder), though a pack holds no .wad.
    // Off: the game folder alone, as before.
    CHECK(tpw::UseGoldRides(fs::path()) == 0);
    CHECK(tpw::GoldRides().empty());
    CHECK(Same(tpw::FindHostPath("data:levels:space:rides:_wormhol_33.wad"), config.gameDir / rides / "_wormhol_33.wad"));
    CHECK(tpw::FindHostPath("data:levels:space:rides:_newride_40.wad").empty());
    CHECK(names(tpw::ListGameFolder("data:levels:space:rides")) == "_alpha_50.wad _wormhol_33.wad _zeta_51.wad ");
    CHECK(names(tpw::ListGameFolder("data:levels")) == "space/ ");
    // No folder is no overlay either, and a folder that holds none of the rides lays none.
    CHECK(tpw::UseGoldRides(scratch / "nowhere", &missing) == 0 && missing == 0);
    CHECK(tpw::UseGoldRides(config.gameDir) == 0);

    // The built-in table: the same 35 rows RideConfig.txt gives (assets/gold_ride_table.h), unique, in the folders the
    // installer used. A folder with the rides but no RideConfig.txt (a download of the rides alone) is placed by it.
    const auto table = tpw::BuiltInGoldRides();
    CHECK(table.size() == 35);
    for (size_t i = 0; i < table.size(); ++i) {
        CHECK(table[i].host.empty());
        for (size_t j = 0; j < i; ++j) CHECK(table[i].name != table[j].name);
    }
    CHECK(table[0].name == "_cards_19.wad" && table[0].folder == "data/levels/fantasy/features");
    CHECK(table[32].name == "_wormhol_33.wad" && table[32].folder == "data/levels/space/rides");
    CHECK(table[34].name == "_strengt_34.wad" && table[34].folder == "data/levels/space/sideshow");
    const fs::path rideless = scratch / "gold-no-list";
    Touch(rideless / "_WORMHOL_33.WAD", "gold wormhole, longer");
    Touch(rideless / "_pulsar_29.wad", "gold pulsar");
    Touch(rideless / "_shooter_13.wad", "gold shooter");
    Touch(rideless / "Helvetica.ttf", "not a ride");
    CHECK(tpw::UseGoldRides(rideless, &missing) == 3);
    CHECK(missing == 32);
    CHECK(tpw::GoldRides().size() == 3 && tpw::GoldRides()[0].name == "_shooter_13.wad");
    CHECK(Same(tpw::FindHostPath("data:levels:space:rides:_wormhol_33.wad"), rideless / "_WORMHOL_33.WAD"));
    CHECK(Same(tpw::FindHostPath("data:levels:hallow:sideshow:_shooter_13.wad"), rideless / "_shooter_13.wad"));
    CHECK(Same(tpw::FindHostPath("data:levels:space:features:_pulsar_29.wad"), config.userDir / features / "_pulsar_29.wad"));
    CHECK(tpw::FindHostPath("data:levels:space:rides:Helvetica.ttf").empty());
    CHECK(names(tpw::ListGameFolder("data:levels:space:rides")) == "_alpha_50.wad _wormhol_33.wad _zeta_51.wad ");
    CHECK(names(tpw::ListGameFolder("data:levels:hallow:sideshow")) == "_shooter_13.wad ");
    // With the list there, the list rules and the table is not mixed in.
    CHECK(tpw::UseGoldRides(gold, &missing) == 4);
    CHECK(tpw::UseGoldRides(fs::path()) == 0);
    config.gameDir = gameDir;
    config.userDir = userDir;
}

#ifdef TPW_PORT_FIX
// A mod's content rides (content_overlay.h): each ride's folder in its parent's place in the game folder, its files
// inside it, a ride with no number in the mod's range, a number twice or the game folder's own folder refused; off,
// nothing changes.
static void TestContentRides(const fs::path& scratch) {
    tpw::Config& config = tpw::config();
    const fs::path gameDir = config.gameDir;
    const fs::path userDir = config.userDir;
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    const fs::path content = scratch / "content";
    const fs::path jungle = fs::path("data") / "levels" / "jungle";
    Touch(config.gameDir / jungle / "rides" / "_snake_1.wad", "base snake");
    Touch(config.gameDir / jungle / "rides" / "Swings" / "swings.sam", "base swings");
    Touch(config.gameDir / jungle / "global.sam");
    // Two rides, a third whose number is the first's, one numbered outside the range, one without its .sam and one
    // the game folder has already. The .sam as the converter writes it: CR LF, tabs, the name in quotes.
    Touch(content / "Data" / "Levels" / "Jungle" / "rides" / "Aztec" / "aztec.sam",
          "#\r\nInfo.Id\t\t\t1187\r\nInfo.Name\t\t\"Aztec Bounce\"\r\nInfo.DownloadedRideNumber\t201\r\n");
    Touch(content / "Data" / "Levels" / "Jungle" / "rides" / "Aztec" / "textures" / "azte01.tga", "aztec texture");
    Touch(content / "Data" / "Levels" / "Jungle" / "rides" / "Aztec" / "aztec.md2", "aztec model");
    Touch(content / "data" / "levels" / "jungle" / "rides" / "jack" / "jack.sam", "Info.DownloadedRideNumber 201\n");
    Touch(content / "data" / "levels" / "space" / "sideshow" / "pong" / "PONG.SAM",
          "Info.Name Pong\nInfo.DownloadedRideNumber 202\n");
    Touch(content / "data" / "levels" / "space" / "rides" / "low" / "low.sam", "Info.DownloadedRideNumber 33\n");
    Touch(content / "data" / "levels" / "space" / "rides" / "bare" / "bare.md2");
    Touch(content / "data" / "levels" / "jungle" / "rides" / "swings" / "swings.sam", "Info.DownloadedRideNumber 210\n");

    std::vector<std::string> refused;
    CHECK(tpw::FindContentRides(content).size() == 3);   // no game folder to refuse the swings against
    CHECK(tpw::UseContentRides({content}, config.gameDir, &refused) == 2);
    CHECK(refused.size() == 4);
    const auto& rides = tpw::ContentRides();
    CHECK(rides.size() == 2 && rides[0].folder == "data/levels/jungle/rides/aztec" && rides[0].number == 201);
    CHECK(rides[0].title == "Aztec Bounce" && Same(rides[0].host, content / "Data" / "Levels" / "Jungle" / "rides" / "Aztec"));
    CHECK(rides[1].folder == "data/levels/space/sideshow/pong" && rides[1].number == 202 && rides[1].title == "Pong");

    // Lookups: a ride's files at their place in the game folder, in any case; the user folder still first; the
    // refused rides and the rest of the game folder as before.
    const fs::path aztec = content / "Data" / "Levels" / "Jungle" / "rides" / "Aztec";
    CHECK(Same(tpw::FindHostPath("data:levels:jungle:rides:aztec:aztec.sam"), aztec / "aztec.sam"));
    CHECK(Same(tpw::FindHostPath("data\\levels\\JUNGLE\\rides\\AZTEC\\textures\\AZTE01.tga"), aztec / "textures" / "azte01.tga"));
    CHECK(Same(tpw::FindHostPath("data:levels:jungle:rides:aztec"), aztec));
    CHECK(tpw::FindHostPath("data:levels:jungle:rides:aztec:missing.md2").empty());
    CHECK(tpw::FindHostPath("data:levels:jungle:rides:jack:jack.sam").empty());
    CHECK(Same(tpw::FindHostPath("data:levels:jungle:rides:swings:swings.sam"),
               config.gameDir / jungle / "rides" / "Swings" / "swings.sam"));
    Touch(config.userDir / jungle / "rides" / "aztec" / "aztec.md2", "user aztec");
    CHECK(Same(tpw::FindHostPath("data:levels:jungle:rides:aztec:aztec.md2"), config.userDir / jungle / "rides" / "aztec" / "aztec.md2"));
    fs::remove_all(config.userDir);

    // Listings: the ride's folder among the base rides, the way to a theme folder the base game here lacks, and the
    // inside of the ride's folder.
    auto names = [](const std::vector<tpw::DirEntry>& entries) {
        std::string text;
        for (const tpw::DirEntry& entry : entries) text += entry.name + (entry.isDirectory ? "/ " : " ");
        return text;
    };
    CHECK(names(tpw::ListGameFolder("data:levels:jungle:rides")) == "_snake_1.wad Aztec/ Swings/ ");
    CHECK(names(tpw::ListGameFolder("data:levels")) == "jungle/ space/ ");
    CHECK(names(tpw::ListGameFolder("data:levels:space:sideshow")) == "pong/ ");
    CHECK(names(tpw::ListGameFolder("data:levels:jungle:rides:aztec")) == "aztec.md2 aztec.sam textures/ ");
    CHECK(names(tpw::ListGameFolder("data:levels:jungle:rides:aztec:textures")) == "azte01.tga ");
    // The game's directory search sees the same.
    NS_MacDoze::_WIN32_FIND_DATAA found{};
    NS_MacDoze::InternalHandle* search = NS_MacDoze::FindFirstFile("data\\levels\\jungle\\rides\\aztec\\*.sam", &found);
    CHECK(search != reinterpret_cast<NS_MacDoze::InternalHandle*>(-1));
    CHECK(std::string(found.cFileName) == "aztec.sam" && !NS_MacDoze::FindNextFile(search, &found));
    NS_MacDoze::FindClose(search);

    // Off: the game folder alone, as before.
    // A second mod's content folder: its rides after the first's, a number or a folder the first has refused.
    const fs::path second = scratch / "second";
    Touch(second / "data" / "levels" / "space" / "sideshow" / "block" / "block.sam", "Info.DownloadedRideNumber 203\n");
    Touch(second / "data" / "levels" / "space" / "sideshow" / "again" / "again.sam", "Info.DownloadedRideNumber 202\n");
    Touch(second / "data" / "levels" / "jungle" / "rides" / "aztec" / "aztec.sam", "Info.DownloadedRideNumber 204\n");
    refused.clear();
    CHECK(tpw::UseContentRides({content, second}, config.gameDir, &refused) == 3 && refused.size() == 6);
    CHECK(tpw::ContentRides()[2].folder == "data/levels/space/sideshow/block" && tpw::ContentRides()[2].number == 203);
    CHECK(Same(tpw::FindHostPath("data:levels:jungle:rides:aztec:aztec.sam"), aztec / "aztec.sam"));
    CHECK(names(tpw::ListGameFolder("data:levels:space:sideshow")) == "block/ pong/ ");

    // A folder named as the game's are (_romper_208, the converter's): its .sam is the name without the number. One
    // whose last part is not a number is not.
    const fs::path third = scratch / "third";
    const fs::path romper = third / "data" / "levels" / "space" / "rides" / "_romper_208";
    Touch(romper / "_romper.sam", "Info.Name \"Romper Stomper\"\nInfo.DownloadedRideNumber 208\n");
    Touch(romper / "_romper.md2", "romper model");
    Touch(third / "data" / "levels" / "space" / "rides" / "_bad_x" / "_bad.sam", "Info.DownloadedRideNumber 209\n");
    refused.clear();
    CHECK(tpw::UseContentRides({third}, config.gameDir, &refused) == 1 && refused.size() == 1);
    CHECK(refused.size() == 1 && refused[0] == "data/levels/space/rides/_bad_x: no _bad_x.sam");
    CHECK(tpw::ContentRides()[0].number == 208 && tpw::ContentRides()[0].title == "Romper Stomper");
    CHECK(Same(tpw::FindHostPath("data:levels:space:rides:_romper_208:_romper.md2"), romper / "_romper.md2"));
    // Number 209 marks the parks of the Large crowds mod: a ride with it is refused.
    const fs::path fourth = scratch / "fourth";
    Touch(fourth / "data" / "levels" / "space" / "rides" / "kept" / "kept.sam", "Info.Name \"Kept\"\nInfo.DownloadedRideNumber 209\n");
    Touch(fourth / "data" / "levels" / "space" / "rides" / "kept" / "kept.md2", "kept model");
    refused.clear();
    CHECK(tpw::UseContentRides({fourth}, config.gameDir, &refused) == 0 && refused.size() == 1);
    CHECK(refused.size() == 1 &&
          refused[0] == "data/levels/space/rides/kept: Info.DownloadedRideNumber 209 is kept for the parks of the Large crowds mod");
    CHECK(tpw::UseContentRides({third}, config.gameDir, &refused) == 1);

    // The message for a park that needs rides the game has not got: the Gold Edition's counted, a known content mod's
    // named (on or off), the rest counted, from the mod that has their numbers or from one this game does not have.
    uint8_t missing[0x20] = {};
    auto need = [&](int number) { missing[(number - 1) >> 3] |= static_cast<uint8_t>(1 << ((number - 1) & 7)); };
    need(10);
    need(33);
    need(201);
    need(208);
    need(250);
    tpw::KnowContentMods({{"PlayStation rides", content}, {"Second", second}, {"Third", third}, {"Empty", scratch / "nowhere"}});
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark) ==
          "This park needs rides this game hasn't got: 2 Gold Edition rides, Aztec Bounce (PlayStation rides), Romper "
          "Stomper (Third) and 1 ride from a mod this game does not have. It has been kept as it was, and cannot be played "
          "without them.");
    missing[(250 - 1) >> 3] = 0;
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark) ==
          "This park needs rides this game hasn't got: 2 Gold Edition rides, Aztec Bounce (PlayStation rides) and Romper "
          "Stomper (Third). It has been kept as it was. Turn those rides on in the launcher, then play it again.");
    tpw::KnowContentMods({});
    tpw::KnowRideNumberOwners({{false, 201, 208, "PlayStation rides", true},
                               {true, 1187, 1187, "PlayStation rides", true},
                               {true, 5000, 7999, "New Worlds", true},
                               {false, 249, 249, "Luxury spas", false},
                               {true, 1250, 1250, "Luxury spas", false}});
    std::memset(missing, 0, sizeof missing);
    need(205);
    need(206);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOnlinePark) ==
          "This park needs rides this game hasn't got: 2 rides from the mod PlayStation rides. Turn those rides on in the "
          "launcher to visit it.");
    need(249);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOnlinePark) ==
          "This park needs rides this game hasn't got: 2 rides from the mod PlayStation rides and 1 ride from the mod Luxury "
          "spas, which this game does not have. It cannot be visited without them.");
    std::memset(missing, 0, sizeof missing);
    need(230);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kLoadedPark) ==
          "This park needs rides this game hasn't got: 1 ride from a mod this game does not have. It cannot be loaded "
          "without them.");
    // The Large crowds mod's number is no ride's: the mod is named, alone or beside the rides.
    std::memset(missing, 0, sizeof missing);
    need(205);
    need(206);
    need(209);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark) ==
          "This park needs rides this game hasn't got: 2 rides from the mod PlayStation rides. It also needs the Large crowds "
          "mod. It has been kept as it was. Turn those rides and that mod on in the launcher, then play it again.");
    std::memset(missing, 0, sizeof missing);
    need(209);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark) ==
          "This park has more in it than the game can hold without the Large crowds mod. It has been kept as it was. Turn "
          "Large crowds on in the launcher, then play it again.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kLoadedPark) ==
          "This park has more in it than the game can hold without the Large crowds mod. Turn Large crowds on in the launcher "
          "to load it.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOnlinePark) ==
          "This park has more in it than the game can hold without the Large crowds mod. Turn Large crowds on in the launcher "
          "to visit it.");
    for (int number = 201; number <= 256; ++number) need(number);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kLoadedPark).size() < 500);
    // A park whose ride records need a ride type no loaded ride carries: Theme Park Inc's by its number, with the Bonus
    // Disk's rides as the likely ones; another by its number and the mod that has it.
    std::memset(missing, 0, sizeof missing);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark, 6750) ==
          "This park needs a ride from the mod New Worlds that this game hasn't got (ride type 6750), most likely one of the "
          "SimCoaster Bonus Disk's: Depth Charge or Wilbur's Wind Rush. It has been kept as it was. Turn that mod on or add "
          "the Bonus Disk in the launcher, then play it again.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kLoadedPark, 1187) ==
          "This park needs a ride from the mod PlayStation rides that this game hasn't got (ride type 1187). Turn that mod on "
          "in the launcher to load it.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark, 1250) ==
          "This park needs a ride from the mod Luxury spas, which this game does not have (ride type 1250). It has been kept "
          "as it was, and cannot be played without it.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kLoadedPark, 4999) ==
          "This park needs a ride this game hasn't got (ride type 4999), most likely from a mod this game does not have. It "
          "cannot be loaded without it.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOnlinePark, 8123) ==
          "This park needs a ride from a mod this game does not have (ride type 8123). It cannot be visited without it.");
    tpw::KnowRideNumberOwners({});
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark, 6750) ==
          "This park needs a Theme Park Inc ride this game hasn't got (ride type 6750), most likely one of the SimCoaster "
          "Bonus Disk's: Depth Charge or Wilbur's Wind Rush. It has been kept as it was. Add the Bonus Disk in the "
          "launcher, then play it again.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOnlinePark, 7999).size() < 500);
    // A park whose list of things names one past the table (the port fix thinglist): whatever rides it lacks besides.
    need(5);
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kOwnPark, 6750, true) ==
          "This park's file is damaged, or the park has more in it than this game can hold. It has been kept as it was. If it "
          "was played with the Large crowds mod, turn that on in the launcher, then play it again.");
    CHECK(tpw::MissingRidesText(missing, tpw::MissingRidesPlace::kLoadedPark, 0, true) ==
          "This park's file is damaged, or the park has more in it than this game can hold. It has been kept as it was. The "
          "park you were in was closed without saving it. If it was played with the Large crowds mod, turn that on in the "
          "launcher, then play it again.");

#ifdef TPW_PORT_FIX
    // A park whose own record names its mods (include/SavedMods.h): by what the player can do about each.
    {
        using savedmods::State;
        using Place = tpw::MissingRidesPlace;
        savedmods::Refused refused;
        refused.mods = {{"ps1-rides", "PlayStation rides", State::kOff}};
        CHECK(tpw::MissingModsText(refused, Place::kOwnPark) ==
              "This park needs the mod PlayStation rides, which is off. It has been kept as it was. Turn it on in the "
              "launcher, then play it again.");
        CHECK(tpw::MissingModsText(refused, Place::kLoadedPark) ==
              "This park needs the mod PlayStation rides, which is off. Turn it on in the launcher to load it.");
        refused.goldRides = 1;
        CHECK(tpw::MissingModsText(refused, Place::kOwnPark) ==
              "This park needs the mod PlayStation rides, which is off. It also needs 1 Gold Edition ride this game hasn't "
              "got. It has been kept as it was. Turn them on in the launcher, then play it again.");
        refused.goldRides = 0;
        refused.mods.push_back({"tpi-worlds", "New Worlds", State::kOff});
        CHECK(tpw::MissingModsText(refused, Place::kLoadedPark) ==
              "This park needs the mods PlayStation rides and New Worlds, which are off. Turn them on in the launcher to load "
              "it.");
        refused.mods[1].state = State::kNoFiles;
        CHECK(tpw::MissingModsText(refused, Place::kLoadedPark) ==
              "This park needs the mod PlayStation rides, which is off, and the mod New Worlds, whose files have not been "
              "added. Add the missing files in the launcher and turn them on to load it.");
        refused.mods = {{"", "Luxury spas", State::kNotHere}};
        CHECK(tpw::MissingModsText(refused, Place::kOwnPark) ==
              "This park needs the mod Luxury spas, which this game does not have. It has been kept as it was, and cannot be "
              "played without it.");
        refused.others = true;
        CHECK(tpw::MissingModsText(refused, Place::kLoadedPark) ==
              "This park needs the mod Luxury spas, which this game does not have. It also needs rides this game hasn't got. "
              "It cannot be loaded without them.");
        refused.others = false;
        refused.mods.assign(6, {"", "A", State::kNotHere});
        CHECK(tpw::MissingModsText(refused, Place::kLoadedPark) ==
              "This park needs the mods A, A, A, A and 2 more, which this game does not have. It cannot be loaded without "
              "them.");
        refused.mods.assign(4, {"", std::string(300, 'x'), State::kNotHere});
        CHECK(tpw::MissingModsText(refused, Place::kLoadedPark).size() <= 500);
    }
#endif

    CHECK(tpw::UseContentRides({}) == 0);
    CHECK(tpw::ContentRides().empty());
    CHECK(tpw::FindHostPath("data:levels:jungle:rides:aztec:aztec.sam").empty());
    CHECK(names(tpw::ListGameFolder("data:levels:jungle:rides")) == "_snake_1.wad Swings/ ");
    CHECK(names(tpw::ListGameFolder("data:levels")) == "jungle/ ");
    CHECK(tpw::UseContentRides({scratch / "nowhere"}) == 0);
    config.gameDir = gameDir;
    config.userDir = userDir;
}

// The TPI Worlds mod's content folder laid over the game folder (tpi_content.h): its worlds list in data:levels after
// the game's, a file the game folder has stays the game folder's, a file of one of its worlds that nothing holds is the
// donor world's except in the folders that never fall back, names with the world's three letters map to the donor's
// and back, and with the folder taken away every lookup and listing is as before.
static void TestTpiContent(const fs::path& scratch) {
    tpw::Config& config = tpw::config();
    const fs::path gameDir = config.gameDir;
    const fs::path userDir = config.userDir;
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    const fs::path levels = fs::path("data") / "levels";
    const fs::path jungle = config.gameDir / levels / "jungle";
    Touch(jungle / "global.sam", "jungle global");
    Touch(jungle / "Standard.sam", "jungle standard");
    Touch(jungle / "Easy_Standard.sam", "jungle easy");
    Touch(jungle / "Easymode.TPWI", "jungle easy park");
    Touch(jungle / "Sound" / "AmbientHD.sdt", "jungle ambient");
    Touch(jungle / "Sound" / "LobbySfxHD.sdt", "jungle island sounds");
    Touch(jungle / "Sound" / "cat_locallobbysfxBANK.map", "jungle island sounds' banks");
    Touch(jungle / "Music" / "MusicHD.sdt", "jungle music");
    Touch(jungle / "Speech" / "speechHD.SDT", "jungle speech");
    Touch(jungle / "Advisor" / "Advisor_jun.md2", "jungle advisor");
    Touch(jungle / "Advisor" / "textures" / "adv_JUN01.tga", "jungle advisor texture");
    Touch(jungle / "rides" / "Rides.sam", "jungle ride defaults");
    Touch(jungle / "rides" / "_snake_1.wad", "jungle snake");
    Touch(jungle / "shops" / "_cola_7.wad", "jungle cola");
    Touch(config.gameDir / levels / "hallow" / "global.sam", "hallow global");
    Touch(config.gameDir / levels / "hallow" / "Standard.sam", "hallow standard");
    Touch(config.gameDir / levels / "space" / "global.sam", "space global");
    Touch(config.gameDir / levels / "space" / "Standard.sam", "space standard");
    Touch(config.gameDir / levels / "space" / "Music" / "MusicHD.sdt", "space music");
    Touch(config.gameDir / levels / "fantasy" / "global.sam", "fantasy global");
    Touch(config.gameDir / "data" / "lobby.wad", "the island screen");
    // The content folder as the converter writes it: the stamp, the three worlds (one with its own ride, sound and sky,
    // one bare), a lobby descriptor, and a copy of a game file (ignored: the game folder's stays). Its names are in mixed
    // case, one spelling each as a converter writes them, so that on a disk that tells the cases apart (Linux) the
    // lookups' case folding is what finds them.
    const fs::path tpi = scratch / "tpi";
    Touch(tpi / "Converter.txt", "3\n");
    const fs::path tpiLevels = tpi / "Data" / "Levels";
    const fs::path arabian = tpiLevels / "Arabian";
    Touch(arabian / "global.sam", "arabian global");
    Touch(arabian / "rides" / "magic.wad", "arabian magic carpet");
    Touch(arabian / "rides" / "Rides.sam", "arabian ride defaults");
    Touch(arabian / "Sound" / "RideHD.sdt", "arabian rides sound");
    Touch(arabian / "sky" / "sky.tga", "arabian sky");
    Touch(tpiLevels / "water" / "global.sam", "water global");
    Touch(tpiLevels / "science" / "global.sam", "science global");
    Touch(tpiLevels / "science" / "features" / "tesla.wad", "science tesla");
    Touch(tpiLevels / "jungle" / "global.sam", "NOT the game's");
    Touch(tpi / "Data" / "lobby" / "arabian.txt", "arabian island");
    auto names = [](const std::vector<tpw::DirEntry>& entries) {
        std::string text;
        for (const tpw::DirEntry& entry : entries) text += entry.name + (entry.isDirectory ? "/ " : " ");
        return text;
    };

    // The table and the helpers.
    CHECK(tpw::TpiWorldOf("ARABIAN") != nullptr && std::string(tpw::TpiWorldOf("ARABIAN")->donor) == "jungle");
    CHECK(tpw::TpiWorldOf("water") != nullptr && std::string(tpw::TpiWorldOf("water")->donor) == "hallow");
    CHECK(tpw::TpiWorldOf("Science") != nullptr && std::string(tpw::TpiWorldOf("Science")->donor) == "space");
    CHECK(tpw::TpiWorldOf("jungle") == nullptr && tpw::TpiWorldOf("") == nullptr && tpw::TpiWorldOf("arabians") == nullptr);
    std::string first, second;
    tpw::TpiGateNames(tpw::kTpiWorlds[0], first, second);
    CHECK(first == "Arabian" && second == "Nights");
    tpw::TpiGateNames(tpw::kTpiWorlds[1], first, second);
    CHECK(first == "Polar" && second == "Zone");
    tpw::TpiGateNames(tpw::kTpiWorlds[2], first, second);
    CHECK(first == "Land of" && second == "Invention");
    CHECK(std::string(tpw::TpiSettingsThemeFolder(3)) == "fantasy" && std::string(tpw::TpiSettingsThemeFolder(1)) == "jungle");
    CHECK(std::string(tpw::TpiSettingsThemeFolder(2)) == "hallow" && std::string(tpw::TpiSettingsThemeFolder(4)) == "space");
    CHECK(std::string(tpw::TpiSettingsThemeFolder(0)) == "jungle" && std::string(tpw::TpiSettingsThemeFolder(5)) == "jungle" &&
          std::string(tpw::TpiSettingsThemeFolder(-1)) == "jungle");
    std::vector<std::string> donor;
    CHECK((tpw::TpiDonorParts({"data", "levels", "arabian", "Advisor", "Advisor_ARA.md2"}, donor) &&
           donor == std::vector<std::string>{"data", "levels", "jungle", "Advisor", "Advisor_JUN.md2"}));
    CHECK((tpw::TpiDonorParts({"DATA", "LEVELS", "Water", "Standard.sam"}, donor) &&
           donor == std::vector<std::string>{"DATA", "LEVELS", "hallow", "Standard.sam"}));
    CHECK((tpw::TpiDonorParts({"data", "levels", "science"}, donor) && donor == std::vector<std::string>{"data", "levels", "space"}));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "Rides", "Rides.sam"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "shops"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "sideshow", "x.wad"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "features"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "upgrades", "u.wad"}, donor));
    // The sound and music banks are the world's own or none: never the donor's (the island screen's sounds).
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "Sound", "LobbySfxHD.sdt"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "sound", "cat_locallobbysfxSFX.map"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "science", "SOUND"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "water", "Music", "MusicHD.sdt"}, donor));
    CHECK((tpw::TpiDonorParts({"data", "levels", "arabian", "Speech", "speechHD.SDT"}, donor) &&
           donor == std::vector<std::string>{"data", "levels", "jungle", "Speech", "speechHD.SDT"}));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "EASYMODE.TPWI"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "arabian", "easymode"}, donor));
    CHECK(tpw::TpiDonorParts({"data", "levels", "arabian", "Easy_Standard.sam"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels", "jungle", "Standard.sam"}, donor));
    CHECK(!tpw::TpiDonorParts({"data", "levels"}, donor) && !tpw::TpiDonorParts({"data", "lobby", "arabian.txt"}, donor));
    CHECK(!tpw::TpiDonorParts({"users", "Tess", "arabian", "park.tpwi"}, donor));
    CHECK(tpw::TpiWorldName(tpw::kTpiWorlds[2], "Advisor_spa.md2") == "Advisor_sci.md2");
    CHECK(tpw::TpiWorldName(tpw::kTpiWorlds[1], "ADV_HAL01.TGA") == "ADV_WAT01.TGA");
    CHECK(tpw::TpiWorldName(tpw::kTpiWorlds[0], "global.sam") == "global.sam");

    // Not laid over: the game folder alone.
    CHECK(tpw::TpiContentRoot().empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:global.sam").empty());
    CHECK(tpw::FindHostPath("data:lobby:arabian.txt").empty());
    CHECK(names(tpw::ListGameFolder("data:levels")) == "fantasy/ hallow/ jungle/ space/ ");
    CHECK(tpw::ListGameFolder("data:levels:arabian").empty());
    // Not whole (a world missing, or no stamp): nothing is laid over.
    CHECK((tpw::FindTpiWorlds(tpi) == std::vector<std::string>{"Arabian Nights", "Polar Zone", "Land of Invention"}));
    CHECK(tpw::FindTpiWorlds(scratch / "nowhere").empty());
    Touch(scratch / "unstamped" / "data" / "levels" / "arabian" / "global.sam");
    CHECK(tpw::FindTpiWorlds(scratch / "unstamped").empty() && !tpw::TpiContentReady(scratch / "unstamped"));
    Touch(scratch / "partial" / "converter.txt", "1\n");
    Touch(scratch / "partial" / "data" / "levels" / "arabian" / "global.sam");
    CHECK((tpw::FindTpiWorlds(scratch / "partial") == std::vector<std::string>{"Arabian Nights"}));
    CHECK(tpw::UseTpiContent(scratch / "partial") == 0 && tpw::TpiContentRoot().empty());
    CHECK(tpw::UseTpiContent(scratch / "unstamped") == 0 && tpw::TpiContentRoot().empty());

    // Laid over.
    CHECK(tpw::TpiContentReady(tpi) && tpw::UseTpiContent(tpi) == 3 && Same(tpw::TpiContentRoot(), tpi));
    CHECK(names(tpw::ListGameFolder("data:levels")) == "fantasy/ hallow/ jungle/ space/ Arabian/ science/ water/ ");
    CHECK(names(tpw::ListGameFolder("data")) == "levels/ lobby.wad lobby/ ");
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:global.sam"), arabian / "global.sam"));
    CHECK(Same(tpw::FindHostPath("data:levels:ARABIAN:rides:magic.wad"), arabian / "rides" / "magic.wad"));
    CHECK(Same(tpw::FindHostPath("data:lobby:arabian.txt"), tpi / "Data" / "lobby" / "arabian.txt"));
    CHECK(Same(tpw::FindHostPath("data:levels:jungle:global.sam"), jungle / "global.sam"));   // the game folder's
    CHECK(Same(tpw::FindHostPath("data:levels:arabian"), arabian));
    // The donor: a file the world lacks, in any case, with the world's letters mapped; not in the ride folders nor the
    // sound and music banks' (a sound the world lacks is none, never the donor's), not the easy mode's park, not outside
    // the mod's worlds.
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:Standard.sam"), jungle / "Standard.sam"));
    CHECK(Same(tpw::FindHostPath("DATA:LEVELS:ARABIAN:EASY_STANDARD.SAM"), jungle / "Easy_Standard.sam"));
    CHECK(tpw::FindHostPath("data:levels:arabian:Sound:AmbientHD.sdt").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:Sound:LobbySfxHD.sdt").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:Sound:cat_locallobbysfxBANK.map").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:Music:MusicHD.sdt").empty());
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:Sound:RideHD.sdt"), arabian / "Sound" / "RideHD.sdt"));
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:Speech:speechHD.SDT"), jungle / "Speech" / "speechHD.SDT"));
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:Speech"), jungle / "Speech"));
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:Advisor:Advisor_ara.md2"), jungle / "Advisor" / "Advisor_jun.md2"));
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:Advisor:textures:adv_ARA01.tga"),
               jungle / "Advisor" / "textures" / "adv_JUN01.tga"));
    CHECK(Same(tpw::FindHostPath("data:levels:water:Standard.sam"), config.gameDir / levels / "hallow" / "Standard.sam"));
    CHECK(tpw::FindHostPath("data:levels:science:Music:MusicHD.sdt").empty());
    CHECK(tpw::FindHostPath("data:levels:science:Music").empty());
    CHECK(Same(tpw::FindHostPath("data:levels:science:global.sam"), tpiLevels / "science" / "global.sam"));
    CHECK(tpw::FindHostPath("data:levels:arabian:rides:_snake_1.wad").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:shops:_cola_7.wad").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:shops").empty());
    CHECK(tpw::FindHostPath("data:levels:water:rides:Rides.sam").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:Easymode.TPWI").empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:nothing.sam").empty());
    CHECK(tpw::FindHostPath("data:levels:jungle:Advisor:Advisor_ara.md2").empty());
    CHECK(tpw::FindHostPath("data:levels:fantasy:Standard.sam").empty());
    // Listings: the world's own entries first, then the donor's it lacks (never the ride, sound and music folders' contents
    // nor the easy mode's park), the donor's names under the world's letters, a bare world as the donor's.
    CHECK(names(tpw::ListGameFolder("data:levels:arabian")) ==
          "global.sam rides/ sky/ Sound/ Advisor/ Easy_Standard.sam Speech/ Standard.sam ");
    CHECK(names(tpw::ListGameFolder("data:levels:arabian:rides")) == "magic.wad Rides.sam ");
    CHECK(tpw::ListGameFolder("data:levels:arabian:shops").empty());
    CHECK(tpw::ListGameFolder("data:levels:water:rides").empty());
    CHECK(names(tpw::ListGameFolder("data:levels:science:features")) == "tesla.wad ");
    CHECK(names(tpw::ListGameFolder("data:levels:arabian:Sound")) == "RideHD.sdt ");
    CHECK(tpw::ListGameFolder("data:levels:science:Sound").empty() && tpw::ListGameFolder("data:levels:arabian:Music").empty());
    CHECK(names(tpw::ListGameFolder("data:levels:arabian:Advisor")) == "Advisor_ara.md2 textures/ ");
    CHECK(names(tpw::ListGameFolder("data:levels:arabian:Advisor:textures")) == "adv_ARA01.tga ");
    CHECK(names(tpw::ListGameFolder("data:levels:water")) == "global.sam Standard.sam ");
    CHECK(names(tpw::ListGameFolder("data:levels:science")) == "features/ global.sam Standard.sam ");
    CHECK(names(tpw::ListGameFolder("data:levels:jungle")) ==
          "Advisor/ Easy_Standard.sam Easymode.TPWI global.sam Music/ rides/ shops/ Sound/ Speech/ Standard.sam ");
    CHECK(names(tpw::ListGameFolder("data:levels:jungle:Sound")) == "AmbientHD.sdt cat_locallobbysfxBANK.map LobbySfxHD.sdt ");
    CHECK(names(tpw::ListGameFolder("data:lobby")) == "arabian.txt ");
    // The user folder still comes first, for a file of a mod world too.
    Touch(config.userDir / levels / "arabian" / "global.sam", "the player's");
    CHECK(Same(tpw::FindHostPath("data:levels:arabian:global.sam"), config.userDir / levels / "arabian" / "global.sam"));
    std::error_code ignored;
    fs::remove_all(config.userDir / "data", ignored);

    // Taken away: as before.
    CHECK(tpw::UseTpiContent({}) == 0 && tpw::TpiContentRoot().empty());
    CHECK(tpw::FindHostPath("data:levels:arabian:Standard.sam").empty());
    CHECK(tpw::FindHostPath("data:lobby:arabian.txt").empty());
    CHECK(names(tpw::ListGameFolder("data:levels")) == "fantasy/ hallow/ jungle/ space/ ");
    CHECK(tpw::ListGameFolder("data:levels:arabian").empty());
    CHECK(names(tpw::ListGameFolder("data")) == "levels/ lobby.wad ");
#ifdef TPW_PORT_FIX
    // The launcher's "mod off" call keeps the TPW_TPI_ROOT test hook's folder (a scripted play needs no Mods box
    // entry); unset, or naming no whole content folder, the worlds go away as before.
    SetEnv("TPW_TPI_ROOT", tpi.string().c_str());
    CHECK(tpw::UseTpiContent({}) == 3 && Same(tpw::TpiContentRoot(), tpi) && tpw::TpiContentForced());
    CHECK(names(tpw::ListGameFolder("data:levels")) == "fantasy/ hallow/ jungle/ space/ Arabian/ science/ water/ ");
    SetEnv("TPW_TPI_ROOT", (scratch / "partial").string().c_str());
    CHECK(tpw::UseTpiContent({}) == 0 && tpw::TpiContentRoot().empty() && !tpw::TpiContentForced());
    UnsetEnv("TPW_TPI_ROOT");
    CHECK(tpw::UseTpiContent({}) == 0 && tpw::TpiContentRoot().empty() && !tpw::TpiContentForced());
    CHECK(names(tpw::ListGameFolder("data:levels")) == "fantasy/ hallow/ jungle/ space/ ");
#endif
    config.gameDir = gameDir;
    config.userDir = userDir;
}
#endif

// The chosen language laid over the game folder (language_pack.h): data:Language: lists its folder first, so the game
// takes it as its language, its text, speech and pictures are found before the packs' and the game folder's, and nothing
// else in its folder is seen. Off, the game folder alone, as before.
static void TestLanguagePack(const fs::path& scratch) {
    CHECK(tpw::LanguageName("french") == "French");
    CHECK(tpw::LanguageName("TRADITIONALCHINESE") == "TraditionalChinese");
    CHECK(tpw::LanguageName("American") == "American");
    CHECK(tpw::LanguageName("Klingon").empty() && tpw::LanguageName("").empty());

    tpw::Config& config = tpw::config();
    const fs::path gameDir = config.gameDir;
    const fs::path userDir = config.userDir;
    const std::vector<fs::path> packDirs = tpw::PackDirs();
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    const fs::path pack = scratch / "pack";
    tpw::PackDirs() = {pack};
    const fs::path root = scratch / "assets";
    const fs::path french = root / "lang" / "french";   // the folder in any case
    const fs::path speech = fs::path("data") / "global" / "speech";
    const fs::path space = fs::path("data") / "levels" / "space";
    Touch(config.gameDir / "data" / "Language" / "English" / "ResIdx.dat", "english index");
    Touch(config.gameDir / "data" / "Language" / "English" / "uitext.str", "english text");
    Touch(config.gameDir / speech / "speechHD.SDT", "english speech");
    Touch(config.gameDir / speech / "cat_speechBANK.map", "english bank");
    Touch(config.gameDir / speech / "extra.map", "english extra");
    Touch(config.gameDir / space / "speech" / "speechHD.SDT", "english space speech");
    Touch(config.gameDir / space / "global.sam", "game settings");
    Touch(config.gameDir / "data" / "global" / "sound" / "sfx.sdt", "game sound");
    Touch(config.gameDir / "data" / "Init" / "640" / "legal.tga", "game legal");
    Touch(french / "data" / "Language" / "French" / "ResIdx.dat", "french index");
    Touch(french / "data" / "Language" / "French" / "uitext.str", "french text");
    Touch(french / "data" / "Language" / "English" / "uitext.str", "not the language's");   // outside what it covers
    Touch(french / "data" / "global" / "Speech" / "speechHD.SDT", "french speech, longer");   // the disc's Speech
    Touch(french / "data" / "global" / "Speech" / "cat_speechBANK.map", "french bank");
    Touch(french / "data" / "global" / "sound" / "sfx.sdt", "not the language's");
    Touch(french / space / "speech" / "speechHD.SDT", "french space speech");
    Touch(french / space / "global.sam", "not the language's");
    Touch(french / "data" / "Init" / "640" / "Splash_French.tga", "french splash");
    Touch(french / "data" / "Init" / "640" / "Welcome_French.tga", "french welcome");
    Touch(config.userDir / "data" / "Init" / "640" / "Welcome_French.tga", "user welcome");
    Touch(pack / speech / "speechHD.SDT", "pack speech");
    Touch(pack / "data" / "Init" / "640" / "legal.tga", "pack legal");

    CHECK(!tpw::UseLanguagePack(root, "Klingon") && tpw::LanguagePackName().empty());
    CHECK(!tpw::UseLanguagePack(root, "German"));   // no folder
    CHECK(!tpw::UseLanguagePack(fs::path(), "French"));
    CHECK(tpw::UseLanguagePack(root, "FRENCH"));
    CHECK(tpw::LanguagePackName() == "French" && Same(tpw::LanguagePackFolder(), french));

    // Listing order: the language's folder first in data:Language:, ahead of the edition's English (as FS_Registry.cpp's
    // FindFirstFile sees it too), and in a speech folder its files ahead of the pack's and the game folder's.
    auto names = [](const std::vector<tpw::DirEntry>& entries) {
        std::string text;
        for (const tpw::DirEntry& entry : entries) text += entry.name + (entry.isDirectory ? "/ " : " ");
        return text;
    };
    CHECK(names(tpw::ListGameFolder("data:Language")) == "French/ English/ ");
    NS_MacDoze::_WIN32_FIND_DATAA found{};
    NS_MacDoze::InternalHandle* search = NS_MacDoze::FindFirstFile("TPW:Theme Park Data:data:language:*", &found);
    CHECK(search != reinterpret_cast<NS_MacDoze::InternalHandle*>(-1));
    CHECK(std::string(found.cFileName) == "French");
    NS_MacDoze::FindClose(search);
    const auto voices = tpw::ListGameFolder("data:global:speech");
    CHECK(names(voices) == "cat_speechBANK.map speechHD.SDT extra.map ");
    CHECK(voices[1].size == std::strlen("french speech, longer"));
    CHECK(names(tpw::ListGameFolder("data:Language:French")) == "ResIdx.dat uitext.str ");
    CHECK(names(tpw::ListGameFolder("data:Language:English")) == "ResIdx.dat uitext.str ");
    CHECK(tpw::ListGameFolder("data:Language:English")[1].size == std::strlen("english text"));
    CHECK(names(tpw::ListGameFolder("data:levels:space:speech")) == "speechHD.SDT ");
    CHECK(names(tpw::ListGameFolder("data:levels:space")) == "global.sam speech/ ");
    CHECK(names(tpw::ListGameFolder("data:global")) == "sound/ speech/ ");
    CHECK(names(tpw::ListGameFolder("data:Init:640")) == "Welcome_French.tga Splash_French.tga legal.tga ");

    // Paths: the user folder first, then the language, then the packs and the game folder; outside the folders it
    // covers the language's files are not seen.
    CHECK(Same(tpw::FindHostPath("data:Language:French:ResIdx.dat"), french / "data/Language/French/ResIdx.dat"));
    CHECK(Same(tpw::FindHostPath("TPW:Theme Park Data:data\\language\\french\\UITEXT.str"),
               french / "data/Language/French/uitext.str"));
    CHECK(Same(tpw::FindHostPath("data:Language:French"), french / "data/Language/French"));
    CHECK(Same(tpw::FindHostPath("data:Language:English:uitext.str"), config.gameDir / "data/Language/English/uitext.str"));
    CHECK(Same(tpw::FindHostPath("data:global:speech:speechHD.SDT"), french / "data/global/Speech/speechHD.SDT"));
    CHECK(Same(tpw::FindHostPath("data:global:speech:extra.map"), config.gameDir / speech / "extra.map"));
    CHECK(Same(tpw::FindHostPath("data:levels:space:speech:speechHD.SDT"), french / space / "speech/speechHD.SDT"));
    CHECK(Same(tpw::FindHostPath("data:levels:space:global.sam"), config.gameDir / space / "global.sam"));
    CHECK(Same(tpw::FindHostPath("data:global:sound:sfx.sdt"), config.gameDir / "data/global/sound/sfx.sdt"));
    CHECK(Same(tpw::FindHostPath("data:Init:640:Splash_French.tga"), french / "data/Init/640/Splash_French.tga"));
    CHECK(Same(tpw::FindHostPath("data:Init:640:Welcome_French.tga"), config.userDir / "data/Init/640/Welcome_French.tga"));
    CHECK(Same(tpw::FindHostPath("data:Init:640:legal.tga"), pack / "data/Init/640/legal.tga"));

    // Off: the game folder alone, as before.
    CHECK(!tpw::UseLanguagePack(root, ""));
    CHECK(tpw::LanguagePackName().empty() && tpw::LanguagePackFolder().empty());
    CHECK(names(tpw::ListGameFolder("data:Language")) == "English/ ");
    CHECK(tpw::FindHostPath("data:Language:French:ResIdx.dat").empty());
    CHECK(Same(tpw::FindHostPath("data:global:speech:speechHD.SDT"), pack / speech / "speechHD.SDT"));
    CHECK(names(tpw::ListGameFolder("data:global:speech")) == "speechHD.SDT cat_speechBANK.map extra.map ");
    CHECK(names(tpw::ListGameFolder("data:Init:640")) == "Welcome_French.tga legal.tga ");
#ifdef TPW_PORT_FIX
    const fs::path supplied = root / "lang" / "Russian";
    Touch(supplied / ".unofficial", "1\nRussian\n");
    for (const char* own : {"English", "American"}) {
        Touch(supplied / "data" / "Language" / own / "uitext.str", "synthetic translation");
        Touch(config.gameDir / "data" / "Language" / own / "ResIdx.dat", "base index");
    }
    Touch(supplied / "data" / "ui.wad", "synthetic panels");
    Touch(supplied / speech / "lips.wad", "synthetic lips");
    CHECK(tpw::LanguageName("russian") == "Russian");
    for (const char* own : {"English", "American"}) {
        CHECK(tpw::UseLanguagePack(root, "Russian", own));
        CHECK(tpw::LanguagePackName() == own);
        const std::string path = std::string("data:Language:") + own + ":";
        CHECK(Same(tpw::FindHostPath(path + "uitext.str"), supplied / "data/Language" / own / "uitext.str"));
        CHECK(Same(tpw::FindHostPath(path + "ResIdx.dat"), config.gameDir / "data/Language" / own / "ResIdx.dat"));
        CHECK(Same(tpw::FindHostPath("data:ui.wad"), supplied / "data/ui.wad"));
        CHECK(Same(tpw::FindHostPath("data:global:speech:lips.wad"), supplied / speech / "lips.wad"));
        {
            tpw::WithoutPacks base;
            CHECK(Same(tpw::FindHostPath(path + "ResIdx.dat"), config.gameDir / "data/Language" / own / "ResIdx.dat"));
            if (std::string(own) == "English")
                CHECK(Same(tpw::FindHostPath(path + "uitext.str"), config.gameDir / "data/Language" / own / "uitext.str"));
        }
    }
    CHECK(!tpw::UseLanguagePack(root, "Russian", "French"));
    CHECK(!tpw::UseLanguagePack(root, ""));
    // A translation named by its letters or by the player: Unofficial- and its language, its marker naming it so.
    CHECK(tpw::LanguageName("unofficial-ukrainian") == "Unofficial-ukrainian");
    CHECK(tpw::LanguageName("Unofficial-").empty() && tpw::LanguageName("Unofficial-Ukr ainian").empty() &&
          tpw::LanguageName("Unofficial-../x").empty());
    const fs::path named = root / "lang" / "Unofficial-Ukrainian";
    Touch(named / "data" / "Language" / "English" / "uitext.str", "synthetic translation");
    Touch(named / ".unofficial", "1\nUnofficial-Russian\n");
    CHECK(!tpw::UseLanguagePack(root, "Unofficial-Ukrainian", "English"));
    Touch(named / ".unofficial", "1\nUnofficial-Ukrainian\n");
    CHECK(tpw::UseLanguagePack(root, "Unofficial-Ukrainian", "English") && tpw::LanguagePackName() == "English");
    CHECK(Same(tpw::FindHostPath("data:Language:English:uitext.str"), named / "data/Language/English/uitext.str"));
    CHECK(!tpw::UseLanguagePack(root, ""));
#endif
    config.gameDir = gameDir;
    config.userDir = userDir;
    tpw::PackDirs() = packDirs;
}

// The std::ifstream shims of SwearFilter::LoadWordList (platform/msl_ifstream.cpp): a word file as
// the disc ships it (UTF-16 little-endian, XORed, CR LF) comes back as big-endian halfwords, the
// stream ends with eofbit and failbit, and a missing file or a second open answers NULL.
// The edition by the game folder's Language (as the US and UK discs lay it out, in any case) and the window's title.
static void TestEdition(const fs::path& scratch) {
    Touch(scratch / "stp" / "data" / "Language" / "American" / "strings.str");
    Touch(scratch / "tpw" / "Data" / "language" / "English" / "strings.str");
    Touch(scratch / "both" / "data" / "Language" / "english" / "strings.str");
    Touch(scratch / "both" / "data" / "Language" / "AMERICAN" / "strings.str");
    fs::create_directories(scratch / "none" / "data");
    CHECK(tpw::EditionOf(scratch / "stp") == "stp");
    CHECK(tpw::EditionOf(scratch / "tpw") == "tpw");
    CHECK(tpw::EditionOf(scratch / "both") == "stp");
    CHECK(tpw::EditionOf(scratch / "none") == "tpw");
    CHECK(tpw::EditionOf(scratch / "missing") == "tpw");
    const unsigned char title[] = "\x10" "Theme Park World";
    // The game's name by edition, as the title bar shows it out of full screen (the US edition's own string would say
    // "SimTheme Park" in one word; the launcher's menus say "Sim Theme Park", and so does the window).
    CHECK(tpw::WindowTitle("stp", title) == "Sim Theme Park");
    CHECK(tpw::WindowTitle("tpw", title) == "Theme Park World");
    const unsigned char other[] = "\x0b" "Theme Park!";   // the European title is the game's own Pascal string
    CHECK(tpw::WindowTitle("tpw", other) == "Theme Park!");
    CHECK(tpw::WindowTitle("stp", other) == "Sim Theme Park");
}

static void TestSwearStreams() {
    tpw::Config& config = tpw::config();
    const fs::path file = config.gameDir / "data" / "Language" / "American" / "swears.txt";
    fs::create_directories(file.parent_path());
    {
        // "ab" CR LF "c" CR LF, each character XORed with 0xffff, little-endian.
        const uint8_t bytes[] = {0x9e, 0xff, 0x9d, 0xff, 0x0d, 0x00, 0x0a, 0x00, 0x9c, 0xff, 0x0d, 0x00, 0x0a, 0x00};
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes), sizeof bytes);
    }
    SwearIfstream s;
    swear_callee::IfstreamCtor(&s, 1);
    CHECK(s.mIos == &s.mIosStorage);
    CHECK(s.mIos->mState == 0 && s.mIos->mMask == 0 && s.mIos->mRdbuf != 0);
    CHECK(s.mFilebuf.mFile == 0);
    CHECK(swear_callee::FilebufOpen(&s.mFilebuf, "data:language:american:SWEARS.TXT", 0xc) == &s.mFilebuf);
    CHECK(s.mFilebuf.mFile != 0);
    CHECK(swear_callee::FilebufOpen(&s.mFilebuf, "data:language:american:SWEARS.TXT", 0xc) == nullptr);
    uint8_t got[16] = {};
    for (int i = 0; i < 7; ++i) {
        swear_callee::IstreamRead(&s, reinterpret_cast<char*>(got + 2 * i), 2);
        CHECK(s.mGcount == 2);
        CHECK(s.mIos->mState == 0);
    }
    // Big-endian now: the loop's (p[0] << 8 | p[1]) ^ 0xffff gives 'a', 'b', CR, LF, 'c', CR, LF.
    const uint8_t want[] = {0xff, 0x9e, 0xff, 0x9d, 0x00, 0x0d, 0x00, 0x0a, 0xff, 0x9c, 0x00, 0x0d, 0x00, 0x0a};
    CHECK(std::memcmp(got, want, sizeof want) == 0);
    swear_callee::IstreamRead(&s, reinterpret_cast<char*>(got), 2);
    CHECK(s.mGcount == 0);
    CHECK(s.mIos->mState == (2 | 4));
    CHECK(swear_callee::FilebufClose(&s.mFilebuf) == &s.mFilebuf);
    CHECK(s.mFilebuf.mFile == 0);
    CHECK(swear_callee::FilebufClose(&s.mFilebuf) == nullptr);
    swear_callee::FilebufDtor(&s.mFilebuf, -1);
    swear_callee::IstreamDtor(&s, 0);
    swear_callee::IosDtor(&s.mIosStorage, 0);

    // A big-endian file is handed over unchanged, and a short last read ends the stream.
    {
        const uint8_t bytes[] = {0xff, 0x9e, 0x00, 0x0d, 0x00, 0x0a, 0xff};
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes), sizeof bytes);
    }
    swear_callee::IfstreamCtor(&s, 1);
    CHECK(swear_callee::FilebufOpen(&s.mFilebuf, "data:Language:American:swears.txt", 0xc) == &s.mFilebuf);
    for (int i = 0; i < 3; ++i) swear_callee::IstreamRead(&s, reinterpret_cast<char*>(got + 2 * i), 2);
    CHECK(std::memcmp(got, "\xff\x9e\x00\x0d\x00\x0a", 6) == 0 && s.mIos->mState == 0);
    swear_callee::IstreamRead(&s, reinterpret_cast<char*>(got), 2);
    CHECK(s.mGcount == 1 && got[0] == 0xff && s.mIos->mState == (2 | 4));
    swear_callee::FilebufDtor(&s.mFilebuf, -1);
    CHECK(s.mFilebuf.mFile == 0);

    // No such file: open answers NULL and leaves the filebuf closed; a read then gives nothing and ends the stream.
    swear_callee::IfstreamCtor(&s, 1);
    CHECK(swear_callee::FilebufOpen(&s.mFilebuf, "data:Language:American:nosuch.txt", 0xc) == nullptr);
    CHECK(s.mFilebuf.mFile == 0);
    swear_callee::IstreamRead(&s, reinterpret_cast<char*>(got), 2);
    CHECK(s.mGcount == 0 && s.mIos->mState == (2 | 4));
    fs::remove(file);
}

// The Metrowerks runtime imports (platform/msl_runtime.cpp): a Mac-sized request gets zeroed
// memory large enough for the host's layout, the string and wide-memory primitives behave as
// their C library namesakes, and __throw logs and returns as the unit tests' fakes do.
// The Metrowerks double-to-unsigned glue at 0x10237cd8 (platform/cvt_glue.cpp) under its three game names.
int32_t FloatToCell(double value);
int32_t FloatToIntGlue(float value);
int32_t FLY_FloatToInt(float value);

static void TestCvtGlue() {
    CHECK(FloatToCell(0.0) == 0 && FloatToCell(-0.0) == 0 && FloatToCell(-1.5) == 0 && FloatToCell(-1e30) == 0);
    CHECK(FloatToCell(0.99) == 0 && FloatToCell(1.0) == 1 && FloatToCell(37.9) == 37 && FloatToCell(2147483647.0) == 0x7fffffff);
    CHECK(static_cast<uint32_t>(FloatToCell(2147483648.0)) == 0x80000000u);
    CHECK(static_cast<uint32_t>(FloatToCell(3000000000.5)) == 3000000000u);
    CHECK(static_cast<uint32_t>(FloatToCell(4294967295.0)) == 0xffffffffu);
    CHECK(static_cast<uint32_t>(FloatToCell(4294967296.0)) == 0xffffffffu && static_cast<uint32_t>(FloatToCell(1e30)) == 0xffffffffu);
    CHECK(static_cast<uint32_t>(FloatToCell(std::nan(""))) == 0xffffffffu);
    CHECK(FloatToIntGlue(12.75f) == 12 && FloatToIntGlue(-3.0f) == 0 && FLY_FloatToInt(255.5f) == 255 && FLY_FloatToInt(-0.25f) == 0);
}

static void TestMslRuntime() {
    // 0xe bytes is a tree node on the Mac; the host node holds pointers and is far larger.
    uint8_t* node = static_cast<uint8_t*>(IME::MslNew(0xe));
    CHECK(node != nullptr);
    bool zero = true;
    for (int i = 0; i < 64; ++i) zero = zero && node[i] == 0;
    CHECK(zero);
    node[60] = 0x5a;   // writable well beyond the Mac size
    CHECK(node[60] == 0x5a);
    IME::MslDelete(node);
    void* rep = IME::MslNewRep();
    CHECK(rep != nullptr);
    CHECK(static_cast<IME::MslWideStringRep*>(rep)->mData == nullptr);
    IME::MslDelete(rep);
    char* chars = static_cast<char*>(IME::MslNewArray(4));
    CHECK(chars != nullptr);
    CHECK(IME::MslStrcpy(chars, "abc") == chars && std::strcmp(chars, "abc") == 0);
    CHECK(IME::MslStrlen(chars) == 3 && IME::MslStrlen("") == 0 && IME::MslStrlen(nullptr) == 0);
    IME::MslDeleteArray(chars);
    IME::MslDelete(nullptr);
    IME::MslDeleteArray(nullptr);

    const char16_t a[] = {u'a', u'b', u'c', 0};
    const char16_t b[] = {u'a', u'b', u'd', 0};
    CHECK(IME::MslWmemcmp(a, b, 2) == 0 && IME::MslWmemcmp(a, b, 3) < 0 && IME::MslWmemcmp(b, a, 3) > 0);
    CHECK(IME::MslWmemcmp(a, b, 0) == 0);
    char16_t buffer[8] = {};
    CHECK(IME::MslWmemcpy(buffer, a, 4) == buffer && std::memcmp(buffer, a, 8) == 0);
    CHECK(IME::MslWmemset(buffer, u'x', 3) == buffer && buffer[0] == u'x' && buffer[2] == u'x' && buffer[3] == 0);
    // An overlapping move of four units up one slot: x x x NUL becomes x x x x NUL.
    CHECK(IME::MslWmemmove(buffer + 1, buffer, 4) == buffer + 1);
    CHECK(buffer[1] == u'x' && buffer[3] == u'x' && buffer[4] == 0);
    CHECK(IME::MslWmemcpy(buffer, a, 0) == buffer && IME::MslWmemmove(buffer, a, 0) == buffer);

    // __throw returns (logged); a NULL object or message is tolerated.
    IME::MslExceptionObject exception;
    exception.mVtbl = nullptr;
    exception.mRc.mPtr = const_cast<char*>("string compare: pos > len");
    exception.mRc.mCount = nullptr;
    IME::MslThrow("!std::exception!!std::logic_error!!std::out_of_range!!", &exception, nullptr);
    exception.mRc.mPtr = nullptr;
    IME::MslThrow("!std::exception!", &exception, nullptr);
    IME::MslThrow(nullptr, nullptr, nullptr);
    CHECK(true);
}

static void TestFindFirstFile() {
    NS_MacDoze::_WIN32_FIND_DATAA found;
    // The game's language detection: the first entry of data:language.
    NS_MacDoze::InternalHandle* handle = NS_MacDoze::FindFirstFile("TPW:Theme Park Data:data:language:*", &found);
    CHECK(handle != reinterpret_cast<NS_MacDoze::InternalHandle*>(static_cast<intptr_t>(-1)));
    CHECK(std::strcmp(found.cFileName, "American") == 0);
    CHECK(found.dwFileAttributes == 0x10);
    CHECK(NS_MacDoze::FindClose(handle) == 1);
    handle = NS_MacDoze::FindFirstFile("data:*.SAM", &found);
    CHECK(std::strcmp(found.cFileName, "sound.sam") == 0);
    CHECK(found.dwFileAttributes == 0x80 && found.nFileSizeLow == 8);   // the user folder's "override"
    NS_MacDoze::FindClose(handle);
    // A file's last write time comes out as a FILETIME (unit w108: the newest park file is picked by it).
    CHECK(found.ftLastWriteTime[1] != 0 || found.ftLastWriteTime[0] != 0);
    CHECK(found.ftLastWriteTime[0] == found.ftCreationTime[0] && found.ftLastWriteTime[1] == found.ftCreationTime[1]);
    const uint64_t written = (static_cast<uint64_t>(found.ftLastWriteTime[1]) << 32) | found.ftLastWriteTime[0];
    CHECK(written > 116444736000000000ull + 1500000000ull * 10000000ull);   // after 2017
    handle = NS_MacDoze::FindFirstFile("data:*.wad", &found);
    CHECK(handle == reinterpret_cast<NS_MacDoze::InternalHandle*>(static_cast<intptr_t>(-1)));
}

// NS_MacDoze::CompareFileTime: the pairs and answers are the original's (macdoze 0x10006310 run in the emulator by
// a one-off script which also found 0 differences over 400 random pairs). Times are compared to the second
// (the Mac epoch 1904 is 95616284229632000 ticks after 1601), so the pairs less than a second apart in the same second answer 0.
static void TestCompareFileTime() {
    struct Pair {
        uint64_t a, b;
        int32_t answer;
    };
    static const Pair pairs[] = {
        {0x1d882cb9b208000ull, 0x1d882cb9b208000ull, 0},
        {0x1d882cb9b208000ull, 0x1d882cb9b208001ull, 0},
        {0x1d882cb9b208001ull, 0x1d882cb9b208000ull, 0},
        {0x1d882cb9b208000ull, 0x1d882cb9bb9167full, -1},
        {0x1d882cb9b208000ull, 0x1d882cb9bb91680ull, -1},
        {0x1d882cb9bb91680ull, 0x1d882cb9b208000ull, 1},
        {0x1d882cb9e1b7080ull, 0x1d882cb9d82da03ull, 1},
        {0x0ull, 0x0ull, 0},
        {0x0ull, 0x1ull, 0},
        {0x1ull, 0x0ull, 0},
        {0x153b28100400000ull, 0x153b28100400000ull, 0},
        {0x153b28100d8967full, 0x153b28100400000ull, 0},
        {0x153b281003fffffull, 0x153b28100400000ull, 0},
        {0x153b280ffa76980ull, 0x153b28100400000ull, -1},
        {0x153b280ff0ed300ull, 0x153b280ffa76980ull, -1},
        {0x153b280ffa76981ull, 0x153b280ffa76980ull, 1},
        {0xffffffffffffffffull, 0x0ull, 0},
        {0x0ull, 0xffffffffffffffffull, 0},
        {0xffffffffffffffffull, 0xfffffffffffffffeull, 0},
        {0x8000000000000000ull, 0x7fffffffffffffffull, 0},
        {0xffffffffull, 0x100000000ull, 0},
        {0x100000000ull, 0xffffffffull, 0},
    };
    for (const Pair& pair : pairs) {
        const NS_MacDoze::tagFILETIME a = {static_cast<uint32_t>(pair.a), static_cast<uint32_t>(pair.a >> 32)};
        const NS_MacDoze::tagFILETIME b = {static_cast<uint32_t>(pair.b), static_cast<uint32_t>(pair.b >> 32)};
        CHECK(NS_MacDoze::CompareFileTime(&a, &b) == pair.answer);
    }
}

// The Win32 file calls, with the Mac shim's habits (short reads fail, no seeking past the end).
static void TestFileHandles() {
    using namespace NS_MacDoze;
    InternalHandle* const invalid = reinterpret_cast<InternalHandle*>(static_cast<intptr_t>(-1));
    tpw::Config& config = tpw::config();
    Touch(config.gameDir / "data" / "ten.bin", "0123456789");

    CHECK(CreateFile("data:missing.bin", 0x80000000u, 1, nullptr, 3, 0, nullptr) == invalid);
    CHECK(CreateFile("data", 0x80000000u, 1, nullptr, 3, 0, nullptr) == invalid);            // a folder
    CHECK(CreateFile("data:ten.bin", 0xc0000000u, 0, nullptr, 1, 0, nullptr) == invalid);    // CREATE_NEW over a file
    InternalHandle* file = CreateFile("DATA:Ten.bin", 0x80000000u, 1, nullptr, 3, 0x10000000, nullptr);
    CHECK(file != invalid);
    uint32_t done = 99;
    char buffer[16] = {};
    CHECK(GetFileSize(file, nullptr) == 10);
    CHECK(ReadFile(file, buffer, 4, &done, nullptr) == 1 && done == 4 && std::memcmp(buffer, "0123", 4) == 0);
    CHECK(SetFilePointer(file, 2, nullptr, 1) == 6);            // from the current position
    CHECK(SetFilePointer(file, -1, nullptr, 2) == 9);           // from the end
    CHECK(ReadFile(file, buffer, 4, &done, nullptr) == 0 && done == 1 && buffer[0] == '9');   // short: fails
    CHECK(SetFilePointer(file, 11, nullptr, 0) == 0xffffffffu); // past the end: refused
    CHECK(SetFilePointer(file, -1, nullptr, 0) == 0xffffffffu);
    CHECK(SetFilePointer(file, 10, nullptr, 0) == 10);
    CHECK(GetMacFileReference(file) != 0 && FlushFileBuffers(file) == 1);

    // ReadFileReference, the MPEG file player's PBRead: a read at an absolute offset by the Mac reference number, short at the end
    // of the file, -1 for a reference no open file has; the mark is left after the bytes read.
    const int32_t reference = GetMacFileReference(file);
    char bytes[16] = {};
    CHECK(tpw::ReadFileReference(reference, 3, bytes, 4) == 4 && std::memcmp(bytes, "3456", 4) == 0);
    CHECK(SetFilePointer(file, 0, nullptr, 1) == 7);
    CHECK(tpw::ReadFileReference(reference, 8, bytes, 6) == 2 && std::memcmp(bytes, "89", 2) == 0);
    CHECK(tpw::ReadFileReference(reference, 10, bytes, 6) == 0 && tpw::ReadFileReference(reference, 4000, bytes, 6) == 0);
    CHECK(tpw::ReadFileReference(reference, 0, bytes, 0) == 0);
    CHECK(tpw::ReadFileReference(reference + 1000, 0, bytes, 4) == -1 && tpw::ReadFileReference(0, 0, bytes, 4) == -1);
    CHECK(SetFilePointer(file, 10, nullptr, 0) == 10);

    // A read-only mapping of the whole file, and views into it.
    InternalHandle* mapping = CreateFileMapping(file, nullptr, 2, 0, 0, nullptr);
    CHECK(mapping != nullptr);
    auto* view = static_cast<const char*>(MapViewOfFileEx(mapping, 4, 0, 0, 0, nullptr));
    CHECK(view != nullptr && std::memcmp(view, "0123456789", 10) == 0);
    CHECK(static_cast<const char*>(MapViewOfFileEx(mapping, 4, 0, 3, 4, nullptr)) == view + 3);
    CHECK(MapViewOfFileEx(mapping, 4, 0, 8, 4, nullptr) == nullptr);
    CHECK(UnmapViewOfFile(const_cast<char*>(view)) == 1);
    CHECK(CloseHandle(mapping) == 1 && CloseHandle(mapping) == 0);
    CHECK(CloseHandle(file) == 1 && CloseHandle(file) == 0 && CloseHandle(nullptr) == 0 && CloseHandle(invalid) == 0);
    CHECK(ReadFile(file, buffer, 1, &done, nullptr) == 0 && GetFileSize(file, nullptr) == 0xffffffffu);
    CHECK(tpw::ReadFileReference(reference, 0, bytes, 4) == -1);   // a closed file's reference is no longer known

    // Creating and writing happen in the user folder; the game's file is copied before a write.
    InternalHandle* made = CreateFile("save:new.bin", 0xc0000000u, 0, nullptr, 2, 0, nullptr);
    CHECK(made != invalid && WriteFile(made, "abcdef", 6, &done, nullptr) == 1 && done == 6);
    CHECK(SetFilePointer(made, 0, nullptr, 0) == 0 && ReadFile(made, buffer, 6, &done, nullptr) == 1);
    CHECK(std::memcmp(buffer, "abcdef", 6) == 0 && CloseHandle(made) == 1);
    CHECK(fs::file_size(config.userDir / "save" / "new.bin") == 6);
    InternalHandle* edited = CreateFile("data:ten.bin", 0xc0000000u, 0, nullptr, 3, 0, nullptr);
    CHECK(edited != invalid && WriteFile(edited, "XY", 2, &done, nullptr) == 1 && CloseHandle(edited) == 1);
    CHECK(fs::file_size(config.gameDir / "data" / "ten.bin") == 10);
    std::ifstream original(config.gameDir / "data" / "ten.bin");
    std::string text;
    original >> text;
    CHECK(text == "0123456789");
    CHECK(fs::exists(config.userDir / "data" / "ten.bin"));

    // A ride's height map (unit v5L44): SaveRideHeightMap's fopen of the Mac path goes to tpw::GamePathForWriting, the user folder's
    // copy, and the next read of the path (CreateFile, as TPFile_Open's disc storage opens it) takes that copy before the game's.
    const char* const kHeightMap = "data:levels:jungle:Features:1x1east:1x1east.hmp";
    Touch(config.gameDir / "data" / "levels" / "jungle" / "Features" / "1x1east" / "1x1east.hmp", "disc");
    InternalHandle* disc = CreateFile(kHeightMap, 0x80000000u, 0, nullptr, 3, 0, nullptr);
    CHECK(disc != invalid && ReadFile(disc, buffer, 4, &done, nullptr) == 1 && done == 4 && std::memcmp(buffer, "disc", 4) == 0);
    CHECK(CloseHandle(disc) == 1);
    const std::string cached = tpw::GamePathForWriting(kHeightMap);
    CHECK(Same(cached, config.userDir / "data" / "levels" / "jungle" / "Features" / "1x1east" / "1x1east.hmp"));
    std::FILE* written = std::fopen(cached.c_str(), "wb");
    CHECK(written != nullptr && std::fwrite("made!", 5, 1, written) == 1 && std::fclose(written) == 0);
    InternalHandle* reread = CreateFile(kHeightMap, 0x80000000u, 0, nullptr, 3, 0, nullptr);
    CHECK(reread != invalid && ReadFile(reread, buffer, 5, &done, nullptr) == 1 && done == 5 && std::memcmp(buffer, "made!", 5) == 0);
    CHECK(CloseHandle(reread) == 1);
    CHECK(fs::file_size(config.gameDir / "data" / "levels" / "jungle" / "Features" / "1x1east" / "1x1east.hmp") == 4);
    // One the game folder has no copy of is made, folders and all, and then read back the same way.
    const std::string fresh = tpw::GamePathForWriting("data:levels:jungle:Features:_gidol_5:_gidol.hmp");
    CHECK(Same(fresh, config.userDir / "data" / "levels" / "jungle" / "Features" / "_gidol_5" / "_gidol.hmp"));
    CHECK(fs::is_directory(config.userDir / "data" / "levels" / "jungle" / "Features" / "_gidol_5"));
    CHECK(CreateFile("data:levels:jungle:Features:_gidol_5:_gidol.hmp", 0x80000000u, 0, nullptr, 3, 0, nullptr) == invalid);
    written = std::fopen(fresh.c_str(), "wb");
    CHECK(written != nullptr && std::fclose(written) == 0);
    InternalHandle* made2 = CreateFile("data:levels:jungle:Features:_gidol_5:_gidol.hmp", 0x80000000u, 0, nullptr, 3, 0, nullptr);
    CHECK(made2 != invalid && CloseHandle(made2) == 1);
    CHECK(!fs::exists(config.gameDir / "data" / "levels" / "jungle" / "Features" / "_gidol_5"));

    // The player's mail files (unit v5L48). tpw::GamePathForReading gives the user folder's copy of a game path, else the game
    // folder's, else the path as it is (so a missing file still fails to open).
    Touch(config.gameDir / "save" / "users" / "T5L48" / "outbox" / "00000001.jpg", "game");
    CHECK(Same(tpw::GamePathForReading("TPW:Theme Park Data:save:users:T5L48:outbox:00000001.jpg"),
               config.gameDir / "save" / "users" / "T5L48" / "outbox" / "00000001.jpg"));
    Touch(config.userDir / "save" / "users" / "T5L48" / "outbox" / "00000001.jpg", "user");
    CHECK(Same(tpw::GamePathForReading("TPW:Theme Park Data:save:users:T5L48:outbox:00000001.jpg"),
               config.userDir / "save" / "users" / "T5L48" / "outbox" / "00000001.jpg"));
    CHECK(tpw::GamePathForReading("TPW:Theme Park Data:save:users:T5L48:outbox:00000002.jpg") ==
          "TPW:Theme Park Data:save:users:T5L48:outbox:00000002.jpg");
#ifdef TPW_PORT_FIX
    // AddressBook::Save, Outbox::Save and Outbox::WriteMailData write through the SaveStream glue: its open of the colon path makes
    // the file in the user folder, and the loaders' CreateFile (TextFile::Open) reads the same file back (the port fix v5L48; the
    // Mac's open takes the colon path as it is).
    {
        // The checks that no file was made under the colon path as it is are relative to the working directory, so the
        // block runs in an empty folder of its own: a run from a folder that holds such a file (left by a build before the
        // fix) would otherwise see it.
        const fs::path keptCwd = fs::current_path();
        const fs::path literalCwd = config.userDir.parent_path() / "cwd";
        fs::create_directories(literalCwd);
        fs::current_path(literalCwd);
        const char* const kBook = "TPW:Theme Park Data:save:users:T5L48:addrbook.dat";
        SaveStream out;
        SaveStreamCtor(&out);
        CHECK(SaveStreamOpen(&out, kBook) && out.filebufOpen == 1);
        SaveStreamWrite(&out, "a@b.c\n");
        CHECK(SaveStreamClose(&out));
        SaveStreamDestroy(&out);
        const fs::path bookFile = config.userDir / "save" / "users" / "T5L48" / "addrbook.dat";
        CHECK(fs::exists(bookFile) && fs::file_size(bookFile) == 6);
        CHECK(!fs::exists(kBook) && !fs::exists(config.gameDir / "save" / "users" / "T5L48" / "addrbook.dat"));
        InternalHandle* book = CreateFile(kBook, 0x80000000u, 0, nullptr, 3, 0, nullptr);
        CHECK(book != invalid && ReadFile(book, buffer, 6, &done, nullptr) == 1 && done == 6 && std::memcmp(buffer, "a@b.c\n", 6) == 0);
        CHECK(CloseHandle(book) == 1);
        // A mail written the same way into the outbox (the user folder's, as Outbox::Load's CreateDirectory makes it) is read back by
        // ReadMailData's stream.
        const char* const kMail = "TPW:Theme Park Data:save:users:T5L48:outbox:00000003.dat";
        SaveStreamCtor(&out);
        CHECK(SaveStreamOpen(&out, kMail));
        SaveStreamWrite(&out, "7\nsubject\n");
        CHECK(SaveStreamClose(&out));
        SaveStreamDestroy(&out);
        const fs::path mailFile = config.userDir / "save" / "users" / "T5L48" / "outbox" / "00000003.dat";
        CHECK(fs::exists(mailFile) && fs::file_size(mailFile) == 10);
        SaveStream in;
        outbox_callee::StreamCtor(&in);
        CHECK(outbox_callee::StreamOpen(&in, kMail) && in.filebufOpen == 1);
        char line[16] = {};
        outbox_callee::StreamGetline(&in, line, sizeof(line), outbox_callee::StreamWiden(&in));
        CHECK(std::strcmp(line, "7") == 0);
        outbox_callee::StreamGetline(&in, line, sizeof(line), '\n');
        CHECK(std::strcmp(line, "subject") == 0 && in.ios->mState == 0);
        outbox_callee::StreamDestroy(&in);
        // Outbox::DeleteMail removes the same file.
        outboxdel_callee::Unlink(kMail);
        CHECK(!fs::exists(mailFile));
        // A mail neither folder has fails to open, and reading makes no folder for it.
        outbox_callee::StreamCtor(&in);
        CHECK(!outbox_callee::StreamOpen(&in, "TPW:Theme Park Data:save:users:U5L48:outbox:00000004.dat") && in.filebufOpen == 0);
        outbox_callee::StreamDestroy(&in);
        CHECK(!fs::exists(config.userDir / "save" / "users" / "U5L48"));
        CHECK(!fs::exists(kMail));
        CHECK(fs::is_empty(literalCwd));
        fs::current_path(keptCwd);
    }
#endif

    // Listing more than one entry, then files and folders coming and going.
    _WIN32_FIND_DATAA found;
    InternalHandle* search = FindFirstFile("save:*", &found);
    int entries = 1;
    while (FindNextFile(search, &found) != 0) ++entries;
    CHECK(entries >= 3 && FindNextFile(search, &found) == 0 && FindClose(search) == 1);
    CHECK(CopyFile("data:ten.bin", "save:copy.bin", 1) == 1 && CopyFile("data:ten.bin", "save:copy.bin", 1) == 0);
    CHECK(MoveFile("save:copy.bin", "save:moved.bin") == 1 && GetFileAttributes("save:copy.bin") == 0xffffffffu);
    CHECK(MoveFile("save:moved.bin", "save:new.bin") == 0);     // the target exists
    CHECK(SetFileAttributes("save:moved.bin", 0x80) == 1 && SetFileAttributes("save:copy.bin", 0x80) == 0);
    CHECK(DeleteFile("save:moved.bin") == 1 && DeleteFile("save:moved.bin") == 0);
    CHECK(DeleteFile("data:sound.sam.finfo") == 0);             // nothing in the game folder is deleted
    CHECK(CreateDirectory("save:empty", nullptr) == 1 && RemoveDirectory("save:empty") == 1);
    _SYSTEM_INFO info;
    GetSystemInfo(&info);
    CHECK(info.dwAllocationGranularity == 0x10000);
}

static void TestMacFileCalls() {
    // The CD check of TPMain.cpp: the marker file on a locked volume.
    unsigned char path[256];
    SamsUtilities::UString::c2pcpy(path, "Theme Park:Theme Park Data:data:ui:Here2000.txt");
    FSSpec spec;
    CHECK(FSMakeFSSpec(0, 0, path, &spec) == 0);
    CHECK(spec.name[0] == 12 && std::memcmp(spec.name + 1, "Here2000.txt", 12) == 0);
    // The host file behind the spec (what QuickTime is handed for a film).
    CHECK(tpw::HostPathOfSpec(&spec).filename() == "Here2000.txt" && std::filesystem::exists(tpw::HostPathOfSpec(&spec)));
    HVolumeParam volume = {};
    volume.ioVRefNum = spec.vRefNum;
    CHECK(PBHGetVInfoSync(&volume) == 0);
    CHECK((volume.ioVAtrb & 0x8080) != 0);
    SamsUtilities::UString::c2pcpy(path, "data:ui:NotHere.txt");
    CHECK(FSMakeFSSpec(0, 0, path, &spec) == -43);
    FSSpec unknown = {};
    SamsUtilities::UString::c2pcpy(unknown.name, "never made.mov");
    CHECK(tpw::HostPathOfSpec(&unknown).empty());

    // "debug options" exists only when the launcher set an override; its resource holds the bytes.
    SamsUtilities::UString::c2pcpy(path, "debug options");
    CHECK(FSMakeFSSpec(0, 0, path, &spec) == -43);
    tpw::config().debugOptions[1] = 0;   // windowed
    CHECK(FSMakeFSSpec(0, 0, path, &spec) == 0);
    const int16_t file = FSpOpenResFile(&spec, 1);
    CHECK(file != -1);
    UseResFile(file);
    Handle options = GetNamedResource(0x444f5054, path);
    CHECK(options != nullptr);
    CHECK(static_cast<uint8_t>((*options)[0]) == 0xff && (*options)[1] == 0 &&
          static_cast<uint8_t>((*options)[3]) == 0xff);
    CloseResFile(file);
    CHECK(GetNamedResource(0x444f5054, path) == nullptr);
    tpw::config().debugOptions[1] = 0xff;

    // The application folder the game reads its project directory from.
    SamsUtilities::UString projectDir;
    SamsUtilities::UFolder* folder = SamsUtilities::gThisProcess.GetFolder();
    folder->GetPath(projectDir);
    CHECK(std::strcmp(projectDir.mText, "TPW:Theme Park Data:") == 0);
    CHECK(folder->GetItem(SamsUtilities::UString("development data"), 0x666f6c64) == nullptr);
    SamsUtilities::UFileItem* dataFolder = folder->GetItem(SamsUtilities::UString("DATA"), 0x666f6c64);
    CHECK(dataFolder != nullptr);
    dataFolder->GetPath(projectDir);
    CHECK(std::strcmp(projectDir.mText, "TPW:Theme Park Data:DATA:") == 0);
    delete dataFolder;
}

static void TestDialogs() {
    // MessageBoxW (the game's exit error box): no box, a log line with the title and the text, and IDOK.
    const char16_t* title = u"Theme Park World";
    CHECK(NS_MacDoze::MessageBoxW(nullptr, u"out of memory (x)", title, 0x10010) == 1);
    CHECK(tpw::MessageBoxLine(u"out of memory (x)", title, 0x10010) ==
          "message box \"Theme Park World\": out of memory (x) (flags 0x10010)");
    CHECK(tpw::MessageBoxLine(u"", u"", 0) == "message box \"\":  (flags 0x0)");
    CHECK(tpw::MessageBoxLine(nullptr, nullptr, 0xffffffffu) == "message box \"(null)\": (null) (flags 0xffffffff)");
    // UTF-16 to UTF-8: ASCII, two-, three- and four-byte characters, a surrogate pair and lone surrogates.
    CHECK(tpw::Utf8(u"abc") == "abc");
    CHECK(tpw::Utf8(u"\u00e9") == "\xc3\xa9");
    CHECK(tpw::Utf8(u"\u20ac") == "\xe2\x82\xac");
    CHECK(tpw::Utf8(u"\U0001f600") == "\xf0\x9f\x98\x80");
    CHECK(tpw::Utf8(u"\xd800") == "\xef\xbf\xbd");
    CHECK(tpw::Utf8(u"\xdc00x") == "\xef\xbf\xbdx");
    CHECK(tpw::Utf8(u"\xd83dx") == "\xef\xbf\xbdx");
}

// NS_MacDoze::SetCursor (platform/cursor.cpp): a cursor becomes the one drawn over the frame; NULL keeps it.
static int gCursorDraws = 0;
static void TestMacDozeCursor() {
    SamsUtilities::UCursor cursor;
    cursor.mDraw = [](SamsUtilities::UCursor*) { ++gCursorDraws; };
    NS_MacDoze::SetCursor(nullptr);
    tpw::DrawCursorOverlay();
    CHECK(gCursorDraws == 0);
    NS_MacDoze::SetCursor(&cursor);
    tpw::DrawCursorOverlay();
    CHECK(gCursorDraws == 1);
    NS_MacDoze::SetCursor(nullptr);
    tpw::DrawCursorOverlay();
    CHECK(gCursorDraws == 2);
    cursor.Reset();
    tpw::DrawCursorOverlay();
    CHECK(gCursorDraws == 2);
}

static void TestKeys() {
    // Values of the original's table (macdoze InitialiseTables): return, escape, the
    // keypad's enter and '/' as extended keys, F1, a letter (sent as its character).
    uint16_t flags = 0xffff;
    CHECK(NS_MacDoze::MacToWindowsVirtualKey(0x24, flags) == 0x0d && flags == 0);
    CHECK(NS_MacDoze::MacToWindowsVirtualKey(0x35, flags) == 0x1b && flags == 0);
    CHECK(NS_MacDoze::MacToWindowsVirtualKey(0x4c, flags) == 0x0d && flags == 0x100);
    CHECK(NS_MacDoze::MacToWindowsVirtualKey(0x4b, flags) == 0x6f && flags == 0x100);
    CHECK(NS_MacDoze::MacToWindowsVirtualKey(0x7a, flags) == 0x70 && flags == 0);
    CHECK(NS_MacDoze::MacToWindowsVirtualKey(0x00, flags) == 0 && flags == 0);
    CHECK(tpw::MacKeyCodeFromScancode(SDL_SCANCODE_RETURN) == 0x24);
    CHECK(tpw::MacKeyCodeFromScancode(SDL_SCANCODE_A) == 0x00);
    CHECK(tpw::MacKeyCodeFromScancode(SDL_SCANCODE_MUTE) == 0xff);
    // GetAsyncKeyState's keys: escape and space skip the movies, letters are themselves.
    CHECK(tpw::ScancodeFromWindowsKey(0x1b) == SDL_SCANCODE_ESCAPE);
    CHECK(tpw::ScancodeFromWindowsKey(0x20) == SDL_SCANCODE_SPACE);
    CHECK(tpw::ScancodeFromWindowsKey('Q') == SDL_SCANCODE_Q);
    CHECK(tpw::ScancodeFromWindowsKey('0') == SDL_SCANCODE_0);
    CHECK(tpw::ScancodeFromWindowsKey(0x25) == SDL_SCANCODE_LEFT);
    CHECK(tpw::ScancodeFromWindowsKey(0x07) == 0);
    CHECK(tpw::MacModifiersFromSDL(SDL_KMOD_LSHIFT | SDL_KMOD_RCTRL) == 0x1200);
    CHECK(tpw::MacModifiersFromSDL(SDL_KMOD_LGUI | SDL_KMOD_LALT) == 0x900);
}

static void TestKeyboard() {
    // SamsUtilities::UKeyboard (platform/keyboard.cpp): the object SOUND_Init makes and asks through its vtable whether
    // Option and Command are held. SDL's modifier state is set directly; no window is needed.
    SDL_SetModState(SDL_KMOD_NONE);
    SamsUtilities::UKeyboard* keyboard = new SamsUtilities::UKeyboard;
    CHECK(keyboard->IsOptionDown() == 0 && keyboard->IsCommandDown() == 0);
    SDL_SetModState(SDL_KMOD_LALT);
    CHECK(keyboard->IsOptionDown() == 1 && keyboard->IsCommandDown() == 0);
    SDL_SetModState(SDL_KMOD_RGUI);
    CHECK(keyboard->IsOptionDown() == 0 && keyboard->IsCommandDown() == 1);
    SDL_SetModState(static_cast<SDL_Keymod>(SDL_KMOD_LGUI | SDL_KMOD_RALT));
    CHECK(keyboard->IsOptionDown() == 1 && keyboard->IsCommandDown() == 1);
    SDL_SetModState(static_cast<SDL_Keymod>(SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_CAPS));
    CHECK(keyboard->IsOptionDown() == 0 && keyboard->IsCommandDown() == 0);
    // GetModifiers answers the Mac's word from GetKeys: control 0x1000, command 0x100, shift 0x200, option 0x800, no Caps Lock.
    CHECK(keyboard->GetModifiers() == 0x1200);
    SDL_SetModState(SDL_KMOD_NONE);
    CHECK(keyboard->GetModifiers() == 0);
    SDL_SetModState(SDL_KMOD_LGUI);
    CHECK(keyboard->GetModifiers() == 0x100);
    SDL_SetModState(static_cast<SDL_Keymod>(SDL_KMOD_RGUI | SDL_KMOD_LALT | SDL_KMOD_RSHIFT | SDL_KMOD_LCTRL));
    CHECK(keyboard->GetModifiers() == 0x1b00);
    SDL_SetModState(SDL_KMOD_NONE);
    delete keyboard;
}

namespace {
// A UGamework that records what the run loop sends it (TestScriptedClick).
struct ClickRecorder : SamsUtilities::UGamework {
    std::vector<std::string> log;
    int passes = 0;
    ClickRecorder() : UGamework(0) {}
    static std::string At(const SamsUtilities::UEvent& event) {
        const SamsUtilities::UPoint where = event.GetPosition();
        return std::to_string(where.x) + "," + std::to_string(where.y);
    }
    bool Process() override {
        ++passes;
        float x = -1, y = -1;
        bool down = false;
        const bool scripted = tpw::ScriptedPointer(x, y, down);
        log.push_back("process " + std::to_string(passes) + " scripted " + (scripted ? "1" : "0") + " at " +
                      std::to_string(static_cast<int>(x)) + "," + std::to_string(static_cast<int>(y)) + " held " +
                      (down ? "1" : "0") + " async " + (NS_MacDoze::GetAsyncKeyState(1) != 0 ? "1" : "0"));
        return true;
    }
    void HandleMouseMoved(const SamsUtilities::UEvent& event) override { log.push_back("moved " + At(event)); }
    void HandleMouseDown(const SamsUtilities::UEvent& event, SamsUtilities::MouseButton button) override {
        log.push_back("down " + std::to_string(button) + " " + At(event));
    }
    void HandleMouseUp(const SamsUtilities::UEvent& event, SamsUtilities::MouseButton button) override {
        log.push_back("up " + std::to_string(button) + " " + At(event));
    }
    void HandleTyping(char character, char keyCode, uint32_t modifiers, bool down) override {
        char text[64];
        std::snprintf(text, sizeof text, "typing %d key %02x mods %x %s", character, static_cast<uint8_t>(keyCode), modifiers,
                      down ? "down" : "up");
        log.push_back(text);
    }
};
}  // namespace

static void TestScriptedClick() {
    // --click X,Y@N (platform/gamework.cpp): on pass N the loop sends a move and a left button down at the game pixel, on
    // pass N + 1 the button up; between the two GetAsyncKeyState(1) reports the button held and the cursor sits on the
    // pixel; after the release the pointer stays scripted (and still) until a real mouse motion. No window: the origin is
    // 0,0 and the game pixel is the event's position. Two clicks, the second on the last pass (released never).
    tpw::Config& config = tpw::config();
    const std::vector<tpw::Config::ScriptedClick> savedClicks = config.clicks;
    const int32_t savedFrames = config.maxFrames;
    config.clicks = {{2, 1326, 121}, {4, 10, 20}};
    config.typing = {{1, "aB\r"}};   // 'a' down on pass 1 and up on 2, 'B' (shifted) on 3 and 4, return on 5 (never reached)
    config.maxFrames = 4;
    ClickRecorder recorder;
    float x = 0, y = 0;
    bool down = false;
    CHECK(!tpw::ScriptedPointer(x, y, down));
    const bool events = SDL_InitSubSystem(SDL_INIT_EVENTS);   // the queue, for the synthetic motion below; no window
    recorder.Run();
    config.clicks = savedClicks;
    config.typing.clear();
    config.maxFrames = savedFrames;
    const std::vector<std::string> expected = {
        "typing 97 key 00 mods 0 down",
        "process 1 scripted 0 at -1,-1 held 0 async 0",
        "moved 1326,121",
        "down 0 1326,121",
        "typing 97 key 00 mods 0 up",
        "process 2 scripted 1 at 1326,121 held 1 async 1",
        "up 0 1326,121",
        "typing 66 key 0b mods 200 down",
        "process 3 scripted 1 at 1326,121 held 0 async 0",
        "moved 10,20",
        "down 0 10,20",
        "typing 66 key 0b mods 200 up",
        "process 4 scripted 1 at 10,20 held 1 async 1",
    };
    CHECK(recorder.passes == 4);
    CHECK(recorder.log.size() == expected.size());
    for (size_t i = 0; i < expected.size() && i < recorder.log.size(); ++i) {
        if (recorder.log[i] != expected[i]) std::fprintf(stderr, "scripted click line %zu: %s\n", i, recorder.log[i].c_str());
        CHECK(recorder.log[i] == expected[i]);
    }
    // A real mouse motion ends the scripted pointer. SDL's queue takes a synthetic motion event without a window.
    CHECK(tpw::ScriptedPointer(x, y, down) && x == 10 && y == 20 && down);
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = 5;
    motion.motion.y = 6;
    CHECK(events && SDL_PushEvent(&motion));
    config.maxFrames = 1;
    ClickRecorder after;
    after.Run();
    config.maxFrames = savedFrames;
    CHECK(after.log.size() == 2 && after.log[0] == "moved 5,6");
    CHECK(!tpw::ScriptedPointer(x, y, down));
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
}

namespace {
// A UGamework that keeps what a key table would (CKeyTable::KeyDown and KeyUp match the key and the modifiers exactly):
// the key codes and modifiers that went down and have not come up. Walking in first person is the camera table's Up
// with no modifiers (0x7e, the Mac's up arrow), read at every Process pass (TestAutoKeys); turning left is its Left (0x7b,
// TestSeveralKeys).
struct KeyRecorder : SamsUtilities::UGamework {
    std::map<std::pair<int, uint32_t>, bool> held;
    std::map<int32_t, std::vector<int>> walk;   // per pass: whether Up with no modifiers was held, at each Process
    std::map<int32_t, int> turn;                 // per pass: whether Left with no modifiers was held, at its last Process
    int strayUps = 0;                            // releases of a key and modifiers that were not down
    std::string typed;                           // the characters released (the game types a character at its key-up)
    KeyRecorder() : UGamework(0) {}
    bool Process() override {
        walk[tpw::CurrentPass()].push_back(held.count({0x7e, 0}) != 0 ? 1 : 0);
        turn[tpw::CurrentPass()] = held.count({0x7b, 0}) != 0 ? 1 : 0;
        return true;
    }
    void HandleTyping(char character, char keyCode, uint32_t modifiers, bool down) override {
        const std::pair<int, uint32_t> key(static_cast<uint8_t>(keyCode), modifiers);
        if (down) {
            held[key] = true;
        } else {
            if (held.erase(key) == 0) ++strayUps;
            if (character >= 0x20) typed += character;
        }
    }
};

// Runs the scripted keys (passes counted from the first pass of this run) for that many passes.
struct KeysRun {
    KeyRecorder recorder;
    int32_t first = 0;
    // The walk state at the end of a pass (its last Process), and the passes run between a release and a press.
    int Walk(int32_t pass) { return recorder.walk[first - 1 + pass].back(); }
    int Turn(int32_t pass) { return recorder.turn[first - 1 + pass]; }
    int Extra(int32_t pass) { return static_cast<int>(recorder.walk[first - 1 + pass].size()) - 1; }
    KeysRun(const std::vector<tpw::Config::ScriptedKey>& keys, int32_t passes) {
        tpw::Config& config = tpw::config();
        const int32_t savedFrames = config.maxFrames;
        first = tpw::CurrentPass();
        config.keys.clear();
        for (const tpw::Config::ScriptedKey& key : keys)
            config.keys.push_back({key.scancode, first - 1 + key.down, first - 1 + key.up});
        config.maxFrames = first - 1 + passes;
        recorder.Run();
        config.keys.clear();
        config.maxFrames = savedFrames;
    }
};
}  // namespace

static void TestAutoKeys() {
    // The autoKeys (platform/gamework.cpp): a held key is pressed again after the delay and at each interval, each
    // time released first with the modifiers it went down with and pressed with the modifiers held then (0x100054c4).
    // Scripted keys use the fallback timing in passes at 30 a second: the first autoKey 15 passes after the key went
    // down, then one a pass. Shift is a modifier only (tpw-port PR #87): it never takes or releases the remembered key. The port
    // presses again in the same pass (TPW_PORT_FIX autokey); the Mac ran a Process pass in between.
#ifdef TPW_PORT_FIX
    const int extra = 0;
#else
    const int extra = 1;
#endif
    CHECK(tpw::KeyRepeatTiming().delayMs == 500 && tpw::KeyRepeatTiming().intervalMs == 33);
    const tpw::KeyRepeatTiming slowest = tpw::WindowsKeyRepeat(3, 0), fastest = tpw::WindowsKeyRepeat(0, 31);
    CHECK(slowest.delayMs == 1000 && slowest.intervalMs == 400);
    CHECK(fastest.delayMs == 250 && fastest.intervalMs == 33);
    CHECK(tpw::WindowsKeyRepeat(1, 31).delayMs == 500 && tpw::WindowsKeyRepeat(9, 99).delayMs == 1000);
    CHECK(tpw::SystemKeyRepeat().intervalMs >= 1);
    const int32_t up = SDL_SCANCODE_UP, shift = SDL_SCANCODE_LSHIFT;
    {
        // Shift pressed after the first autoKey and let go before Up: walking pauses at the autoKey after Shift goes
        // down and walks on at the one after it comes up.
        KeysRun run({{up, 1, 40}, {shift, 20, 25}}, 45);
        for (int32_t pass = 1; pass <= 45; ++pass) {
            const int want = pass < 20 ? 1 : pass < 25 ? 0 : pass < 40 ? 1 : 0;
            if (run.Walk(pass) != want) std::fprintf(stderr, "autokeys 1: pass %d walks %d\n", pass, run.Walk(pass));
            CHECK(run.Walk(pass) == want);
            // the autoKeys from pass 16 release first; the Mac's pass between reads Up as up
            const int extras = pass >= 16 && pass < 40 ? extra : 0;
            CHECK(run.Extra(pass) == extras);
            if (extras == 1) CHECK(run.recorder.walk[run.first - 1 + pass][0] == 0);
        }
        CHECK(run.recorder.held.empty() && run.recorder.strayUps == 0);
    }
    {
        // Shift pressed and let go before the first autoKey: never seen, walking goes on. Held across it: a pause
        // from the first autoKey to the one after Shift comes up.
        KeysRun quick({{up, 1, 30}, {shift, 5, 10}}, 32);
        for (int32_t pass = 1; pass <= 32; ++pass) CHECK(quick.Walk(pass) == (pass < 30 ? 1 : 0));
        CHECK(quick.recorder.held.empty() && quick.recorder.strayUps == 0);
        KeysRun across({{up, 1, 30}, {shift, 5, 20}}, 32);
        for (int32_t pass = 1; pass <= 32; ++pass)
            CHECK(across.Walk(pass) == (pass < 16 ? 1 : pass < 20 ? 0 : pass < 30 ? 1 : 0));
        CHECK(across.recorder.held.empty() && across.recorder.strayUps == 0);
    }
    {
        // Up let go while Shift is held: released with Shift, as it was pressed; nothing stays down.
        KeysRun run({{up, 1, 30}, {shift, 20, 40}}, 42);
        for (int32_t pass = 1; pass <= 42; ++pass) CHECK(run.Walk(pass) == (pass < 20 ? 1 : 0));
        CHECK(run.recorder.held.empty() && run.recorder.strayUps == 0);
    }
    {
        // Shift down before Up and let go first: Up goes down with Shift (no walking) and walks from the autoKey after
        // Shift comes up.
        KeysRun run({{shift, 1, 25}, {up, 5, 40}}, 42);
        for (int32_t pass = 1; pass <= 42; ++pass)
            CHECK(run.Walk(pass) == (pass >= 25 && pass < 40 ? 1 : 0));
        CHECK(run.recorder.held.empty() && run.recorder.strayUps == 0);
    }
    {
        // A held letter types again at every autoKey, as on the Mac: S down on pass 1 and up on 20 types five (the
        // four autoKeys of passes 16 to 19, then the release). With Shift held on 17 and 18, the two pressed then are capitals.
        KeysRun run({{SDL_SCANCODE_S, 1, 20}}, 21);
        CHECK(run.recorder.typed == "sssss");
        KeysRun shifted({{SDL_SCANCODE_S, 1, 20}, {shift, 17, 19}}, 21);
        CHECK(shifted.recorder.typed == "ssSSs");
        CHECK(shifted.recorder.held.empty() && shifted.recorder.strayUps == 0);
        // A is key code 0, which 0x100054c4 takes for no key: its autoKeys press it again unreleased (one 'a' for a
        // held A, as on the Mac), except when the modifiers changed, when the old pairing comes up first.
        KeysRun a({{SDL_SCANCODE_A, 1, 30}}, 31);
        CHECK(a.recorder.typed == "a" && a.recorder.held.empty() && a.recorder.strayUps == 0);
        KeysRun shiftedA({{SDL_SCANCODE_A, 1, 30}, {shift, 20, 25}}, 31);
        CHECK(shiftedA.recorder.typed == "aAa" && shiftedA.recorder.held.empty() && shiftedA.recorder.strayUps == 0);
    }
    {
        // Real key events: the host's repeats and the modifier keys are not the game's keys. A key the keyboard no
        // longer holds with no key-up seen (here SDL's keyboard state never had it) is released at the pass's end.
        const bool events = SDL_InitSubSystem(SDL_INIT_EVENTS);
        CHECK(events);
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.scancode = SDL_SCANCODE_UP;
        key.key.down = true;
        CHECK(SDL_PushEvent(&key));
        key.key.repeat = true;
        key.key.mod = SDL_KMOD_LSHIFT;
        CHECK(SDL_PushEvent(&key));
        key.key.repeat = false;
        key.key.scancode = SDL_SCANCODE_LSHIFT;
        CHECK(SDL_PushEvent(&key));
        key.type = SDL_EVENT_KEY_UP;
        key.key.down = false;
        CHECK(SDL_PushEvent(&key));
        ClickRecorder recorder;
        tpw::Config& config = tpw::config();
        const int32_t savedFrames = config.maxFrames;
        config.maxFrames = tpw::CurrentPass();
        recorder.Run();
        config.maxFrames = savedFrames;
        const std::vector<std::string> expected = {"typing 30 key 7e mods 0 down", "typing 30 key 7e mods 0 up"};
        CHECK(recorder.log.size() == 3);
        for (size_t i = 0; i < expected.size() && i < recorder.log.size(); ++i) CHECK(recorder.log[i] == expected[i]);
        SDL_QuitSubSystem(SDL_INIT_EVENTS);
    }
}

static void TestSeveralKeys() {
    // One key at a time, as on the Mac (0x100054c4 releases the key that is down before it presses the next, 0x100056a0
    // releases it at any key's key-up): Up held, then Left from pass 10 to 20, turns and stops walking for good (Up is
    // not pressed again). With the launcher's "Several keys at once" (tpw::gPortSeveralKeys) each key is down from its
    // key-down to its own key-up, as on the PC: walking and turning at once.
    const int32_t up = SDL_SCANCODE_UP, left = SDL_SCANCODE_LEFT;
    tpw::gPortSeveralKeys = false;
    {
        KeysRun run({{up, 1, 40}, {left, 10, 20}}, 42);
        for (int32_t pass = 1; pass <= 42; ++pass) {
            CHECK(run.Walk(pass) == (pass < 10 ? 1 : 0));
            CHECK(run.Turn(pass) == (pass >= 10 && pass < 20 ? 1 : 0));
        }
        CHECK(run.recorder.held.empty() && run.recorder.strayUps == 0);
    }
#ifdef TPW_PORT_FIX
    tpw::gPortSeveralKeys = true;
    {
        KeysRun run({{up, 1, 40}, {left, 10, 20}}, 42);
        for (int32_t pass = 1; pass <= 42; ++pass) {
            if (run.Walk(pass) != (pass < 40 ? 1 : 0) || run.Turn(pass) != (pass >= 10 && pass < 20 ? 1 : 0))
                std::fprintf(stderr, "several keys 1: pass %d walks %d turns %d\n", pass, run.Walk(pass), run.Turn(pass));
            CHECK(run.Walk(pass) == (pass < 40 ? 1 : 0));
            CHECK(run.Turn(pass) == (pass >= 10 && pass < 20 ? 1 : 0));
        }
        CHECK(run.recorder.held.empty() && run.recorder.strayUps == 0);
    }
    {
        // Up let go first, while Left (now repeating) is held; then Up again while Left is still held.
        KeysRun run({{up, 1, 20}, {left, 10, 40}, {up, 30, 35}}, 42);
        for (int32_t pass = 1; pass <= 42; ++pass) {
            if (run.Walk(pass) != (pass < 20 || (pass >= 30 && pass < 35) ? 1 : 0) ||
                run.Turn(pass) != (pass >= 10 && pass < 40 ? 1 : 0))
                std::fprintf(stderr, "several keys 2: pass %d walks %d turns %d\n", pass, run.Walk(pass), run.Turn(pass));
            CHECK(run.Walk(pass) == (pass < 20 || (pass >= 30 && pass < 35) ? 1 : 0));
            CHECK(run.Turn(pass) == (pass >= 10 && pass < 40 ? 1 : 0));
        }
        CHECK(run.recorder.held.empty() && run.recorder.strayUps == 0);
    }
    tpw::gPortSeveralKeys = false;
#endif
}

// SDL's own keymap calls (src/events/SDL_keymap_c.h and SDL_keyboard_c.h of the static SDL3 the program links): a test
// sets a layout as each host's video driver does, with no window.
extern "C" {
typedef struct SDL_Keymap SDL_Keymap;
SDL_Keymap* SDL_CreateKeymap(bool auto_release);   // SDL 3.4: true, as its keyboard and Mac driver make one: SDL_SetKeymap frees it
void SDL_SetKeymapEntry(SDL_Keymap* keymap, SDL_Scancode scancode, SDL_Keymod modstate, SDL_Keycode keycode);
void SDL_SetKeymap(SDL_Keymap* keymap, bool send_event);
bool SDL_InitKeyboard(void);
void SDL_QuitKeyboard(void);
}

namespace {
struct LayoutKey {
    SDL_Scancode scancode;
    SDL_Keymod modifiers;
    SDL_Keycode key;
};
void SetLayout(const std::vector<LayoutKey>& keys) {
    SDL_Keymap* keymap = SDL_CreateKeymap(true);
    for (const LayoutKey& key : keys) SDL_SetKeymapEntry(keymap, key.scancode, key.modifiers, key.key);
    SDL_SetKeymap(keymap, false);
}

// What a key gives the game at its key-down: the character HandleTyping is sent (the edit boxes type it), the key the
// key tables get (TPMain.cpp, TPW_PORT_FIX fix-input HandleTyping: the plain key, or the character upper-cased for a
// key with none) and the Mac modifiers.
struct TableKeyRecorder : SamsUtilities::UGamework {
    std::vector<std::string> keys;
    TableKeyRecorder() : UGamework(0) {}
    bool Process() override { return true; }
    void HandleTyping(char character, char keyCode, uint32_t modifiers, bool down) override {
        if (!down) return;
        const char plain = tpw::PlainKeyCharacter(static_cast<uint8_t>(keyCode));
        const int table = plain != 0 ? plain : std::toupper(static_cast<unsigned char>(character));
        char text[64];
        std::snprintf(text, sizeof text, "typed %02x table %02x mods %x", static_cast<uint8_t>(character), table, modifiers);
        keys.push_back(text);
    }
};

// The key `scancode` pressed with the modifier keys held around it, as --hold and --key send them.
std::string PressWith(const std::vector<int32_t>& held, int32_t scancode) {
    tpw::Config& config = tpw::config();
    const int32_t savedFrames = config.maxFrames;
    const int32_t first = tpw::CurrentPass();
    config.keys.clear();
    for (const int32_t modifier : held) config.keys.push_back({modifier, first, first + 3});
    config.keys.push_back({scancode, first + 1, first + 2});
    config.maxFrames = first + 3;
    TableKeyRecorder recorder;
    recorder.Run();
    config.keys.clear();
    config.maxFrames = savedFrames;
    return recorder.keys.size() == 1 ? recorder.keys[0] : "keys " + std::to_string(recorder.keys.size());
}
}  // namespace

static void TestTableKeys() {
    // The key tables (the cheats, the shortcuts) get a character key as the layout's plain key upper-cased, as the PC's
    // virtual keys are, with the modifiers on their own; the edit boxes still type the character with the modifiers
    // applied. Each host's layout as its SDL driver makes it: the Mac's has Shift and Option levels, Windows' and
    // Linux's Shift and AltGr (SDL's mode) but no Alt, so Alt there gives the layout's plain key (SDL 3.4 looks for the
    // key at the lower levels first; 3.2 gave SDL's US key). Either way the tables get the same key.
    CHECK(SDL_InitKeyboard());   // SDL's keycode options (the number row and Latin letters), as the video driver sets them
    const SDL_Keymod shift = SDL_KMOD_SHIFT, alt = SDL_KMOD_ALT, mode = SDL_KMOD_MODE;
    const int32_t lshift = SDL_SCANCODE_LSHIFT, lalt = SDL_SCANCODE_LALT, lctrl = SDL_SCANCODE_LCTRL;
    auto report = [](const char* layout, const std::string& got, const char* want) {
        if (got != want) std::fprintf(stderr, "table keys %s: %s, want %s\n", layout, got.c_str(), want);
        CHECK(got == want);
    };
    // A Mac, US: Option-1 is U+00A1, which no Mac character is (sent as 0); Shift-1 is '!'.
    SetLayout({{SDL_SCANCODE_1, SDL_KMOD_NONE, '1'}, {SDL_SCANCODE_1, shift, '!'}, {SDL_SCANCODE_1, alt, 0xa1},
               {SDL_SCANCODE_5, SDL_KMOD_NONE, '5'}, {SDL_SCANCODE_5, shift, '%'}, {SDL_SCANCODE_5, alt, 0x221e},
               {SDL_SCANCODE_R, SDL_KMOD_NONE, 'r'}, {SDL_SCANCODE_R, shift, 'R'}, {SDL_SCANCODE_R, alt, 0xae},
               {SDL_SCANCODE_G, SDL_KMOD_NONE, 'g'}, {SDL_SCANCODE_G, shift, 'G'}, {SDL_SCANCODE_G, alt, 0xa9},
               {SDL_SCANCODE_C, SDL_KMOD_NONE, 'c'}, {SDL_SCANCODE_C, shift, 'C'}, {SDL_SCANCODE_C, alt, 0xe7},
               {SDL_SCANCODE_C, static_cast<SDL_Keymod>(alt | shift), 0xc7}, {SDL_SCANCODE_L, SDL_KMOD_NONE, 'l'},
               {SDL_SCANCODE_L, shift, 'L'}, {SDL_SCANCODE_L, alt, 0xac}, {SDL_SCANCODE_A, SDL_KMOD_NONE, 'a'}});
    report("mac option-1", PressWith({lalt}, SDL_SCANCODE_1), "typed 00 table 31 mods 800");
    report("mac option-r", PressWith({lalt}, SDL_SCANCODE_R), "typed 00 table 52 mods 800");
    report("mac option-g", PressWith({lalt}, SDL_SCANCODE_G), "typed 00 table 47 mods 800");
    report("mac shift-1", PressWith({lshift}, SDL_SCANCODE_1), "typed 21 table 31 mods 200");
    report("mac shift-5", PressWith({lshift}, SDL_SCANCODE_5), "typed 25 table 35 mods 200");
    report("mac ctrl-shift-option-c", PressWith({lctrl, lshift, lalt}, SDL_SCANCODE_C), "typed 00 table 43 mods 1a00");
    report("mac shift-l", PressWith({lshift}, SDL_SCANCODE_L), "typed 4c table 4c mods 200");
    report("mac l", PressWith({}, SDL_SCANCODE_L), "typed 6c table 4c mods 0");
    // Windows and Linux, US: Shift-1 types '!' and is 1; Alt gives the plain key.
    SetLayout({{SDL_SCANCODE_1, SDL_KMOD_NONE, '1'}, {SDL_SCANCODE_1, shift, '!'}, {SDL_SCANCODE_5, SDL_KMOD_NONE, '5'},
               {SDL_SCANCODE_5, shift, '%'}, {SDL_SCANCODE_R, SDL_KMOD_NONE, 'r'}, {SDL_SCANCODE_R, shift, 'R'},
               {SDL_SCANCODE_A, SDL_KMOD_NONE, 'a'}});
    report("pc shift-1", PressWith({lshift}, SDL_SCANCODE_1), "typed 21 table 31 mods 200");
    report("pc shift-5", PressWith({lshift}, SDL_SCANCODE_5), "typed 25 table 35 mods 200");
    report("pc alt-1", PressWith({lalt}, SDL_SCANCODE_1), "typed 31 table 31 mods 800");
    report("pc alt-r", PressWith({lalt}, SDL_SCANCODE_R), "typed 72 table 52 mods 800");
    // Linux, German: AltGr (mode) on Q types '@' and is no key of the tables, so the character stays; Z and Y swap.
    SetLayout({{SDL_SCANCODE_Q, SDL_KMOD_NONE, 'q'}, {SDL_SCANCODE_Q, mode, '@'}, {SDL_SCANCODE_Y, SDL_KMOD_NONE, 'z'},
               {SDL_SCANCODE_Z, SDL_KMOD_NONE, 'y'}, {SDL_SCANCODE_A, SDL_KMOD_NONE, 'a'}});
    SDL_SetModState(SDL_KMOD_MODE);
    CHECK(tpw::PlainKeyCharacter(0x0c) == 0 && SDL_GetKeyFromScancode(SDL_SCANCODE_Q, mode, false) == '@');
    SDL_SetModState(SDL_KMOD_NONE);
    CHECK(tpw::PlainKeyCharacter(0x0c) == 'Q' && tpw::PlainKeyCharacter(0x10) == 'Z' && tpw::PlainKeyCharacter(0x06) == 'Y');
    report("german alt-y", PressWith({lalt}, SDL_SCANCODE_Y), "typed 7a table 5a mods 800");
    // A Mac, German: Option-L types '@' into a text box and is L to the tables.
    SetLayout({{SDL_SCANCODE_L, SDL_KMOD_NONE, 'l'}, {SDL_SCANCODE_L, shift, 'L'}, {SDL_SCANCODE_L, alt, '@'}});
    report("german mac option-l", PressWith({lalt}, SDL_SCANCODE_L), "typed 40 table 4c mods 800");
    // French (AZERTY): the plain number row is symbols, and the key is the digit on it, as Windows' VK_1 to VK_0 are;
    // A is where QWERTY has Q, M where it has ';'. On a Mac, Option-& is U+F8FF.
    std::vector<LayoutKey> azerty = {{SDL_SCANCODE_Q, SDL_KMOD_NONE, 'a'}, {SDL_SCANCODE_A, SDL_KMOD_NONE, 'q'},
                                     {SDL_SCANCODE_SEMICOLON, SDL_KMOD_NONE, 'm'}, {SDL_SCANCODE_1, alt, 0xf8ff}};
    const SDL_Keycode row[10] = {'&', 0xe9, '"', '\'', '(', '-', 0xe8, '_', 0xe7, 0xe0};
    for (int i = 0; i < 10; ++i) {
        const SDL_Scancode digit = static_cast<SDL_Scancode>(SDL_SCANCODE_1 + i);
        azerty.push_back({digit, SDL_KMOD_NONE, row[i]});
        azerty.push_back({digit, shift, static_cast<SDL_Keycode>(i == 9 ? '0' : '1' + i)});
    }
    SetLayout(azerty);
    report("azerty mac option-&", PressWith({lalt}, SDL_SCANCODE_1), "typed 00 table 31 mods 800");
    report("azerty &", PressWith({}, SDL_SCANCODE_1), "typed 26 table 31 mods 0");
    report("azerty shift-&", PressWith({lshift}, SDL_SCANCODE_1), "typed 31 table 31 mods 200");
    report("azerty pc alt-a", PressWith({lalt}, SDL_SCANCODE_Q), "typed 61 table 41 mods 800");
    report("azerty pc alt-m", PressWith({lalt}, SDL_SCANCODE_SEMICOLON), "typed 6d table 4d mods 800");
    // Russian: no Latin letters, so the keys are QWERTY's (as Windows' virtual keys); the character is none of the Mac's
    // (with Alt, which the layout has no level for, too: its plain key).
    SetLayout({{SDL_SCANCODE_A, SDL_KMOD_NONE, 0x444}, {SDL_SCANCODE_B, SDL_KMOD_NONE, 0x438},
               {SDL_SCANCODE_C, SDL_KMOD_NONE, 0x441}, {SDL_SCANCODE_D, SDL_KMOD_NONE, 0x432},
               {SDL_SCANCODE_R, SDL_KMOD_NONE, 0x43a}});
    report("russian r", PressWith({}, SDL_SCANCODE_R), "typed 00 table 52 mods 0");
    report("russian alt-r", PressWith({lalt}, SDL_SCANCODE_R), "typed 00 table 52 mods 800");
#ifdef TPW_PORT_FIX
    // German (TPW_PORT_FIX typedletters): a key whose character is a Latin-1 letter types it as that byte, its UTF-16 code,
    // with Shift its capital; the tables get the same byte (no plain key). With Option or Alt it types none, as above.
    SetLayout({{SDL_SCANCODE_APOSTROPHE, SDL_KMOD_NONE, 0xe4}, {SDL_SCANCODE_APOSTROPHE, shift, 0xc4},
               {SDL_SCANCODE_SEMICOLON, SDL_KMOD_NONE, 0xf6}, {SDL_SCANCODE_MINUS, SDL_KMOD_NONE, 0xdf},
               {SDL_SCANCODE_LEFTBRACKET, SDL_KMOD_NONE, 0xfc}, {SDL_SCANCODE_APOSTROPHE, alt, 0xe6}});
    report("german a-umlaut", PressWith({}, SDL_SCANCODE_APOSTROPHE), "typed e4 table e4 mods 0");
    report("german shift-a-umlaut", PressWith({lshift}, SDL_SCANCODE_APOSTROPHE), "typed c4 table c4 mods 200");
    report("german o-umlaut", PressWith({}, SDL_SCANCODE_SEMICOLON), "typed f6 table f6 mods 0");
    report("german sharp-s", PressWith({}, SDL_SCANCODE_MINUS), "typed df table df mods 0");
    report("german option-a-umlaut", PressWith({lalt}, SDL_SCANCODE_APOSTROPHE), "typed 00 table 00 mods 800");
#endif
    // Keys with no character: the arrows and F12 are the tables' own virtual keys (HandleTyping never asks).
    CHECK(tpw::PlainKeyCharacter(0x7e) == 0 && tpw::PlainKeyCharacter(0x6f) == 0 && tpw::PlainKeyCharacter(0xff) == 0);
    SDL_SetKeymap(nullptr, false);
    SDL_QuitKeyboard();
}

#ifdef _WIN32
unsigned tpw_win_game_code_page();   // platform/win/posix_win.h, ahead of tpw_platform's files only
#endif

// Player names in a Hebrew, Japanese, Korean or Chinese game (code_page.cpp): the shim converts the game's narrow text in that
// language's code page, the name comes back the same, and its folder on the host has the name in UTF-8 (UTF-16 on Windows). Every
// other language (code page 0) keeps Latin-1 and today's bytes and folder names.
static void TestCodePages(const fs::path& scratch) {
#ifdef _WIN32
    // A Latin name's accented byte is its letter in the system's code page, whatever the process's says (platform/path_text.h).
    tpw::SetGameCodePage(0);
    if (tpw_win_game_code_page() == 1252) {
        CHECK(tpw::HostNameOf("Jos\xe9").native() == std::wstring(L"Jos\u00e9"));
        CHECK(tpw::GameNameOf(fs::path(std::wstring(L"Jos\u00e9"))) == "Jos\xe9");
    }
    CHECK(tpw::GameNameOf(tpw::HostNameOf("plain")) == "plain");
#endif
    tpw::Config& config = tpw::config();
    const fs::path oldGame = config.gameDir, oldUser = config.userDir;
    config.gameDir = scratch / "game";
    config.userDir = scratch / "user";
    fs::create_directories(config.gameDir);
    fs::create_directories(config.userDir);

    CHECK(tpw::CodePageOfLanguage(0x40d) == 1255 && tpw::CodePageOfLanguage(0x11) == 932 && tpw::CodePageOfLanguage(0x412) == 949);
    CHECK(tpw::CodePageOfLanguage(0x404) == 950 && tpw::CodePageOfLanguage(0x804) == 936);
    for (uint32_t latin : {0x409u, 0x809u, 0x40cu, 0x407u, 0x410u, 0x40au, 0x413u, 0x406u, 0x41du, 0x415u, 0x41eu, 0u})
        CHECK(tpw::CodePageOfLanguage(latin) == 0);
    CHECK(tpw::GameCodePage() == 0);

    struct Name {
        uint32_t codePage;
        std::u16string text;
        std::string bytes;
    };
    const Name names[] = {
        {1255, u"שםTess", "\xF9\xED" "Tess"},                            // "שםTess"
        {1255, u"דני", "\xE3\xF0\xE9"},                               // "דני"
        {932, u"ソニー太郎", "\x83\x5C\x83\x6A\x81\x5B\x91\xBE\x98\x59"},   // "ソニー太郎": ソ's second byte is '\'
        {949, u"김민준", "\xB1\xE8\xB9\xCE\xC1\xD8"},                   // "김민준"
        {950, u"許功蓋", "\xB3\x5C\xA5\x5C\xBB\x5C"},                   // "許功蓋": every second byte is '\'
        {936, u"王小明", "\xCD\xF5\xD0\xA1\xC3\xF7"},                   // "王小明"
    };
    for (const Name& name : names) {
        std::string bytes;
        std::u16string text;
        CHECK(tpw::EncodeCodePage(name.codePage, name.text, bytes) && bytes == name.bytes);
        CHECK(tpw::DecodeCodePage(name.codePage, name.bytes, text) && text == name.text);

        // Through the shim, as UniStringToString and StringToUniString call it.
        tpw::SetGameCodePage(name.codePage);
        char narrow[32];
        char16_t wide[32];
        int32_t defaulted = 7;
        const auto size = static_cast<int32_t>(name.bytes.size()) + 1;
        CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, name.text.c_str(), -1, nullptr, 0, nullptr, nullptr) == size);
        CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, name.text.c_str(), -1, narrow, sizeof narrow, nullptr, &defaulted) == size);
        CHECK(defaulted == 0 && std::string(narrow) == name.bytes);
        CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, name.text.c_str(), -1, narrow, size - 1, nullptr, nullptr) == 0);
        const auto length = static_cast<int32_t>(name.text.size()) + 1;
        CHECK(NS_MacDoze::MultiByteToWideChar(0, 0, name.bytes.c_str(), -1, nullptr, 0) == length);
        CHECK(NS_MacDoze::MultiByteToWideChar(0, 0, name.bytes.c_str(), -1, wide, 32) == length && std::u16string(wide) == name.text);
        CHECK(NS_MacDoze::MultiByteToWideChar(0, 0, name.bytes.c_str(), -1, wide, length - 1) == 0);
        CHECK(NS_MacDoze::IsDBCSLeadByte(static_cast<uint8_t>(name.bytes[0])) == (name.codePage == 1255 ? 0 : 1));
        CHECK(NS_MacDoze::IsDBCSLeadByte('T') == 0);

        // A trail byte that is '\' does not split the path.
        CHECK(Join(tpw::SplitGamePath("save:users:1" + name.bytes)) == "/save/users/1" + name.bytes);

        // The player's folder: made under its host name, listed and found again by the game's bytes.
        const std::string game = "save:users:1" + name.bytes;
        const fs::path made = tpw::HostPathForWriting(game);
        fs::create_directories(made);
        CHECK(fs::is_directory(config.userDir / "save" / "users" / tpw::HostNameOf("1" + name.bytes)));
        CHECK(tpw::GameNameOf(made.filename()) == "1" + name.bytes);
#ifndef _WIN32
        std::string utf8;
        for (const char16_t c : u"1" + name.text) {   // the folder's name on the disk is the name in UTF-8
            if (c < 0x80) utf8 += static_cast<char>(c);
            else if (c < 0x800) utf8 += {static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 0x3F))};
            else utf8 += {static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
        }
        CHECK(fs::is_directory(config.userDir / "save" / "users" / utf8));
#endif
        bool listed = false;
        for (const tpw::DirEntry& entry : tpw::ListGameFolder("save:users"))
            if (entry.name == "1" + name.bytes && entry.isDirectory) listed = true;
        CHECK(listed);
        CHECK(Same(tpw::FindHostPath(game), config.userDir / "save" / "users" / tpw::HostNameOf("1" + name.bytes)));

        // The language back to a Latin one: the folder is still listed (under a name its code page may not spell) and
        // another player's lookup walks past it; neither throws.
        tpw::SetGameCodePage(0);
        const auto latinListing = tpw::ListGameFolder("save:users");
        CHECK(latinListing.size() == 1 && latinListing[0].isDirectory);
        CHECK(tpw::FindHostPath("save:users:1Nobody").empty());
        fs::remove_all(config.userDir / "save");
        tpw::SetGameCodePage(0);
    }

    // A character the code page lacks becomes the default character, as on Windows; bytes that are not a character become '?'.
    tpw::SetGameCodePage(1255);
    char narrow[16];
    int32_t defaulted = 0;
    CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, u"aソb", -1, narrow, sizeof narrow, nullptr, &defaulted) == 4);
    CHECK(defaulted == 1 && std::string(narrow) == "a?b");
    tpw::SetGameCodePage(932);
    char16_t wide[16];
    CHECK(NS_MacDoze::MultiByteToWideChar(0, 0, "a\x83", -1, wide, 16) == 3 && std::u16string(wide) == u"a?");   // a lead byte at the end
    tpw::SetGameCodePage(0);

    // Latin languages: today's bytes, with nothing new in the way; off Windows the folder's name is those bytes' letters in
    // UTF-8 (the Mac's APFS refuses a name that is not UTF-8).
    CHECK(tpw::GameCodePage() == 0);
    const std::pair<std::u16string, std::string> latin[] = {
        {u"Tess", "Tess"}, {u"José", "Jos\xE9"}, {u"Jürgen", "J\xFCrgen"}, {u"ש", "?"}, {u"ソ", "?"}};
    for (const auto& [text, bytes] : latin) {
        char out[16];
        int32_t used = 0;
        CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, text.c_str(), -1, out, sizeof out, nullptr, &used) ==
                  static_cast<int32_t>(text.size()) + 1 &&
              std::string(out) == bytes);
#ifdef _WIN32
        CHECK(tpw::HostNameOf("1" + bytes) == fs::path("1" + bytes));
#else
        std::string utf8 = "1";
        for (const char c : bytes) {   // Latin-1 to UTF-8
            const auto byte = static_cast<uint8_t>(c);
            if (byte < 0x80) utf8 += c;
            else utf8 += {static_cast<char>(0xC0 | byte >> 6), static_cast<char>(0x80 | (byte & 0x3F))};
        }
        CHECK(tpw::HostNameOf("1" + bytes) == fs::path(utf8));
        CHECK(tpw::GameNameOf(fs::path(utf8)) == "1" + bytes);
#endif
    }
    CHECK(NS_MacDoze::MultiByteToWideChar(0, 0, "Jos\xE9", -1, wide, 16) == 5 && std::u16string(wide) == u"José");
    CHECK(NS_MacDoze::IsDBCSLeadByte(0x83) == 0 && NS_MacDoze::IsDBCSLeadByte(0xE9) == 0);
    CHECK(Join(tpw::SplitGamePath("save:users:1\x83\\x")) == "/save/users/1\x83/x");   // a '\' after a high byte still splits
    const fs::path tess = tpw::HostPathForWriting("save:users:1Tess");
    fs::create_directories(tess);
    CHECK(fs::is_directory(config.userDir / "save" / "users" / "1Tess"));
    CHECK(tpw::ListGameFolder("save:users").size() == 1 && tpw::ListGameFolder("save:users")[0].name == "1Tess");

    // A Latin player's folder made before the language was Hebrew is still found, listed and named the same.
    tpw::SetGameCodePage(1255);
    CHECK(Same(tpw::FindHostPath("save:users:1tess"), config.userDir / "save" / "users" / "1Tess"));
    CHECK(tpw::ListGameFolder("save:users").size() == 1 && tpw::ListGameFolder("save:users")[0].name == "1Tess");
    tpw::SetGameCodePage(0);
    fs::remove_all(config.userDir / "save");

    // A Latin player whose name has an accent (a German keyboard's "Jürgen"): the folder is made, and listed and found again by
    // the game's own bytes. On Windows only where the system's code page is Latin-1's (1252), whose letter the name's byte is.
#ifdef _WIN32
    const bool latinHost = tpw_win_game_code_page() == 1252;
#else
    const bool latinHost = true;
#endif
    if (latinHost) {
        const std::string jurgen = "1J\xFCrgen";
        const fs::path made = tpw::HostPathForWriting("save:users:" + jurgen);
        std::error_code ec;
        fs::create_directories(made, ec);
        CHECK(!ec && fs::is_directory(made));
        CHECK(tpw::GameNameOf(made.filename()) == jurgen);
#ifndef _WIN32
        CHECK(fs::is_directory(config.userDir / "save" / "users" / "1J\xC3\xBCrgen"));   // "1Jürgen" in UTF-8
#endif
        bool listed = false;
        for (const tpw::DirEntry& entry : tpw::ListGameFolder("save:users"))
            if (entry.name == jurgen && entry.isDirectory) listed = true;
        CHECK(listed);
        CHECK(Same(tpw::FindHostPath("save:users:" + jurgen), made));
        CHECK(Same(tpw::FindHostPath("save:users:1j\xFCrgen"), made));   // the lookup ignores the case of the plain letters
        fs::remove_all(config.userDir / "save");
    }
#ifndef _WIN32
    // A host name that is already UTF-8 keeps its bytes both ways when Latin-1 cannot spell it (a home folder's "日本"), and is
    // its Latin-1 when it can, which HostNameOf turns back to the same UTF-8.
    CHECK(tpw::GameNameOf(fs::path("\xE6\x97\xA5\xE6\x9C\xAC")) == "\xE6\x97\xA5\xE6\x9C\xAC");
    CHECK(tpw::HostNameOf("\xE6\x97\xA5\xE6\x9C\xAC") == fs::path("\xE6\x97\xA5\xE6\x9C\xAC"));
    CHECK(tpw::GameNameOf(fs::path("Jos\xC3\xA9")) == "Jos\xE9" && tpw::HostNameOf("Jos\xE9") == fs::path("Jos\xC3\xA9"));
    CHECK(tpw::GameNameOf(fs::path("Jos\xE9")) == "Jos\xE9");   // a name that is not UTF-8 keeps its bytes
#endif

    config.gameDir = oldGame;
    config.userDir = oldUser;
}

static void TestStrings() {
    CHECK(NS_MacDoze::_stricmp("Theme", "tHEME") == 0);
    CHECK(NS_MacDoze::_stricmp("abc", "abd") < 0 && NS_MacDoze::_stricmp("b", "A") > 0);
    CHECK(NS_MacDoze::_wcsicmp(u"American", u"AMERICAN") == 0 && NS_MacDoze::_wcsicmp(u"a", u"ab") < 0);
    char16_t wide[40];
    CHECK(std::u16string(NS_MacDoze::_itow(-1234, wide, 10)) == u"-1234");
    CHECK(std::u16string(NS_MacDoze::_itow(0, wide, 10)) == u"0");
    CHECK(std::u16string(NS_MacDoze::_itow(-1, wide, 16)) == u"ffffffff");
    char narrow[16];
    CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, u"Tess", -1, narrow, sizeof narrow, nullptr, nullptr) == 5);
    CHECK(std::strcmp(narrow, "Tess") == 0);
    CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, u"Tess", -1, nullptr, 0, nullptr, nullptr) == 5);
    CHECK(NS_MacDoze::WideCharToMultiByte(0, 0, u"Tess", -1, narrow, 3, nullptr, nullptr) == 0);
    CHECK(NS_MacDoze::MultiByteToWideChar(0, 0, "park", -1, wide, 40) == 5 && std::u16string(wide) == u"park");

    CHECK(wcslen(u"park") == 4 && wcslen(u"") == 0);
    char16_t buffer[16];
    CHECK(std::u16string(wcscpy(buffer, u"theme")) == u"theme");
    CHECK(std::u16string(wcscat(buffer, u" park")) == u"theme park");
    CHECK(std::u16string(wcsncat(buffer, u"world", 2)) == u"theme parkwo");
    char16_t padded[6] = {9, 9, 9, 9, 9, 9};
    wcsncpy(padded, u"ab", 5);
    CHECK(padded[0] == u'a' && padded[1] == u'b' && padded[2] == 0 && padded[4] == 0 && padded[5] == 9);
    CHECK(wcsncmp(u"abc", u"abd", 2) == 0 && wcsncmp(u"abc", u"abd", 3) < 0 && wcsncmp(u"b", u"a", 1) > 0);
    CHECK(wcsstr(buffer, u"park") == buffer + 6 && wcsstr(buffer, u"zoo") == nullptr && wcsstr(buffer, u"") == buffer);
    // swprintf: 16-bit characters, the string and number conversions, truncation and the zero size
    char16_t text16[16];
    CHECK(swprintf(text16, 16, u"%ls %ls", u"Ab", u"cd") == 5 && std::u16string(text16) == u"Ab cd");
    CHECK(swprintf(text16, 16, u"%d x", 12) == 4 && std::u16string(text16) == u"12 x");
    char16_t text32[32];
    CHECK(swprintf(text32, 32, u"%5d|%-5d|%05d|%x|%X", 42, 42, 42, 255, 255) == 23 &&
          std::u16string(text32) == u"   42|42   |00042|ff|FF");
    CHECK(swprintf(text16, 16, u"%.2ls|%4ls|%-4ls|", u"abcd", u"ab", u"ab") == 13 && std::u16string(text16) == u"ab|  ab|ab  |");
    CHECK(swprintf(text16, 4, u"%ls", u"abcdef") == -1 && std::u16string(text16) == u"abc");
    // a plain %s takes a narrow string (MSL's wide formatter converts it), %ls a wide one
    CHECK(swprintf(text16, 16, u"v %s", "2.04b3") == 8 && std::u16string(text16) == u"v 2.04b3");
    CHECK(swprintf(text16, 16, u"%.3s|%5s|%-4s|", "abcdef", "ab", "ab") == 15 && std::u16string(text16) == u"abc|   ab|ab  |");
    CHECK(swprintf(text16, 16, u"%s|%ls", static_cast<const char*>(nullptr), u"x") == 8 && std::u16string(text16) == u"(null)|x");
    text16[0] = u'z';
    CHECK(swprintf(text16, 0, u"") == -1 && text16[0] == u'z');
    CHECK(swprintf(text16, 16, u"") == 0 && text16[0] == 0);
    CHECK(swprintf(text16, 16, u"100%%%c", u'!') == 5 && std::u16string(text16) == u"100%!");
    // the floating conversions take a double: the number text's "%.2f %%" (flag 8), TbDoubleVTag's "%f"
    CHECK(swprintf(text16, 16, u"%.2f %%", static_cast<double>(100.0f * (512.0f * 0.0009765625f))) == 7 &&
          std::u16string(text16) == u"50.00 %");
    CHECK(swprintf(text16, 16, u"%f", 1.5) == 8 && std::u16string(text16) == u"1.500000");
    CHECK(swprintf(text32, 32, u"%8.3f|%-6.1f|%+.0f|%d", -2.25, 0.25, 2.5, 7) == 20 &&
          std::u16string(text32) == u"  -2.250|0.2   |+2|7");
    CHECK(swprintf(text32, 32, u"%e|%G", 1250.0, 0.5) == 16 && std::u16string(text32) == u"1.250000e+03|0.5");
    CHECK(msl_lower_map['A'] == 'a' && msl_lower_map['Z'] == 'z' && msl_lower_map['['] == '[' && msl_lower_map['a'] == 'a');
    CHECK(NS_MacDoze::IsDBCSLeadByte(0x81) == 0);

    char text[32] = "cd missing";
    const unsigned char* pascal = c2pstr(text);
    CHECK(pascal[0] == 10 && std::memcmp(pascal + 1, "cd missing", 10) == 0);
    unsigned char a[16], b[16];
    SamsUtilities::UString::c2pcpy(a, "American");
    SamsUtilities::UString::c2pcpy(b, "AMERICAN");
    CHECK(EqualString(a, b, false, false) && !EqualString(a, b, true, false));

    SamsUtilities::UString empty;
    SamsUtilities::UString cut("Quit now", 4);
    CHECK(empty.mLength == 0 && empty.mText[0] == '\0');
    CHECK(cut.mLength == 4 && std::strcmp(cut.mText, "Quit") == 0);
    SamsUtilities::UResourceId id(cut, 7);
    CHECK(id.mId == 7 && std::strcmp(id.mType.mText, "Quit") == 0 && id.mType.mText != cut.mText);
    // the version object (platform/samsutils_version.cpp): the default 'vers' resource answers "2.04b3"; a string assignment copies
    SamsUtilities::UVersion version(2, 0, 0, 0);
    CHECK(version.mMajor == 2 && version.mStage == 0x80 && version.mText.mLength == 0);
    version.LoadFromResource(SamsUtilities::UResourceId(SamsUtilities::UString("none"), 9), 0);
    CHECK(version.mText.mLength == 0);
    version.LoadFromResource(SamsUtilities::UVersion::kDefaultVersionResource, 0);
    CHECK(version.mText.mLength == 6 && std::strcmp(version.mText.mText, "2.04b3") == 0 && version.mComment.mLength == 0);
    SamsUtilities::UString copy("old text");
    copy = version.mText;
    CHECK(copy.mLength == 6 && std::strcmp(copy.mText, "2.04b3") == 0 && copy.mText != version.mText.mText);
    SamsUtilities::UString& same = copy;
    copy = same;
    CHECK(copy.mLength == 6 && std::strcmp(copy.mText, "2.04b3") == 0);
    copy = SamsUtilities::UString();
    CHECK(copy.mLength == 0 && copy.mText[0] == '\0');

    int32_t count = 1;
    CHECK(NS_MacDoze::InterlockedIncrement(&count) == 2 && count == 2);
    CHECK(NS_MacDoze::InterlockedDecrement(&count) == 1 && NS_MacDoze::InterlockedDecrement(&count) == 0);

    uint32_t word = 0x11223344;
    SamsUtilities::_USwapBlock32(&word, 1);
    const uint16_t probe = 1;
    CHECK(word == (*reinterpret_cast<const uint8_t*>(&probe) == 1 ? 0x11223344u : 0x44332211u));
    {
        const uint32_t two[2] = {0x11223344, 0xAABBCCDD};
        uint32_t* copy = SamsUtilities::_USwapCopy32(two, 2);
        uint32_t expect[2] = {0x11223344, 0xAABBCCDD};
        SamsUtilities::_USwapBlock32(expect, 2);
        CHECK(copy != two && copy[0] == expect[0] && copy[1] == expect[1] && two[0] == 0x11223344 && two[1] == 0xAABBCCDD);
        SamsUtilities::_USwapDelete(copy);
    }
    {
        // _USwapAllocate: a writable block of the size asked for (also 0 and a size that is not a multiple of 4), freed by _USwapDelete.
        for (uint32_t bytes : {0u, 1u, 7u, 32u, 4096u}) {
            uint8_t* block = static_cast<uint8_t*>(SamsUtilities::_USwapAllocate(bytes));
            CHECK(block != nullptr);
            for (uint32_t i = 0; i < bytes; ++i) block[i] = static_cast<uint8_t>(i * 7);
            CHECK(bytes == 0 || block[bytes - 1] == static_cast<uint8_t>((bytes - 1) * 7));
            SamsUtilities::_USwapDelete(block);
        }
    }
    CHECK(msl_upper_map['a'] == 'A' && msl_upper_map['z'] == 'Z' && msl_upper_map['{'] == '{' &&
          msl_upper_map[0xe9] == 0xe9 && msl_upper_map['5'] == '5');
    const uint64_t before = SamsUtilities::UTimer::GetAbsolute();
    CHECK(SamsUtilities::UTimer::GetAbsolute() >= before);

    // MSL's generator: the first values from its starting state, and after a seed.
    CHECK(msl_rand() == 16838 && msl_rand() == 5758 && msl_rand() == 10113);
    msl_srand(1);
    CHECK(msl_rand() == 16838);
    msl_srand(0);
    CHECK(msl_rand() == 0);

    // The engine's texture upload buffer: 0x10000 elements of 4 bytes, 16-byte aligned,
    // every byte of it usable and zero.
    {
        SamsUtilities::UMemoryAlignedBase block(0x10000, 0x10, 4, nullptr);
        auto* bytes = static_cast<unsigned char*>(block.mData);
        CHECK(bytes != nullptr && (reinterpret_cast<uintptr_t>(bytes) & 0xf) == 0);
        bool zero = true;
        for (size_t i = 0; i < 0x40000; ++i) zero = zero && bytes[i] == 0;
        CHECK(zero);
        bytes[0x3ffff] = 0x5a;
        CHECK(bytes[0x3ffff] == 0x5a);
    }
}

// The arena and the 32-bit pointer fields that live in it.
static void TestArena() {
    // Blocks of every kind: aligned, inside the arena, apart from each other, usable to
    // their last byte; a freed block of a size comes back for the next request of it.
    const size_t sizes[] = {0, 1, 15, 16, 17, 500, 512, 513, 1024, 1025, 70000, 1 << 20, (1 << 20) + 1, 5 << 20};
    void* blocks[sizeof sizes / sizeof sizes[0]];
    int index = 0;
    for (size_t size : sizes) {
        auto* block = static_cast<uint8_t*>(tpw::ArenaAlloc(size));
        CHECK(block != nullptr && tpw::InArena(block) && (reinterpret_cast<uintptr_t>(block) & 15) == 0);
        CHECK(tpw::ArenaSize(block) == size);
        std::memset(block, 0x11 * (index + 1), size);
        blocks[index++] = block;
    }
    for (int i = 0; i < index; ++i) {
        const auto* block = static_cast<const uint8_t*>(blocks[i]);
        bool whole = true;
        for (size_t k = 0; k < sizes[i]; ++k) whole = whole && block[k] == static_cast<uint8_t>(0x11 * (i + 1));
        CHECK(whole);
    }
    void* small = blocks[3];
    void* large = blocks[13];
    tpw::ArenaFree(small);
    tpw::ArenaFree(large);
    CHECK(tpw::ArenaAlloc(16) == small);
    CHECK(tpw::ArenaAlloc((5 << 20) - 100) == large);
    tpw::ArenaFree(nullptr);
    auto* zeroed = static_cast<uint8_t*>(tpw::ArenaAllocZeroed(16));   // a block that held 0x44 bytes before
    CHECK(zeroed != nullptr && zeroed[0] == 0 && zeroed[15] == 0);
    int outside = 0;
    CHECK(!tpw::InArena(&outside) && !tpw::InArena(nullptr));
    CHECK(tpw::gArenaBase == tpw::ArenaBase() && tpw::ArenaOffset(small) == static_cast<uint8_t*>(small) - tpw::gArenaBase);

    char moved[8] = "abcdef";
    NS_MacDoze::CopyMemory(moved + 2, moved, 4);
    CHECK(std::memcmp(moved, "ababcd", 6) == 0);

    // The game's allocator for the engine is the arena.
    void* global = NS_MacDoze::GlobalAlloc(0x40, 100);
    CHECK(tpw::InArena(global) && static_cast<uint8_t*>(global)[99] == 0);
    CHECK(NS_MacDoze::GlobalFree(static_cast<NS_MacDoze::InternalHandle*>(global)) == nullptr);

    // A record with pointer fields, as a file has it: offsets become pointers.
    struct Record {
        uint32_t mValue;
        Ptr32<Record> mNext;
        Ptr32<uint16_t> mWords;
    };
    static_assert(sizeof(Record) == 12, "a record keeps the file's size");
    auto* file = static_cast<uint8_t*>(tpw::ArenaAllocZeroed(64));
    auto* first = reinterpret_cast<Record*>(file);
    auto* second = reinterpret_cast<Record*>(file + 16);
    first->mValue = 7;
    first->mNext.mOffset = 16;    // offsets from the start of the file
    first->mWords.mOffset = 40;
    second->mValue = 9;
    second->mNext.mOffset = 0;
    file[40] = 0x34;
    file[41] = 0x12;
    first->mNext.Relocate(file);
    first->mWords.Relocate(file);
    second->mNext.Relocate(file);
    CHECK(first->mNext == second && first->mNext->mValue == 9 && (*first->mNext).mValue == 9);
    CHECK(second->mNext == nullptr && !second->mNext && static_cast<bool>(first->mNext));
    CHECK(first->mWords[0] == 0x1234 && first->mWords.get() == reinterpret_cast<uint16_t*>(file + 40));
    second->mNext = first;
    CHECK(second->mNext.get() == first && second->mNext->mNext->mNext == first);
    Record copy = *first;         // records can be copied as bytes
    CHECK(copy.mNext == second);
    tpw::ArenaFree(file);

    // The live bytes follow the blocks, and a block made again after a free reuses the range (the high-water mark stays).
    const size_t live = tpw::ArenaLiveBytes();
    void* probe = tpw::ArenaAlloc(100);
    const size_t top = tpw::ArenaHighWater();
    CHECK(tpw::ArenaLiveBytes() == live + 100 && top > tpw::ArenaOffset(probe));
    tpw::ArenaFree(probe);
    CHECK(tpw::ArenaLiveBytes() == live);
    CHECK(tpw::ArenaAlloc(100) == probe && tpw::ArenaHighWater() == top && tpw::ArenaLiveBytes() == live + 100);
    tpw::ArenaFree(probe);
}

// ---- GDI text (platform/gdi.cpp) ---------------------------------------------------------

// A 8-bit BMP with the grey ramp: 14-byte file header, 40-byte info header, 256 colours, rows
// padded to 4 bytes and stored bottom-up. The pixels come top-down, width bytes per row.
static void WriteGreyBmp(const fs::path& path, const uint8_t* pixels, int width, int height) {
    const int stride = (width + 3) & ~3;
    const uint32_t offset = 14 + 40 + 256 * 4;
    const uint32_t size = offset + static_cast<uint32_t>(stride * height);
    std::vector<uint8_t> file(size, 0);
    auto put32 = [&](size_t at, uint32_t value) {
        for (int i = 0; i < 4; ++i) file[at + i] = static_cast<uint8_t>(value >> (8 * i));
    };
    file[0] = 'B';
    file[1] = 'M';
    put32(2, size);
    put32(10, offset);
    put32(14, 40);
    put32(18, static_cast<uint32_t>(width));
    put32(22, static_cast<uint32_t>(height));
    file[26] = 1;
    file[28] = 8;
    put32(34, static_cast<uint32_t>(stride * height));
    put32(46, 256);
    for (int i = 0; i < 256; ++i) {
        for (int k = 0; k < 3; ++k) file[54 + i * 4 + k] = static_cast<uint8_t>(i);
    }
    for (int row = 0; row < height; ++row) {
        std::memcpy(&file[offset + static_cast<size_t>(stride) * (height - 1 - row)], pixels + static_cast<size_t>(row) * width, width);
    }
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

// The BITMAPINFO of TrueTypeRender::render_font_unicode: a top-down 8-bit DIB with a grey ramp.
struct GreyInfo {
    NS_MacDoze::tagBITMAPINFOHEADER header;
    NS_MacDoze::tagRGBQUAD colors[256];
};

static GreyInfo MakeGreyInfo(int width, int height) {
    GreyInfo info;
    std::memset(&info, 0, sizeof info);
    info.header.biSize = sizeof info.header;
    info.header.biWidth = width;
    info.header.biHeight = -height;
    info.header.biPlanes = 1;
    info.header.biBitCount = 8;
    info.header.biClrUsed = 0x100;
    for (int i = 0; i < 256; ++i) {
        info.colors[i].rgbBlue = info.colors[i].rgbGreen = info.colors[i].rgbRed = static_cast<uint8_t>(i);
    }
    return info;
}

// What the sign renderer does for one line of text, into a 2 * 256 by 2 * 64 DIB and the 256 by 64
// mask the 2x2 box filter makes of it; both are written as BMP files when a folder is given.
static void RenderSignPicture(const char* face, int height, int width, int weight, const char* text,
                              const fs::path& folder, const char* name, const char* dibFile, const char* maskFile) {
    using namespace NS_MacDoze;
    InternalHandle* window = GetDC(nullptr);
    GreyInfo info = MakeGreyInfo(512, 128);
    void* bits = nullptr;
    InternalHandle* dib = CreateDIBSection(window, reinterpret_cast<tagBITMAPINFO*>(&info), 0, &bits, nullptr, 0);
    InternalHandle* dc = CreateCompatibleDC(window);
    InternalHandle* oldBitmap = SelectObject(dc, dib);
    SetMapMode(dc, 1);
    tagLOGFONTA logfont;
    std::memset(&logfont, 0, sizeof logfont);
    logfont.lfHeight = -height;
    logfont.lfWidth = width;
    logfont.lfWeight = weight;
    std::strncpy(logfont.lfFaceName, face, sizeof logfont.lfFaceName - 1);
    InternalHandle* font = CreateFontIndirect(&logfont);
    InternalHandle* oldFont = SelectObject(dc, font);
    tagSIZE size = {0, 0};
    GetTextExtentPoint(dc, text, static_cast<int32_t>(std::strlen(text)), &size);
    SetBkColor(dc, 0);
    SetTextColor(dc, 0xffffff);
    TextOut(dc, 0x100 - size.cx / 2, 8, text, static_cast<int32_t>(std::strlen(text)));
    SelectObject(dc, oldFont);
    DeleteObject(font);
    std::vector<uint8_t> mask(256 * 64);
    const auto* source = static_cast<const uint8_t*>(bits);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 256; ++x) {
            const int sum = source[(2 * y) * 512 + 2 * x] + source[(2 * y) * 512 + 2 * x + 1] +
                            source[(2 * y + 1) * 512 + 2 * x] + source[(2 * y + 1) * 512 + 2 * x + 1];
            mask[y * 256 + x] = static_cast<uint8_t>(sum / 4);
        }
    }
    if (!folder.empty()) {
        WriteGreyBmp(folder / dibFile, source, 512, 128);
        WriteGreyBmp(folder / maskFile, mask.data(), 256, 64);
    }
    std::printf("gdi picture %s: \"%s\" in \"%s\" %d: extent %d x %d\n", name, text, face, height, static_cast<int>(size.cx),
                static_cast<int>(size.cy));
    SelectObject(dc, oldBitmap);
    DeleteObject(dib);
    DeleteDC(dc);
    ReleaseDC(nullptr, window);
}

static void TestGdi() {
    using namespace NS_MacDoze;
    const char* const arial = "/System/Library/Fonts/Supplemental/Arial.ttf";
    const bool haveArial = fs::exists(arial);
    if (!haveArial) std::printf("gdi: %s is missing, the font checks are skipped\n", arial);

    // Critical sections: entered twice by one thread and left twice.
    void* section = nullptr;
    EnterCriticalSection(&section);
    EnterCriticalSection(&section);
    LeaveCriticalSection(&section);
    LeaveCriticalSection(&section);
    CHECK(section != nullptr);

    // The 4 byte handle words (bthread_mutex): two neighbours get two mutexes, made by Initialize, and a second thread waits for the
    // first one to leave.
    uint32_t words[2] = {0xdeadbeefu, 0xdeadbeefu};
    InitializeCriticalSection(&words[0]);
    InitializeCriticalSection(&words[1]);
    CHECK(words[0] != 0 && words[1] != 0 && words[0] != words[1]);
    EnterCriticalSection(&words[0]);
    EnterCriticalSection(&words[0]);
    std::atomic<int> entered{0};
    std::thread other([&] {
        EnterCriticalSection(&words[1]);   // the neighbour is free
        LeaveCriticalSection(&words[1]);
        EnterCriticalSection(&words[0]);
        entered = 1;
        LeaveCriticalSection(&words[0]);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(entered == 0);
    LeaveCriticalSection(&words[0]);
    LeaveCriticalSection(&words[0]);
    other.join();
    CHECK(entered == 1);
    DeleteCriticalSection(&words[0]);
    DeleteCriticalSection(&words[1]);
    CHECK(words[0] == 0 && words[1] == 0);

    CHECK(AddFontResource("/nonexistent/folder/missing.ttf") == 0);
    CHECK(AddFontResource("data:fonts:missing.ttf") == 0);
    if (haveArial) {
        CHECK(AddFontResource(arial) >= 1);
        CHECK(AddFontResource(arial) >= 1);   // idempotent
    }

    // A handle that is not ours is refused.
    InternalHandle* const bogus = reinterpret_cast<InternalHandle*>(static_cast<intptr_t>(0x10));
    CHECK(ReleaseDC(nullptr, bogus) == 0);
    CHECK(DeleteObject(bogus) == 0);
    CHECK(SelectObject(bogus, bogus) == nullptr);
    CHECK(SelectObject(nullptr, nullptr) == nullptr);

    InternalHandle* window = GetDC(nullptr);
    CHECK(window != nullptr);
    CHECK(SetMapMode(window, 1) == 1);
    CHECK(SetTextColor(window, 0x123456) == 0xffffff);
    CHECK(SetTextColor(window, 0xffffff) == 0x123456);
    CHECK(SetBkColor(window, 0) == 0xffffff);
    CHECK(SetBkColor(window, 0) == 0);

    // A DC begins with its default font and bitmap selected: they are what the first selection answers.
    tagLOGFONTA logfont;
    std::memset(&logfont, 0, sizeof logfont);
    logfont.lfHeight = -24;
    logfont.lfWeight = 400;
    std::strcpy(logfont.lfFaceName, "Arial");
    InternalHandle* font = CreateFontIndirect(&logfont);
    CHECK(font != nullptr);
    InternalHandle* defaultFont = SelectObject(window, font);
    CHECK(defaultFont != nullptr && defaultFont != font);
    CHECK(DeleteObject(font) == 0);          // selected: still in use

    // The extents: the empty string is 0 wide and the height is lfHeight as stored.
    tagSIZE size = {99, 99};
    CHECK(GetTextExtentPoint(window, "", 0, &size) == 1);
    CHECK(size.cx == 0 && size.cy == -24);
    tagSIZE hello = {0, 0};
    tagSIZE twice = {0, 0};
    CHECK(GetTextExtentPoint(window, "Hello", 5, &hello) == 1);
    CHECK(hello.cx > 0 && hello.cx < 200 && hello.cy == -24);
    CHECK(GetTextExtentPoint(window, "Hello Hello", 11, &twice) == 1);
    CHECK(twice.cx > hello.cx);
    CHECK(GetTextExtentPoint(window, "Hello", 3, &size) == 1);
    CHECK(size.cx > 0 && size.cx < hello.cx);   // the length counts, not the NUL

    // lfWidth scales the advance by lfWidth / (average width of 92 characters).
    tagSIZE reference = {0, 0};
    GetTextExtentPoint(window, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!@\xa3$%^&*()_+-=[]{}()|;':?/<>,.", 92, &reference);
    const int average = reference.cx / 92;
    CHECK(average > 4 && average < 24);
    SelectObject(window, defaultFont);
    DeleteObject(font);
    logfont.lfWidth = average / 2;
    InternalHandle* narrow = CreateFontIndirect(&logfont);
    SelectObject(window, narrow);
    tagSIZE half = {0, 0};
    GetTextExtentPoint(window, "Hello", 5, &half);
    std::printf("gdi: Arial -24: Hello is %d wide, the average width is %d, at lfWidth %d it is %d\n", static_cast<int>(hello.cx),
                average, static_cast<int>(logfont.lfWidth), static_cast<int>(half.cx));
    CHECK(std::abs(half.cx - hello.cx * logfont.lfWidth / average) <= 2);
    CHECK(std::abs(half.cx * 2 - hello.cx) <= hello.cx / 4 + 2);
    SelectObject(window, defaultFont);
    CHECK(DeleteObject(narrow) == 1);

    // A DIB and one letter. The "memory DC" is the window DC again.
    GreyInfo info = MakeGreyInfo(128, 32);
    void* bits = nullptr;
    InternalHandle* dib = CreateDIBSection(window, reinterpret_cast<tagBITMAPINFO*>(&info), 0, &bits, nullptr, 0);
    CHECK(dib != nullptr && bits != nullptr);
    auto* pixels = static_cast<uint8_t*>(bits);
    bool zero = true;
    for (int i = 0; i < 128 * 32; ++i) zero = zero && pixels[i] == 0;
    CHECK(zero);
    CHECK(CreateDIBSection(window, reinterpret_cast<tagBITMAPINFO*>(&info), 1, &bits, nullptr, 0) == nullptr);   // the window's palette: refused
    InternalHandle* memDC = CreateCompatibleDC(window);
    CHECK(memDC == window);
    InternalHandle* defaultBitmap = SelectObject(memDC, dib);
    CHECK(defaultBitmap != nullptr && defaultBitmap != dib);
    logfont.lfWidth = 0;
    font = CreateFontIndirect(&logfont);
    CHECK(SelectObject(memDC, font) == defaultFont);
    CHECK(SetBkColor(memDC, 0) == 0);
    CHECK(SetTextColor(memDC, 0xffffff) == 0xffffff);
    CHECK(TextOut(memDC, 10, 0, "I", 1) == 1);
    bool binary = true;
    int inked = 0;
    int inkInFirstColumn = 0;
    int inkInLastColumn = 0;
    int inkInLastRow = 0;
    int firstRow = 99;
    int lastRow = -1;
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 128; ++x) {
            const uint8_t value = pixels[y * 128 + x];
            binary = binary && (value == 0 || value == 0xff);
            if (value == 0) continue;
            ++inked;
            inkInFirstColumn += x == 0;
            inkInLastColumn += x == 127;
            inkInLastRow += y == 31;
            firstRow = std::min(firstRow, y);
            lastRow = std::max(lastRow, y);
        }
    }
    std::printf("gdi: an Arial -24 \"I\": %d inked pixels, rows %d to %d\n", inked, firstRow, lastRow);
    CHECK(binary && inked > 0);
    CHECK(inkInFirstColumn == 0 && inkInLastColumn == 0 && inkInLastRow == 0);
    CHECK(lastRow - firstRow + 1 < 24);
    // Drawn text is only added: a second letter leaves the first where it was.
    const std::vector<uint8_t> before(pixels, pixels + 128 * 32);
    CHECK(TextOut(memDC, 40, 0, "I", 1) == 1);
    bool kept = true;
    for (int i = 0; i < 128 * 32; ++i) kept = kept && (before[i] == 0 || pixels[i] == before[i]);
    CHECK(kept && std::memcmp(before.data(), pixels, before.size()) != 0);

    CHECK(SelectObject(memDC, defaultBitmap) == dib);
    CHECK(SelectObject(memDC, defaultFont) == font);
    CHECK(DeleteObject(font) == 1);
    CHECK(DeleteObject(dib) == 1);
    CHECK(DeleteDC(memDC) == 1);
    CHECK(GetTextExtentPoint(window, "Hello", 5, &size) == 1);   // the window DC lives on
    CHECK(ReleaseDC(nullptr, window) == 1);
    CHECK(tpw::GdiLiveHandles() == 0);
    CHECK(GetTextExtentPoint(window, "Hello", 5, &size) == 0);   // and now it is gone

    // Pictures of the sign path, when a folder is given (TPW_GDI_PICTURES): a system font, then a game
    // font file (TPW_GDI_GAME_FONT, its family in TPW_GDI_GAME_FACE). Not checks.
    const char* folderName = std::getenv("TPW_GDI_PICTURES");
    const fs::path folder = folderName != nullptr ? fs::path(folderName) : fs::path();
    const fs::path blackFont = "/System/Library/Fonts/Supplemental/Arial Black.ttf";
    if (fs::exists(blackFont)) {
        CHECK(AddFontResource(blackFont.string().c_str()) >= 1);
        RenderSignPicture("Arial Black", 40, 24, 700, "Create New Player", folder, "sign", "sign-dib.bmp", "sign-mask.bmp");
        RenderSignPicture("Arial Black", 40, 24, 700, "Quit Game", folder, "sign-quit", "sign-quit-dib.bmp", "sign-quit-mask.bmp");
    }
    const char* gameFont = std::getenv("TPW_GDI_GAME_FONT");
    const char* gameFace = std::getenv("TPW_GDI_GAME_FACE");
    if (gameFont != nullptr) {
        const int faces = AddFontResource(gameFont);
        std::printf("gdi: game font %s: %d faces\n", gameFont, faces);
        if (gameFace != nullptr) RenderSignPicture(gameFace, 40, 24, 400, "Gargoyle Park", folder, "sign-garg", "sign-garg.bmp", "sign-garg-mask.bmp");
    }
    CHECK(tpw::GdiLiveHandles() == 0);
}

// ---- Resource forks and the fonts of the data disc ---------------------------------------------

// One resource to put in a synthetic fork.
struct TestResource {
    const char* type;
    int id;
    const char* name;    // nullptr: no name
    std::string payload;
};

static void Put16(std::vector<uint8_t>& bytes, size_t at, uint32_t value) {
    bytes[at] = static_cast<uint8_t>(value >> 8);
    bytes[at + 1] = static_cast<uint8_t>(value);
}

static void Put32(std::vector<uint8_t>& bytes, size_t at, uint32_t value) {
    Put16(bytes, at, value >> 16);
    Put16(bytes, at + 2, value & 0xffff);
}

// A resource fork in the file's layout: header and padding up to 0x100, the data section, then the
// map (type list, reference lists, name list). The resources are grouped by type in the given order.
static std::vector<uint8_t> MakeFork(const std::vector<TestResource>& resources) {
    std::vector<std::string> types;
    for (const TestResource& r : resources) {
        if (std::find(types.begin(), types.end(), r.type) == types.end()) types.push_back(r.type);
    }
    std::vector<uint8_t> fork(0x100, 0);
    std::vector<uint32_t> dataOffsets;
    for (const TestResource& r : resources) {
        dataOffsets.push_back(static_cast<uint32_t>(fork.size() - 0x100));
        fork.resize(fork.size() + 4);
        Put32(fork, fork.size() - 4, static_cast<uint32_t>(r.payload.size()));
        fork.insert(fork.end(), r.payload.begin(), r.payload.end());
    }
    const size_t mapOffset = fork.size();
    const size_t typeListAt = 28;
    size_t map = typeListAt + 2 + 8 * types.size() + 12 * resources.size();
    const size_t nameListAt = map;
    std::vector<uint8_t> names;
    std::vector<uint8_t> mapBytes(map, 0);
    Put16(mapBytes, 24, static_cast<uint32_t>(typeListAt));
    Put16(mapBytes, 26, static_cast<uint32_t>(nameListAt));
    Put16(mapBytes, typeListAt, static_cast<uint32_t>(types.size() - 1));
    size_t entry = typeListAt + 2;
    size_t reference = typeListAt + 2 + 8 * types.size();
    for (const std::string& type : types) {
        uint32_t count = 0;
        for (size_t i = 0; i < resources.size(); ++i) {
            if (type != resources[i].type) continue;
            ++count;
            Put16(mapBytes, reference, static_cast<uint32_t>(resources[i].id) & 0xffff);
            if (resources[i].name != nullptr) {
                Put16(mapBytes, reference + 2, static_cast<uint32_t>(names.size()));
                names.push_back(static_cast<uint8_t>(std::strlen(resources[i].name)));
                names.insert(names.end(), resources[i].name, resources[i].name + std::strlen(resources[i].name));
            } else {
                Put16(mapBytes, reference + 2, 0xffff);
            }
            Put32(mapBytes, reference + 4, dataOffsets[i]);   // attributes byte 0
            reference += 12;
        }
        std::memcpy(&mapBytes[entry], type.data(), 4);
        Put16(mapBytes, entry + 4, count - 1);
        Put16(mapBytes, entry + 6, static_cast<uint32_t>(reference - 12 * count - typeListAt));
        entry += 8;
    }
    mapBytes.insert(mapBytes.end(), names.begin(), names.end());
    fork.insert(fork.end(), mapBytes.begin(), mapBytes.end());
    Put32(fork, 0, 0x100);
    Put32(fork, 4, static_cast<uint32_t>(mapOffset));
    Put32(fork, 8, static_cast<uint32_t>(mapOffset - 0x100));
    Put32(fork, 12, static_cast<uint32_t>(mapBytes.size()));
    return fork;
}

static void TestResourceFork() {
    const std::vector<uint8_t> fork = MakeFork({{"sfnt", 1846, "Alpha", "first font"},
                                                {"FOND", -5, nullptr, "family record"},
                                                {"sfnt", 1847, nullptr, std::string("\0second\xff", 8)}});
    const std::vector<tpw::ForkResource> all = tpw::ListResources(fork.data(), fork.size());
    CHECK(all.size() == 3);
    // Grouped by type in the map: both sfnt first, then the FOND.
    CHECK(all[0].type == tpw::ForkType("sfnt") && all[0].id == 1846 && all[0].name == "Alpha");
    CHECK(all[0].size == 10 && std::memcmp(all[0].data, "first font", 10) == 0);
    CHECK(all[1].type == tpw::ForkType("sfnt") && all[1].id == 1847 && all[1].name.empty());
    CHECK(all[1].size == 8 && std::memcmp(all[1].data, "\0second\xff", 8) == 0);
    CHECK(all[2].type == tpw::ForkType("FOND") && all[2].id == -5 && all[2].name.empty());
    CHECK(all[2].size == 13 && std::memcmp(all[2].data, "family record", 13) == 0);
    CHECK(all[0].data >= fork.data() && all[2].data + all[2].size <= fork.data() + fork.size());
    CHECK(tpw::FindResources(fork.data(), fork.size(), tpw::ForkType("sfnt")).size() == 2);
    CHECK(tpw::FindResources(fork.data(), fork.size(), tpw::ForkType("FOND")).size() == 1);
    CHECK(tpw::FindResources(fork.data(), fork.size(), tpw::ForkType("NFNT")).empty());

    // A fork with no resource at all: a type count of 0xffff (count - 1).
    const std::vector<uint8_t> none = MakeFork({{"sfnt", 1, nullptr, "x"}});
    std::vector<uint8_t> empty = none;
    const size_t mapAt = empty[7] | empty[6] << 8 | empty[5] << 16 | empty[4] << 24;
    Put16(empty, mapAt + 28, 0xffff);
    CHECK(tpw::ListResources(empty.data(), empty.size()).empty());

    // Refusals: every one answers "no resources".
    CHECK(tpw::ListResources(nullptr, 0).empty());
    CHECK(tpw::ListResources(fork.data(), 0).empty());
    CHECK(tpw::ListResources(fork.data(), 15).empty());
    const size_t map = fork[7] | fork[6] << 8 | fork[5] << 16 | fork[4] << 24;
    const size_t reference0 = map + 28 + 2 + 8 * 2;   // the first reference of the sfnt list
    auto broken = [&](size_t at, uint32_t value, bool wide) {
        std::vector<uint8_t> copy = fork;
        if (wide) Put32(copy, at, value); else Put16(copy, at, value);
        return tpw::ListResources(copy.data(), copy.size()).empty();
    };
    CHECK(broken(4, static_cast<uint32_t>(fork.size()) + 1, true));     // map offset past the end
    CHECK(broken(4, 0xffffffffu, true));                                  // map offset wrapping
    CHECK(broken(12, 0xffffffffu, true));                                 // map length wrapping
    CHECK(broken(12, 20, true));                                          // map shorter than its fixed part
    CHECK(broken(8, 0xffffffffu, true));                                  // data length past the end
    CHECK(broken(0, 0xffffff00u, true));                                  // data offset past the end
    CHECK(broken(map + 24, 0x7fff, false));                               // type list outside the map
    CHECK(broken(map + 28, 0x0100, false));                               // more types than the map holds
    CHECK(broken(map + 28 + 2 + 6, 0x7fff, false));                       // reference list outside the map
    CHECK(broken(map + 28 + 2 + 4, 0x00ff, false));                       // too many references for the map
    CHECK(broken(reference0 + 2, 0x7000, false));                         // name offset outside the map
    CHECK(broken(reference0 + 4, 0x00ffffff, true));                      // data offset (3 bytes) past the data section
    CHECK(broken(reference0 + 4, 0x0000ffff, true));                      // data offset past the data section
    {
        // A data length that runs past the data section.
        std::vector<uint8_t> copy = fork;
        Put32(copy, 0x100, 0x00ffffffu);
        CHECK(tpw::ListResources(copy.data(), copy.size()).empty());
        // A name whose length byte runs past the map.
        copy = fork;
        const size_t nameAt = map + 28 + 2 + 8 * 2 + 12 * 3;
        copy[nameAt] = 0xff;
        CHECK(tpw::ListResources(copy.data(), copy.size()).empty());
    }
    // Truncation anywhere answers nothing, and corruption of any single byte never reads out of range.
    bool truncated = true;
    for (size_t n = 0; n < fork.size(); ++n) truncated = truncated && tpw::ListResources(fork.data(), n).empty();
    CHECK(truncated);
    bool inside = true;
    for (size_t at = 0; at < fork.size(); ++at) {
        for (uint8_t value : {uint8_t(0), uint8_t(0x7f), uint8_t(0xff)}) {
            std::vector<uint8_t> copy = fork;
            copy[at] = value;
            for (const tpw::ForkResource& r : tpw::ListResources(copy.data(), copy.size())) {
                inside = inside && r.data >= copy.data() && r.data + r.size <= copy.data() + copy.size();
            }
        }
    }
    CHECK(inside);
}

// The table tags of an sfnt, with each table's bytes; empty when the header does not fit.
struct SfntTables {
    std::map<std::string, std::vector<uint8_t>> tables;
    std::vector<uint8_t> raw;
};

static bool ReadSfnt(const uint8_t* data, size_t size, SfntTables& out) {
    if (size < 12 || data[0] != 0 || data[1] != 1 || data[2] != 0 || data[3] != 0) return false;
    const size_t count = data[4] << 8 | data[5];
    if (size < 12 + count * 16) return false;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* entry = data + 12 + i * 16;
        const size_t offset = entry[8] << 24 | entry[9] << 16 | entry[10] << 8 | entry[11];
        const size_t length = entry[12] << 24 | entry[13] << 16 | entry[14] << 8 | entry[15];
        if (offset > size || length > size - offset) return false;
        out.tables[std::string(reinterpret_cast<const char*>(entry), 4)].assign(data + offset, data + offset + length);
    }
    out.raw.assign(data, data + size);
    return true;
}

static std::vector<uint8_t> ReadAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The folder holding extracted/ : TPW_GDI_ROOT, else the directory above the worktree of this source file.
static fs::path ProjectRoot() {
    if (const char* root = std::getenv("TPW_GDI_ROOT")) return root;
    return fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
}

static void TestGdiForkFonts() {
    using namespace NS_MacDoze;
    const fs::path root = ProjectRoot();
    const fs::path dataFonts = root / "extracted/disc-hfs/Theme Park Data/Data/Fonts";
    const fs::path bonusFonts = root / "extracted/Theme_Park_World_Bonus_Stuff/Theme Park World Bonus Stuff/tpwfnt";
    std::error_code ec;
    if (!fs::is_directory(dataFonts, ec) || !fs::is_directory(bonusFonts, ec)) {
        std::printf("gdi: %s or %s is missing, the data disc font checks are skipped\n", dataFonts.string().c_str(), bonusFonts.string().c_str());
        return;
    }
    const char* const names[] = {"BIGLA___.TTF", "BIGLOA__.TTF", "CLUNA___.TTF", "CLUNAB__.TTF", "EGGITAOE.TTF", "GARGA___.TTF",
                                 "GARGSA__.TTF", "GARGSAI_.TTF", "HAUNTAOE.TTF", "INTRA___.TTF", "INTRAB__.TTF", "KRELA___.TTF",
                                 "KRELAB__.TTF", "LINUPA__.TTF", "TANNA___.TTF", "TANNAO__.TTF", "YOUNIA__.TTF"};

    // (b) The sfnt in each resource fork against the Bonus disc's data-fork TTF of the same name.
    int forks = 0;
    for (const char* name : names) {
        const fs::path file = dataFonts / name;
        const fs::path fork = dataFonts / (std::string(name) + ".rsrc");
        const fs::path twin = bonusFonts / name;
        if (!fs::exists(fork, ec) || !fs::exists(twin, ec)) continue;
        ++forks;
        CHECK(fs::file_size(file, ec) == 0);   // the data fork is empty
        const std::vector<uint8_t> bytes = ReadAll(fork);
        const auto sfnts = tpw::FindResources(bytes.data(), bytes.size(), tpw::ForkType("sfnt"));
        CHECK(sfnts.size() == 1);
        CHECK(tpw::FindResources(bytes.data(), bytes.size(), tpw::ForkType("FOND")).size() == 1);
        SfntTables mac;
        CHECK(ReadSfnt(sfnts[0].data, sfnts[0].size, mac));
        const std::vector<uint8_t> twinBytes = ReadAll(twin);
        SfntTables windows;
        CHECK(ReadSfnt(twinBytes.data(), twinBytes.size(), windows));
        const bool identical = mac.raw == windows.raw;
        std::string extra;
        std::string differing;
        for (const auto& table : windows.tables) {
            if (mac.tables.count(table.first) == 0) extra += " " + table.first;
            else if (mac.tables[table.first] != table.second) differing += " " + table.first;
        }
        std::string missing;
        for (const auto& table : mac.tables) {
            if (windows.tables.count(table.first) == 0) missing += " " + table.first;
        }
        std::printf("gdi: %s: resource fork sfnt %zu bytes, tpwfnt %zu bytes, %s; only in tpwfnt:%s; only in the fork:%s; tables that differ:%s\n",
                    name, sfnts[0].size, twinBytes.size(), identical ? "identical" : "NOT identical",
                    extra.empty() ? " none" : extra.c_str(), missing.empty() ? " none" : missing.c_str(),
                    differing.empty() ? " none" : differing.c_str());
        // The same font in two builds: same glyph count and design grid; the Windows build also has a 'kern' table.
        CHECK(mac.tables["maxp"].size() >= 6 && windows.tables["maxp"].size() >= 6);
        CHECK(std::memcmp(&mac.tables["maxp"][4], &windows.tables["maxp"][4], 2) == 0);    // numGlyphs
        CHECK(std::memcmp(&mac.tables["head"][18], &windows.tables["head"][18], 2) == 0);  // unitsPerEm
        CHECK(missing.empty());
        CHECK(extra == " kern" || identical);
    }
    if (forks == 0) {
        std::printf("gdi: no .rsrc files in %s, the data disc font checks are skipped\n", dataFonts.string().c_str());
        return;
    }

    // (c) AddFontResource on the data disc path registers the sfnt from the fork.
    for (const char* name : names) {
        if (!fs::exists(dataFonts / (std::string(name) + ".rsrc"), ec)) continue;
        const std::string path = (dataFonts / name).string();
        CHECK(AddFontResource(path.c_str()) == 1);
        CHECK(AddFontResource(path.c_str()) == 1);   // idempotent
    }
    tpw::gdi_text::Style style;
    style.height = -40;
    style.weight = 400;
    style.face = "Big Limbo AOE";
    std::unique_ptr<tpw::gdi_text::Font> limbo = tpw::gdi_text::Font::Create(style);
    CHECK(limbo != nullptr);
    CHECK(limbo->FamilyName() == "Big Limbo AOE");   // the registered face, not the Helvetica fallback
    CHECK(limbo->Ascent() > 0 && limbo->AverageWidth() > 0);
    style.face = "no such font anywhere";
    std::unique_ptr<tpw::gdi_text::Font> fallback = tpw::gdi_text::Font::Create(style);
    CHECK(fallback != nullptr && fallback->FamilyName() == "Helvetica");
    const char sign[] = "Create New Player";
    const double limboWidth = limbo->Advance(sign, 17);
    const double helveticaWidth = fallback->Advance(sign, 17);
    std::printf("gdi: \"%s\" at 40 pixels: %.1f wide in Big Limbo AOE (data disc fork), %.1f in Helvetica\n", sign, limboWidth, helveticaWidth);
    CHECK(limboWidth > 100 && std::fabs(limboWidth - helveticaWidth) > 1);
    // The lookup also finds the face through a CreateFontIndirect font, which draws ink in it.
    InternalHandle* window = GetDC(nullptr);
    tagLOGFONTA logfont;
    std::memset(&logfont, 0, sizeof logfont);
    logfont.lfHeight = -40;
    logfont.lfWidth = 24;
    logfont.lfWeight = 400;
    std::strcpy(logfont.lfFaceName, "Krelesanta AOE");
    InternalHandle* krele = CreateFontIndirect(&logfont);
    InternalHandle* defaultFont = SelectObject(window, krele);
    tagSIZE extent = {0, 0};
    CHECK(GetTextExtentPoint(window, "Haunted", 7, &extent) == 1);
    CHECK(extent.cx > 20 && extent.cy == -40);
    SelectObject(window, defaultFont);
    CHECK(DeleteObject(krele) == 1);
    CHECK(ReleaseDC(nullptr, window) == 1);

    // (d) The Bonus disc's TTF (a data fork) still goes through the URL path. Its BIGLOA face is named
    // "Big Limbo'd Out AOE" (the fork's is "Big Limbod Out AOE"), so the two builds are told apart by name.
    const std::string oracle = (bonusFonts / "BIGLOA__.TTF").string();
    CHECK(AddFontResource(oracle.c_str()) == 1);
    style.face = "Big Limbo'd Out AOE";
    std::unique_ptr<tpw::gdi_text::Font> windows = tpw::gdi_text::Font::Create(style);
    CHECK(windows != nullptr && windows->FamilyName() == "Big Limbo'd Out AOE");
    style.face = "Big Limbod Out AOE";
    std::unique_ptr<tpw::gdi_text::Font> mac = tpw::gdi_text::Font::Create(style);
    CHECK(mac != nullptr && mac->FamilyName() == "Big Limbod Out AOE");
    std::printf("gdi: %d data disc fonts checked against the Bonus disc\n", forks);
    CHECK(tpw::GdiLiveHandles() == 0);
}

#ifdef TPW_PORT_FIX
// The ink of the bytes drawn in Arial at 40 pixels in a font of the character set, into a 512 by 64 grey DIB.
static std::vector<uint8_t> SignInk(const char* text, uint8_t charset) {
    using namespace NS_MacDoze;
    InternalHandle* window = GetDC(nullptr);
    GreyInfo info = MakeGreyInfo(512, 64);
    void* bits = nullptr;
    InternalHandle* dib = CreateDIBSection(window, reinterpret_cast<tagBITMAPINFO*>(&info), 0, &bits, nullptr, 0);
    InternalHandle* dc = CreateCompatibleDC(window);
    InternalHandle* oldBitmap = SelectObject(dc, dib);
    tagLOGFONTA logfont;
    std::memset(&logfont, 0, sizeof logfont);
    logfont.lfHeight = -40;
    logfont.lfWeight = 400;
    logfont.lfCharSet = charset;
    std::strcpy(logfont.lfFaceName, "Arial");
    InternalHandle* font = CreateFontIndirect(&logfont);
    InternalHandle* oldFont = SelectObject(dc, font);
    SetBkColor(dc, 0);
    SetTextColor(dc, 0xffffff);
    TextOut(dc, 8, 8, text, static_cast<int32_t>(std::strlen(text)));
    std::vector<uint8_t> ink(static_cast<const uint8_t*>(bits), static_cast<const uint8_t*>(bits) + 512 * 64);
    SelectObject(dc, oldFont);
    DeleteObject(font);
    SelectObject(dc, oldBitmap);
    DeleteObject(dib);
    DeleteDC(dc);
    ReleaseDC(nullptr, window);
    return ink;
}

// signcyrillic: a translation written in Cyrillic draws its signs in code page 1251 (language_pack.h, gdi_text.h,
// src/game/rides/RideSign.cpp), from made-up language folders and the system's Arial.
static void TestSignCyrillic(const fs::path& scratch) {
    Touch(scratch / "lang" / "Russian" / ".unofficial", "1\nRussian\n");
    Touch(scratch / "lang" / "Unofficial-English" / ".unofficial", "1\nUnofficial-English\n");
    Touch(scratch / "lang" / "French" / "data" / "Language" / "French" / "uitext.str", "made up");
    CHECK(!tpw::UseLanguagePack(scratch, "") && tpw::LanguagePackCodePage() == 0);
    CHECK(tpw::UseLanguagePack(scratch, "Russian", "English") && tpw::LanguagePackCodePage() == 1251);
    CHECK(tpw::UseLanguagePack(scratch, "russian", "American") && tpw::LanguagePackCodePage() == 1251);
    CHECK(tpw::UseLanguagePack(scratch, "Unofficial-English", "English") && tpw::LanguagePackCodePage() == 0);
    CHECK(tpw::UseLanguagePack(scratch, "French") && tpw::LanguagePackCodePage() == 0);
    CHECK(!tpw::UseLanguagePack(scratch, "") && tpw::LanguagePackCodePage() == 0);

    // Er, O and Es (0xd0, 0xce, 0xd1) of code page 1251 draw as Arial's P, O and C in a font of charset 204, and as other
    // letters in any other (Mac Roman's en dash, OE and em dash); ASCII draws the same in both.
    const std::vector<uint8_t> latin = SignInk("POC", 1);
    const std::vector<uint8_t> cyrillic = SignInk("\xD0\xCE\xD1", 204);
    const std::vector<uint8_t> roman = SignInk("\xD0\xCE\xD1", 1);
    int inked = 0;
    for (uint8_t value : latin) inked += value != 0;
    std::printf("gdi: \"POC\" in Arial: %d inked pixels; the code page 1251 bytes in charset 204 %s, in charset 1 %s\n", inked,
                cyrillic == latin ? "the same" : "DIFFERENT", roman == latin ? "the SAME" : "different");
    CHECK(inked > 0);
    CHECK(SignInk("POC", 204) == latin);
    CHECK(roman != latin && roman != cyrillic);
#ifdef __APPLE__
    // The letters' outlines are the Latin ones in the Mac's Arial (the CoreText side; elsewhere the face may be a twin).
    CHECK(cyrillic == latin);
    // A face without the Cyrillic letters (the Mac's Futura) is drawn in Helvetica in charset 204 only.
    tpw::gdi_text::Style style;
    style.face = "Futura";
    style.height = -40;
    std::unique_ptr<tpw::gdi_text::Font> futura = tpw::gdi_text::Font::Create(style);
    style.charset = 204;
    std::unique_ptr<tpw::gdi_text::Font> fallback = tpw::gdi_text::Font::Create(style);
    CHECK(futura != nullptr && futura->FamilyName() == "Futura");
    CHECK(fallback != nullptr && fallback->FamilyName() == "Helvetica");
#else
    CHECK(cyrillic != roman);
#endif
    CHECK(tpw::GdiLiveHandles() == 0);
}
#endif

// ---- The window fitted to the screen (platform/fit.h) ------------------------------------------------------------
// The arithmetic only: the window and the framebuffer need a display, so the launcher's "fit:" log line and a frame dump
// are the proof of those. Every case is a screen the maintainer has, with the usable bounds SDL gives (the menu bar and the dock
// already taken off) and 28 points of title bar.
static void CheckFit(double usableWide, double usableHigh, double density, int gameWide, int gameHigh, int expectWide,
                     int expectHigh, double expectScale) {
    const tpw::fit::WindowFit fit =
        tpw::fit::ComputeWindowFit(usableWide, usableHigh, 0.0, 28.0, density, gameWide, gameHigh);
    CHECK(fit.pointsWide == expectWide);
    CHECK(fit.pointsHigh == expectHigh);
    CHECK(std::fabs(fit.scale - expectScale) < 1e-3);
}

static void TestFitArithmetic() {
    // The window fills the usable height (or width) of the screen with the game's shape, whatever the game's resolution
    // (the maintainer, 2026-10-13); scale is window pixels per game pixel, above 1 when the picture is enlarged.
    // MacBook 1512x982 at 2x, the dock hidden (usable height 945) or showing (a smaller one).
    CheckFit(1512, 945, 2.0, 2048, 1536, 1222, 917, 1222.0 * 2.0 / 2048.0);
    CheckFit(1512, 860, 2.0, 2048, 1536, 1109, 832, 1109.0 * 2.0 / 2048.0);
    // The screens SDL listed on the maintainer's desk on 2026-10-13: the built-in one set to
    // 2056x1329 points (usable 2056x1290) and the LG UltraFine at 3008x1692 (usable 3008x1662), both 2x: the height
    // less the title bar is the window's height, the width follows (space left and right).
    CheckFit(2056, 1290, 2.0, 2048, 1536, 1682, 1262, 1682.0 * 2.0 / 2048.0);
    CheckFit(3008, 1662, 2.0, 2048, 1536, 2178, 1634, 2178.0 * 2.0 / 2048.0);
    // The same screen with a tall dock: 700 less 28 leaves 672 points.
    CheckFit(1512, 700, 2.0, 2048, 1536, 896, 672, 896.0 * 2.0 / 2048.0);
    // The LG UltraFine 5K at its default scaling: 2560x1440 points at 2x.
    CheckFit(2560, 1400, 2.0, 2048, 1536, 1829, 1372, 1829.0 * 2.0 / 2048.0);
    // A 1440x900 screen at 1x: the usable height 875 less the title bar is 847, so the game is scaled down to 0.55.
    CheckFit(1440, 875, 1.0, 2048, 1536, 1129, 847, 1129.0 * 1.0 / 2048.0);
    // A usable height smaller than the game on a 1x screen (1080p); the width follows the height.
    CheckFit(1920, 1055, 1.0, 2048, 1536, 1369, 1027, 1369.0 * 1.0 / 2048.0);
    // A big 1x screen enlarges the game to its height.
    CheckFit(3840, 2100, 1.0, 2048, 1536, 2762, 2072, 2762.0 * 1.0 / 2048.0);
    // Other resolutions: a small game gets the same window (and a larger scale).
    CheckFit(1512, 945, 2.0, 640, 480, 1222, 917, 1222.0 * 2.0 / 640.0);
    CheckFit(1512, 945, 2.0, 1024, 768, 1222, 917, 1222.0 * 2.0 / 1024.0);
    // A 1.5x screen.
    CheckFit(1512, 945, 1.5, 2048, 1536, 1222, 917, 1222.0 * 1.5 / 2048.0);
    CheckFit(1512, 1100, 1.5, 2048, 1536, 1429, 1072, 1429.0 * 1.5 / 2048.0);
    // A usable area with no room at all still answers a window of a point (never zero), and bad input answers nothing.
    CheckFit(20, 20, 2.0, 2048, 1536, 1, 1, 1.0 * 2.0 / 2048.0);
    const tpw::fit::WindowFit none = tpw::fit::ComputeWindowFit(1000, 1000, 0, 0, 2.0, 0, 1536);
    CHECK(none.pointsWide == 0 && none.pointsHigh == 0);
    // A density that is not positive counts as 1.
    const tpw::fit::WindowFit odd = tpw::fit::ComputeWindowFit(5000, 5000, 0, 0, 0.0, 800, 600);
    CHECK(odd.pointsWide == 5000 && odd.pointsHigh == 3750);
    // The frame also takes width (a window with side borders).
    const tpw::fit::WindowFit framed = tpw::fit::ComputeWindowFit(1000, 1000, 40, 28, 1.0, 2048, 1536);
    CHECK(framed.pointsWide <= 960 && framed.pointsHigh <= 972);
    CHECK(framed.pointsWide == 960 && framed.pointsHigh == 720);

    // Whatever the screen: the window fits what is left, keeps the game's shape to within a point, and touches the
    // usable height or width (to within a point of rounding).
    for (int wide = 200; wide <= 3000; wide += 97) {
        for (int high = 150; high <= 2000; high += 89) {
            for (double density : {1.0, 2.0}) {
                const tpw::fit::WindowFit fit = tpw::fit::ComputeWindowFit(wide, high, 0.0, 28.0, density, 2048, 1536);
                CHECK(fit.pointsWide >= 1 && fit.pointsHigh >= 1);
                CHECK(fit.pointsWide <= std::max(wide, 1));
                CHECK(fit.pointsHigh <= std::max(high - 28, 1));
                CHECK(fit.pointsWide >= wide - 2 || fit.pointsHigh >= high - 28 - 2);
                if (fit.pointsWide > 4 && fit.pointsHigh > 4) {
                    CHECK(std::fabs(fit.pointsWide * 1536.0 - fit.pointsHigh * 2048.0) <= 2048.0);
                }
            }
        }
    }

    // The window centred in the usable bounds, the title bar above the content.
    int left = 0, top = 0;
    tpw::fit::CentreInUsable(0, 37, 1512, 945, 1024, 768, 0, 28, left, top);
    CHECK(left == 244);
    CHECK(top == 37 + (945 - 768 - 28) / 2 + 28 + 1);   // 139.5 rounds up
    tpw::fit::CentreInUsable(1512, 0, 2560, 1400, 1024, 768, 0, 28, left, top);
    CHECK(left == 1512 + (2560 - 1024) / 2);
    CHECK(top == (1400 - 768 - 28) / 2 + 28);
}

#ifdef TPW_PORT_FIX
// ---- Format 7, 24-bit RGB (platform/upixels.cpp, unit postcard24) -------------------------------------------
// Postcard::save copies the card (format 9, bytes alpha, red, green, blue) into a format 7 buffer of its own and hands its
// rows to the JPEG writer: the copy has a buffer, and its bytes are red, green, blue. Read back, the alpha is the default.
static void TestUPixels24RGB() {
    using namespace SamsUtilities;
    uint8_t card[] = {0xff, 0xfb, 0xf8, 0xc6, 0x80, 0x10, 0x20, 0x30};   // the card's back, then a half-transparent pixel
    UPixels source(kPixels32ARGB, card, 2, 1, -1, nullptr);
    UPixels rgb(kPixels24RGB, 2, 1, nullptr);
    const auto* bytes = static_cast<const uint8_t*>(rgb.GetData());
    CHECK(bytes != nullptr);
    if (bytes == nullptr) return;
    rgb.Convert(source, false);
    const uint8_t expected[] = {0xfb, 0xf8, 0xc6, 0x10, 0x20, 0x30};
    CHECK(std::memcmp(bytes, expected, sizeof expected) == 0);
    UPixels back(kPixels32ARGB, 2, 1, nullptr);
    back.Convert(rgb, false);
    const uint8_t opaque[] = {0xff, 0xfb, 0xf8, 0xc6, 0xff, 0x10, 0x20, 0x30};
    CHECK(std::memcmp(back.GetData(), opaque, sizeof opaque) == 0);
}

// ---- The widescreen screen (include/UI_Base.h) -----------------------------------------------------------------------
// The arithmetic the game runs: the preset's height at the launcher's aspect, the 4:3 box the 2D art keeps, the unit
// space's width and the anchoring of the 2048-unit layout in it. The frames of a 16:9 run are the proof of the rest.
static void TestWideScreen() {
    // The preset's height is kept and the width rounded to an even number of pixels.
    CHECK(UI_WideScreenWidth(1536, 16.0f / 9.0f) == 2730);   // 2730.67: the nearest even width
    CHECK(UI_WideScreenWidth(1536, 16.0f / 10.0f) == 2458);   // 2457.6
    CHECK(UI_WideScreenWidth(1536, 4.0f / 3.0f) == 2048);
    CHECK(UI_WideScreenWidth(768, 16.0f / 9.0f) == 1366);
    CHECK(UI_WideScreenWidth(480, 16.0f / 9.0f) == 854);
    CHECK(UI_WideScreenWidth(1536, 21.0f / 9.0f) == 3584);
    for (int high = 240; high <= 2160; high += 2) {
        for (float aspect : {16.0f / 9.0f, 16.0f / 10.0f, 21.0f / 9.0f}) {
            const int wide = UI_WideScreenWidth(high, aspect);
            CHECK(wide % 2 == 0);
            CHECK(std::fabs(wide - high * aspect) <= 1.0f + 1e-3f);
        }
    }
    // The larger presets keep the width of their 16:9 size and take the height (src/game/TPConfig.cpp).
    CHECK(UI_WideScreenHeight(2560, 16.0f / 9.0f) == 1440);
    CHECK(UI_WideScreenHeight(3200, 16.0f / 9.0f) == 1800);
    CHECK(UI_WideScreenHeight(3840, 16.0f / 9.0f) == 2160);
    CHECK(UI_WideScreenHeight(2560, 16.0f / 10.0f) == 1600);
    CHECK(UI_WideScreenHeight(3200, 16.0f / 10.0f) == 2000);
    CHECK(UI_WideScreenHeight(3840, 16.0f / 10.0f) == 2400);
    for (int wide = 320; wide <= 4096; wide += 2) {
        for (float aspect : {16.0f / 9.0f, 16.0f / 10.0f, 21.0f / 9.0f}) {
            const int high = UI_WideScreenHeight(wide, aspect);
            CHECK(high % 2 == 0);
            CHECK(std::fabs(high - wide / aspect) <= 1.0f + 1e-3f);
        }
    }
    // Every preset's size, as the game sets it and the launcher's fallback measures it.
    {
        const int32_t sizes[3][10][2] = {
            {{512, 384}, {640, 480}, {800, 600}, {1024, 768}, {1280, 1024}, {1600, 1200}, {2048, 1536}, {2560, 1920},
             {3200, 2400}, {4096, 3072}},
            {{682, 384}, {854, 480}, {1066, 600}, {1366, 768}, {1820, 1024}, {2134, 1200}, {2730, 1536}, {2560, 1440},
             {3200, 1800}, {3840, 2160}},
            {{614, 384}, {768, 480}, {960, 600}, {1228, 768}, {1638, 1024}, {1920, 1200}, {2458, 1536}, {2560, 1600},
             {3200, 2000}, {3840, 2400}}};
        const float aspects[3] = {0.0f, 16.0f / 9.0f, 16.0f / 10.0f};
        for (int a = 0; a < 3; ++a) {
            for (int preset = 1; preset <= 10; ++preset) {
                int32_t wide = 0;
                int32_t high = 0;
                UI_PresetSize(preset, aspects[a], wide, high);
                CHECK(wide == sizes[a][preset - 1][0]);
                CHECK(high == sizes[a][preset - 1][1]);
            }
        }
    }
    // The largest one at 16:9: the unit space is 2730 units across, as at 2730 x 1536, and the 4:3 box is 2880 pixels.
    CHECK(UI_UnitWidthFor(3840, 2160) == 2730);
    CHECK(UI_PillarboxLeft(3840, 2160) == 480);
    CHECK(UI_UnitWidthFor(4096, 3072) == 0x800);

    // The 4:3 box in the middle of the screen: the pillarbox of the splash, the loading screens and the films.
    CHECK(UI_PillarboxWidth(1536) == 2048);
    CHECK(UI_PillarboxLeft(2730, 1536) == 341);
    CHECK(UI_PillarboxLeft(2458, 1536) == 205);
    CHECK(UI_PillarboxLeft(1366, 768) == 171);
    CHECK(UI_PillarboxLeft(2048, 1536) == 0);   // 4:3: no bars
    CHECK(UI_PillarboxLeft(1280, 1024) == 0);   // 5:4 (narrower): no bars either
    // The box and its two bars cover the screen, the bars to within a pixel of each other.
    for (int high = 240; high <= 2160; high += 6) {
        const int wide = UI_WideScreenWidth(high, 16.0f / 9.0f);
        const int left = UI_PillarboxLeft(wide, high);
        const int right = wide - left - UI_PillarboxWidth(high);
        CHECK(left >= 0 && right >= left && right - left <= 1);
    }

    // The unit space: 2048 units span the 4:3 box, so a unit is as wide as it is high (1536 units span the height).
    CHECK(UI_UnitWidthFor(2048, 1536) == 0x800);
    CHECK(UI_UnitWidthFor(1280, 1024) == 0x800);
    CHECK(UI_UnitWidthFor(2730, 1536) == 2730);
    CHECK(UI_UnitWidthFor(2458, 1536) == 2458);
    CHECK(UI_UnitWidthFor(1366, 768) == 2732);
    CHECK(UI_UnitWidthFor(0, 0) == 0x800);
    // The mouse: the game maps a pixel to units by (px << 11) / the 4:3 box's width, so the first pixel is unit 0 and
    // the last one lands inside the unit space, never past it; the middle pixel is the middle unit.
    for (int high : {480, 600, 768, 1024, 1200, 1536, 1440, 1800, 2160, 2400}) {
        for (float aspect : {16.0f / 9.0f, 16.0f / 10.0f}) {
            const int wide = UI_WideScreenWidth(high, aspect);
            const int box = UI_PillarboxWidth(high);
            const int units = UI_UnitWidthFor(wide, high);
            CHECK(((wide - 1) << 11) / box < units);
            CHECK(((wide - 1) << 11) / box >= units - (0x800 / box) - 2);
            CHECK(std::abs(((wide / 2) << 11) / box - units / 2) <= 2);
        }
    }

    // The anchoring: nothing moves on a 4:3 screen.
    CHECK(UI_WideAnchor(0, 0x7ff, 0x800) == 0);
    CHECK(UI_WideAnchor(1700, 0x7ff, 0x800) == 0);
    // At 16:9 (2730 units, 682 more): a full-width window goes to the middle (341 each side), the money and the
    // control panel (left third) stay left, the advisor and the lobby's bars (right third) go to the right edge, a
    // dialog in the middle goes to the middle.
    CHECK(UI_WideAnchor(0, 0x7ff, 2730) == 341);
    CHECK(UI_WideAnchor(-10, 0x800, 2730) == 341);
    CHECK(UI_WideAnchor(0, 300, 2730) == 0);
    CHECK(UI_WideAnchor(20, 650, 2730) == 0);
    CHECK(UI_WideAnchor(1700, 0x7ff, 2730) == 682);
    CHECK(UI_WideAnchor(1050, 2040, 2730) == 682);
    CHECK(UI_WideAnchor(600, 1400, 2730) == 341);
    // The thirds' edges: a centre at exactly 682 or 1365 is in the middle third.
    CHECK(UI_WideAnchor(682, 682, 2730) == 341);
    CHECK(UI_WideAnchor(681, 681, 2730) == 0);
    CHECK(UI_WideAnchor(1365, 1365, 2730) == 341);
    CHECK(UI_WideAnchor(1366, 1366, 2730) == 682);
    // A right-anchored window keeps its distance from the right edge; a left one from the left edge.
    CHECK(0x7ff - 1700 == (2730 - 1) - (1700 + UI_WideAnchor(1700, 0x7ff, 2730)));
    // 16:10 (2458 units, 410 more).
    CHECK(UI_WideAnchor(0, 0x7ff, 2458) == 205);
    CHECK(UI_WideAnchor(1700, 0x7ff, 2458) == 410);
    // The online panel's root keeps to the left edge at any width; any other window takes UI_WideAnchor, and at 4:3
    // nothing moves.
    CHECK(UI_PanelAnchor(kUIOnlinePanelId, 0, 0x800, 0x800) == 0);
    CHECK(UI_PanelAnchor(kUIOnlinePanelId, 0, 0x800, 2458) == 0);
    CHECK(UI_PanelAnchor(kUIOnlinePanelId, 0, 0x800, 2730) == 0);
    CHECK(UI_PanelAnchor(kUIOnlinePanelId, 0, 0x800, 3584) == 0);
    CHECK(UI_PanelAnchor(0x7a12, 0, 0x800, 2730) == 341);
    CHECK(UI_PanelAnchor(0x1788, 0, 0x800, 2730) == UI_WideAnchor(0, 0x800, 2730));
    CHECK(UI_PanelAnchor(0x1788, 0, 0x800, 0x800) == 0);
    CHECK(UI_PanelAnchor(0, 1700, 0x7ff, 2730) == 682);

    // The window of a 16:9 game on a 16:9 screen has no bars: the box fills it to the pixel.
    for (int wide : {1920, 2560, 3840}) {
        const int high = wide * 9 / 16;
        const tpw::fit::PixelBox pixels = tpw::fit::RoundBox(tpw::fit::Letterbox(wide, high, 2730, 1536));
        CHECK(pixels.left == 0 && pixels.top == 0 && pixels.right == wide && pixels.bottom == high);
    }
    // The MacBook (2056 x 1290 usable points at 2x): the 16:9 game fills its width, as the launcher logged on 2026-10-20
    // ("fit: game 2730x1536 in a 2056x1156-point window").
    CheckFit(2056, 1290, 2.0, 2730, 1536, 2056, 1156, 2056.0 * 2.0 / 2730.0);
    CheckFit(2056, 1290, 2.0, 2458, 1536, 2019, 1262, 2019.0 * 2.0 / 2458.0);   // 16:10 fills the height
}

// ---- The widescreen picks (include/UI_Base.h, unit v5L51) ------------------------------------------------------------
// The 3D view (CMatrix::Projection and Matrix_Init's x scale of height over width) puts a point x / z across at pixel
// (1 + 2 (H / W) x / (z tan(fov / 2))) W / 2: it keeps the height's angle and widens. The pointer's ray
// (CalculatePointerWorldPosn) leaves the camera at x / z = 0.8 tan(0.885 fov / 2) (2 px / W - 1), its corners' 4:3
// reach, times UI_PickAcrossScale on a wider screen. Here the two are compared across the screen: the ray must point at
// the pixel under the pointer. The frames of 16:9 and 4:3 runs are the proof of the rest.
static double PickAcrossPixel(int32_t wide, int32_t high, double px, bool scaled) {
    const double fov = 1.5707963705062866;   // gCameraFov: InitCamera's 90 degrees
    const float centreX = static_cast<float>(static_cast<uint32_t>(wide)) * 0.5f;   // gViewCentreX (src/game/TPConfig.cpp)
    const float centreY = static_cast<float>(static_cast<uint32_t>(high)) * 0.5f;
    const double k = scaled ? UI_PickAcrossScale(centreX, centreY) : 1.0;
    const double sx = px / (2.0 * centreX);
    const double across = 0.8 * std::tan(fov * 0.5 * 0.885) * k * (2.0 * sx - 1.0);   // x / z of the ray
    return (1.0 + 2.0 * (static_cast<double>(high) / wide) * across / std::tan(fov * 0.5)) * wide * 0.5;
}

static void TestWidePick() {
    // 1 on a 4:3 view, so the original's ray is kept there; 4/3 at 16:9, 6/5 at 16:10.
    CHECK(UI_PickAcrossScale(2048.0f, 1536.0f) == 1.0f);
    CHECK(UI_PickAcrossScale(320.0f, 240.0f) == 1.0f);
    CHECK(std::fabs(UI_PickAcrossScale(1920.0f, 1080.0f) - 4.0f / 3.0f) < 1e-6f);
    CHECK(std::fabs(UI_PickAcrossScale(1280.0f, 800.0f) - 1.2f) < 1e-6f);
    const int32_t sizes[][2] = {{4096, 3072}, {1024, 768}, {3840, 2160}, {2730, 1536}, {1366, 768}, {2560, 1600}, {3840, 2400}};
    for (const auto& size : sizes) {
        const int32_t wide = size[0];
        const int32_t high = size[1];
        for (int32_t step = 0; step <= 64; ++step) {
            const double px = (wide - 1) * step / 64.0;
            // The ray hits the pixel under the pointer to within a thousandth of the screen: the Mac's own reach on its
            // 4:3 screen, where 0.8 tan(0.885 x 45 degrees) is 0.6671 for the 2/3 the view spans (1.4 pixels at 4096).
            CHECK(std::fabs(PickAcrossPixel(wide, high, px, true) - px) < wide * 0.001);
        }
        if (wide * 3 > high * 4) {
            // Without the scale the ray at the screen's edge points an eighth of the screen in from it at 16:9 (the bug).
            CHECK(std::fabs(PickAcrossPixel(wide, high, 0.0, false)) > wide * 0.08);
        }
    }

    // The hot sprite test's pointer x: the Mac's x / 1024 - 1, to the bit, on a 4:3 screen.
    for (int32_t x = -32768; x <= 32767; ++x) {
        const float mac = static_cast<float>(static_cast<int16_t>(x)) * 0.0009765625f - 1.0f;
        const float port = UI_UnitToViewX(static_cast<int16_t>(x), 0x800);
        CHECK(std::memcmp(&mac, &port, 4) == 0);
    }
    // On a wider screen -1 at the left edge, 0 in the middle and 1 at the right, as the projected view has it: the
    // pointer's units (Will_HandleCameraMessages: units x 4:3 box width / 2048 pixels) at the view's -1..1 to within 0.001.
    for (const auto& size : sizes) {
        const int32_t wide = size[0];
        const int32_t high = size[1];
        const int16_t units = UI_UnitWidthFor(wide, high);
        const int32_t box = wide * 3 > high * 4 ? UI_PillarboxWidth(high) : wide;
        for (int32_t x = 0; x < units; x += 7) {
            const double pixel = static_cast<double>(x * box / 2048);
            CHECK(std::fabs(UI_UnitToViewX(static_cast<int16_t>(x), units) - (2.0 * pixel / wide - 1.0)) < 0.002);
        }
    }
}
#endif

#ifdef TPW_PORT_FIX
// ---- The fonts' scale (include/TbIRLE4bitFont.h) ---------------------------------------------------------------------
// The line heights and advances scale with the UI (a byte still holds the line height) and DrawChar's glyphs are resampled
// to match. The frames of a 3840 x 2160 run are the proof of the rest.
static uint8_t NybbleAt(const uint8_t* pixels, int32_t width, int32_t x, int32_t y) {
    const uint32_t i = static_cast<uint32_t>(y * width + x);
    return (i & 1) != 0 ? pixels[i >> 1] & 0xf : pixels[i >> 1] >> 4;
}

static void TestFontScale() {
    std::vector<uint8_t> out;
    // Scale 1 (a UI no larger than 1024 x 768's): every font as it is.
    gTbFontScale = 1.0f;
    CHECK(TbFontScaleFor(13) == 1.0f && TbFontScaled(13, TbFontScaleFor(13)) == 13);
    {
        const uint8_t glyph[2] = {0xff, 0xff};
        const uint8_t* pixels = glyph;
        uint16_t width = 2, height = 2;
        int32_t x = 1, y = -3;
        TbFontScaleGlyph(13, pixels, width, height, x, y, out);
        CHECK(pixels == glyph && width == 2 && height == 2 && x == 1 && y == -3);
    }
    // 3840 x 2160 at 16:9: the 2880 x 2160 box, 2.8125 times 1024 x 768.
    gTbFontScale = 2.8125f;
    CHECK(TbFontScaleFor(13) == 2.8125f);
    CHECK(TbFontScaled(13, TbFontScaleFor(13)) == 37);   // GAME9's line, 36.6
    CHECK(TbFontScaled(51, TbFontScaleFor(13)) == 143);  // CASHBIG's widest advance
    CHECK(TbFontScaleFor(0) == 1.0f);
    // The scaled line height always fits its byte: CASHBIG (88) stops at 255 at 4096 x 3072's scale of 4.
    for (float scale : {1.25f, 2.0f, 2.8125f, 4.0f, 8.0f}) {
        gTbFontScale = scale;
        for (uint32_t line = 1; line <= 255; ++line) CHECK(TbFontScaled(line, TbFontScaleFor(line)) <= 255);
    }
    gTbFontScale = 4.0f;
    CHECK(TbFontScaled(88, TbFontScaleFor(88)) == 255);
    CHECK(TbFontScaled(55, TbFontScaleFor(55)) == 220);   // MENUBIG keeps the whole scale
    // A solid 4 x 4 one-colour glyph at scale 2: 8 x 8, solid inside, the edges a step lighter, the offsets doubled.
    gTbFontScale = 2.0f;
    {
        const uint8_t glyph[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
        const uint8_t* pixels = glyph;
        uint16_t width = 4, height = 4;
        int32_t x = 1, y = -3;
        TbFontScaleGlyph(13, pixels, width, height, x, y, out);
        CHECK(pixels == out.data() && width == 8 && height == 8 && x == 2 && y == -6);
        for (int32_t row = 1; row < 7; ++row)
            for (int32_t column = 1; column < 7; ++column) CHECK(NybbleAt(pixels, 8, column, row) == 0xf);
        CHECK(NybbleAt(pixels, 8, 0, 3) > 8 && NybbleAt(pixels, 8, 0, 3) < 0xf);
        CHECK(NybbleAt(pixels, 8, 0, 0) > 0 && NybbleAt(pixels, 8, 0, 0) < NybbleAt(pixels, 8, 0, 3));
    }
    // An empty glyph stays empty; a lone antialiased grey pixel stays a soft dot no darker than it was.
    {
        const uint8_t glyph[2] = {0x00, 0x00};
        const uint8_t* pixels = glyph;
        uint16_t width = 2, height = 2;
        int32_t x = 0, y = 0;
        TbFontScaleGlyph(13, pixels, width, height, x, y, out);
        CHECK(width == 4 && height == 4);
        for (int32_t i = 0; i < 16; ++i) CHECK(NybbleAt(pixels, 4, i % 4, i / 4) == 0);
        const uint8_t grey[2] = {0x80, 0x00};
        pixels = grey;
        width = 2, height = 2;
        TbFontScaleGlyph(13, pixels, width, height, x, y, out);
        uint8_t darkest = 0;
        for (int32_t i = 0; i < 16; ++i) darkest = std::max(darkest, NybbleAt(pixels, 4, i % 4, i / 4));
        CHECK(darkest > 0 && darkest <= 8);
    }
    // The writers take the glyph's width as a byte: a wide glyph is scaled no wider than 255.
    gTbFontScale = 8.0f;
    {
        std::vector<uint8_t> wide(50 * 2 / 2, 0xff);
        const uint8_t* pixels = wide.data();
        uint16_t width = 50, height = 2;
        int32_t x = 0, y = 0;
        TbFontScaleGlyph(13, pixels, width, height, x, y, out);
        CHECK(width <= 255 && width >= 254 && out.size() == static_cast<size_t>((width * height + 1) / 2));
    }
    gTbFontScale = 1.0f;
}
#endif

static void TestFitLetterbox() {
    // A window of the game's own shape: the box is the whole window.
    tpw::fit::Rect box = tpw::fit::Letterbox(1024, 768, 2048, 1536);
    CHECK(box.left == 0.0 && box.top == 0.0 && box.width == 1024.0 && box.height == 768.0);
    // Wider than the game: bars left and right (the height decides). 1600 - 1024 = 576, 288 each.
    box = tpw::fit::Letterbox(1600, 768, 2048, 1536);
    CHECK(box.left == 288.0 && box.top == 0.0 && box.width == 1024.0 && box.height == 768.0);
    // Taller than the game: bars above and below.
    box = tpw::fit::Letterbox(1024, 1000, 2048, 1536);
    CHECK(box.left == 0.0 && box.top == 116.0 && box.width == 1024.0 && box.height == 768.0);
    // Smaller than the game: scaled down, centred.
    box = tpw::fit::Letterbox(896, 800, 2048, 1536);
    CHECK(box.width == 896.0 && box.height == 672.0 && box.left == 0.0 && box.top == 64.0);
    // Nothing to show in: an empty box.
    box = tpw::fit::Letterbox(0, 100, 2048, 1536);
    CHECK(box.width == 0.0 && box.height == 0.0);
    box = tpw::fit::Letterbox(100, 100, 0, 0);
    CHECK(box.width == 0.0 && box.height == 0.0);
    // The pixels of a box that is not a whole number: edges rounded, so neighbours neither overlap nor leave a gap.
    const tpw::fit::PixelBox pixels = tpw::fit::RoundBox({10.4, 20.6, 100.5, 50.2});
    CHECK(pixels.left == 10 && pixels.top == 21 && pixels.right == 111 && pixels.bottom == 71);
}

// fullscreengrab on a real SDL window (the dummy video driver, no screen needed): going full screen and back, the grab
// platform/gamework.cpp asks for at SDL's full-screen events (fit::ConfinePointer) is the one SDL keeps.
static void TestFullScreenGrab() {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("platform tests: no dummy video driver (%s), the full-screen grab is not checked on a window\n", SDL_GetError());
        return;
    }
    SDL_Window* window = SDL_CreateWindow("grab", 640, 480, 0);
    CHECK(window != nullptr);
    if (window != nullptr) {
        const auto keep = [window] {
            const bool full = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
            SDL_SetWindowMouseGrab(window, tpw::fit::ConfinePointer(full, false));
            return full;
        };
        CHECK(!keep());
        CHECK((SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_GRABBED) == 0);   // a window: the pointer is free
        CHECK(SDL_SetWindowFullscreen(window, true));
        SDL_SyncWindow(window);
        CHECK(keep());
        CHECK((SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_GRABBED) != 0);   // full screen: kept inside
        CHECK(SDL_SetWindowFullscreen(window, false));
        SDL_SyncWindow(window);
        CHECK(!keep());
        CHECK((SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_GRABBED) == 0);   // back in a window: let go
        SDL_DestroyWindow(window);
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}

// The game's full-screen box is a real full-screen window only through the fit and never with --background; the
// window is then the whole screen and the game's picture is letterboxed into it.
static void TestFitFullScreen() {
    CHECK(tpw::fit::RealFullScreen(true, true, false));
    CHECK(!tpw::fit::RealFullScreen(false, true, false));   // --windowed: the document window
    CHECK(!tpw::fit::RealFullScreen(true, true, true));     // --background: the fitted window behind the others
    CHECK(!tpw::fit::RealFullScreen(true, false, false));   // --no-fit: the window is the game's size
    // fullscreengrab: the pointer is kept inside the window only while it is full screen (BMCTV: with three screens it
    // went off the full-screen game onto the next one), never in a window, never with --background.
    CHECK(tpw::fit::ConfinePointer(true, false));
    CHECK(!tpw::fit::ConfinePointer(false, false));
    CHECK(!tpw::fit::ConfinePointer(true, true));
    CHECK(!tpw::fit::ConfinePointer(false, true));
    // The window out of full screen has the system's frame (title bar, buttons, draggable, resizable): a document window
    // always; the full-screen box exactly when a real full-screen window follows, so the frame is there when full
    // screen is left. The box stays frameless with --background and --no-fit, as before.
    CHECK(tpw::fit::WindowBordered(false, true, false));    // --windowed
    CHECK(tpw::fit::WindowBordered(false, false, false));   // --windowed --no-fit
    CHECK(tpw::fit::WindowBordered(false, true, true));     // --windowed --background
    CHECK(tpw::fit::WindowBordered(true, true, false));     // the full-screen box, a real full-screen window
    CHECK(!tpw::fit::WindowBordered(true, true, true));     // --background: the frameless fitted window behind the others
    CHECK(!tpw::fit::WindowBordered(true, false, false));   // --no-fit: the frameless window of the game's size
    CHECK(!tpw::fit::WindowBordered(true, false, true));
    for (bool box : {false, true}) {
        for (bool fitted : {false, true}) {
            for (bool background : {false, true}) {
                CHECK(tpw::fit::WindowBordered(box, fitted, background) == (!box || tpw::fit::RealFullScreen(box, fitted, background)));
            }
        }
    }
    // The title bar's allowance in the fit before the window can be asked: a title bar's worth for a framed window,
    // nothing for a frameless one, so the framed full-screen box fits the usable screen under its title bar.
    CHECK(tpw::fit::TitleBarGuess(true) == 32.0);
    CHECK(tpw::fit::TitleBarGuess(false) == 0.0);
    const tpw::fit::WindowFit framedBox = tpw::fit::ComputeWindowFit(1512, 945, 0.0, tpw::fit::TitleBarGuess(true), 2.0, 2048, 1536);
    const tpw::fit::WindowFit bareBox = tpw::fit::ComputeWindowFit(1512, 945, 0.0, tpw::fit::TitleBarGuess(false), 2.0, 2048, 1536);
    CHECK(framedBox.pointsHigh == 913 && framedBox.pointsWide == 1217);   // 945 less 32, the width to the game's shape
    CHECK(bareBox.pointsHigh == 945 && bareBox.pointsWide == 1260);
    CHECK(framedBox.pointsHigh + 32 <= 945 && bareBox.pointsHigh <= 945);
    // Alt+Enter toggles full screen on Windows and Linux: Enter with Alt alone, a first press. Never on a Mac.
    CHECK(tpw::fit::FullScreenToggleKey(false, true, true, false, false));
    CHECK(!tpw::fit::FullScreenToggleKey(true, true, true, false, false));    // a Mac: Option+Return is the game's
    CHECK(!tpw::fit::FullScreenToggleKey(false, false, true, false, false));  // Alt with another key
    CHECK(!tpw::fit::FullScreenToggleKey(false, true, false, false, false));  // Enter alone is the game's
    CHECK(!tpw::fit::FullScreenToggleKey(false, true, true, true, false));    // Ctrl+Alt+Enter, Shift+Alt+Enter: not it
    CHECK(!tpw::fit::FullScreenToggleKey(false, true, true, false, true));    // a held key's repeat does not toggle again
    // Cmd+Ctrl+F is the game's own only on a Mac with full screen Spaces off (Fill Around Camera): F with Cmd and Ctrl alone.
    CHECK(tpw::fit::MacFullScreenKey(true, true, true, true, false, false));
    CHECK(!tpw::fit::MacFullScreenKey(true, false, true, true, false, false));   // Spaces on: the system's menu does it
    CHECK(!tpw::fit::MacFullScreenKey(false, true, true, true, false, false));   // Windows and Linux: Alt+Enter
    CHECK(!tpw::fit::MacFullScreenKey(true, true, false, true, false, false));   // Cmd+Ctrl with another key
    CHECK(!tpw::fit::MacFullScreenKey(true, true, true, false, false, false));   // F, Cmd+F or Ctrl+F: the game's
    CHECK(!tpw::fit::MacFullScreenKey(true, true, true, true, true, false));     // Shift or Option as well: not it
    CHECK(!tpw::fit::MacFullScreenKey(true, true, true, true, false, true));     // a held key's repeat does not toggle again
    // It acts only through the fit and never with --background; --windowed's document window toggles too.
    CHECK(tpw::fit::CanToggleFullScreen(true, false));
    CHECK(!tpw::fit::CanToggleFullScreen(false, false));
    CHECK(!tpw::fit::CanToggleFullScreen(true, true));
    // A 16:10 screen (1440 x 900 points) holding a 16:9 game: bars above and below (45 each), none at the sides.
    tpw::fit::Rect box = tpw::fit::Letterbox(1440, 900, 3840, 2160);
    CHECK(box.left == 0.0 && box.width == 1440.0 && box.height == 810.0 && box.top == 45.0);
    // The same screen at 4:3: bars at the sides only (120 each).
    box = tpw::fit::Letterbox(1440, 900, 2048, 1536);
    CHECK(box.top == 0.0 && box.height == 900.0 && box.width == 1200.0 && box.left == 120.0);
    // A 16:9 screen holding a 16:9 game: no bars at all.
    box = tpw::fit::Letterbox(1920, 1080, 3840, 2160);
    CHECK(box.left == 0.0 && box.top == 0.0 && box.width == 1920.0 && box.height == 1080.0);
}

// A lock of the back buffer holds the game's picture (the F8 screenshot, tb_capture.cpp, saves what it reads there): the
// RGBA rows from the bottom come out from the top, as 0xAARRGGBB at 32 bits and 565 at 16; other surfaces keep their own
// pixels, and with nothing to read the back buffer is left as it was.
static int gPictureReads = 0;
static bool gPictureThere = true;
static bool FakePicture(uint8_t* rgba, int wide, int high) {
    ++gPictureReads;
    if (!gPictureThere) return false;
    for (int y = 0; y < high; ++y) {
        for (int x = 0; x < wide; ++x) {
            uint8_t* p = &rgba[(static_cast<size_t>(y) * wide + x) * 4];
            p[0] = static_cast<uint8_t>(0x10 + x);   // red: the column
            p[1] = static_cast<uint8_t>(0x80 + y);   // green: the row, 0 at the bottom
            p[2] = 0xf8;
            p[3] = 0;
        }
    }
    return true;
}

static void TestBackBufferPicture() {
    tpw::SetPictureReader(FakePicture);
    IDirectDraw* ddraw = nullptr;
    CHECK(DirectDrawCreate(nullptr, &ddraw, nullptr) == 0 && ddraw != nullptr);
    IDirectDraw4* ddraw4 = nullptr;
    CHECK(ddraw->QueryInterface(IID_IDirectDraw4, reinterpret_cast<void**>(&ddraw4)) == 0 && ddraw4 != nullptr);

    // Full screen at 32 bits: the flipping chain's back buffer (tb_ddraw.cpp: primary with one back buffer).
    ddraw->SetDisplayMode(3, 2, 32, 0, 0);
    DDSURFACEDESC2 desc{};
    desc.dwSize = sizeof desc;
    desc.dwFlags = 0x21;   // caps, back buffer count
    desc.ddsCaps.dwCaps = 0x4218;
    desc.dwBackBufferCount = 1;
    IDirectDrawSurface4* primary = nullptr;
    CHECK(ddraw4->CreateSurface(&desc, &primary, nullptr) == 0 && primary != nullptr);
    DDSCAPS2 caps{};
    caps.dwCaps = 4;
    IDirectDrawSurface4* back = nullptr;
    CHECK(primary->GetAttachedSurface(&caps, &back) == 0 && back != nullptr);
    DDSURFACEDESC2 locked{};
    CHECK(back->Lock(nullptr, &locked, 1, nullptr) == 0 && locked.lpSurface != nullptr);
    CHECK(locked.dwWidth == 3 && locked.dwHeight == 2 && locked.lPitch == 12);
    uint32_t pixel = 0;
    std::memcpy(&pixel, locked.lpSurface, 4);
    CHECK(pixel == 0xff1081f8u);   // the top row is the reader's last
    std::memcpy(&pixel, static_cast<uint8_t*>(locked.lpSurface) + 12 + 8, 4);
    CHECK(pixel == 0xff1280f8u);   // bottom right
    back->Unlock(nullptr);

    // Nothing to read: the back buffer keeps what it held.
    gPictureThere = false;
    CHECK(back->Lock(nullptr, &locked, 1, nullptr) == 0);
    std::memcpy(&pixel, locked.lpSurface, 4);
    CHECK(pixel == 0xff1081f8u);
    back->Unlock(nullptr);
    gPictureThere = true;

    // An ordinary offscreen surface (caps 0x40) is not the picture: its lock reads nothing.
    gPictureReads = 0;
    std::memset(&desc, 0, sizeof desc);
    desc.dwSize = sizeof desc;
    desc.dwFlags = 7;   // caps, height, width
    desc.dwWidth = 3;
    desc.dwHeight = 2;
    desc.ddsCaps.dwCaps = 0x40;
    IDirectDrawSurface4* plain = nullptr;
    CHECK(ddraw4->CreateSurface(&desc, &plain, nullptr) == 0 && plain != nullptr);
    CHECK(plain->Lock(nullptr, &locked, 1, nullptr) == 0);
    std::memcpy(&pixel, locked.lpSurface, 4);
    CHECK(pixel == 0 && gPictureReads == 0);
    plain->Unlock(nullptr);

    // Windowed at 16 bits: the engine's offscreen 3D surface (caps 0x6040), 565.
    ddraw->SetDisplayMode(3, 2, 16, 0, 0);
    desc.ddsCaps.dwCaps = 0x6040;
    IDirectDrawSurface4* windowed = nullptr;
    CHECK(ddraw4->CreateSurface(&desc, &windowed, nullptr) == 0 && windowed != nullptr);
    CHECK(windowed->Lock(nullptr, &locked, 1, nullptr) == 0 && locked.lPitch == 6);
    uint16_t pixel16 = 0;
    std::memcpy(&pixel16, locked.lpSurface, 2);
    CHECK(pixel16 == ((0x10 >> 3) << 11 | (0x81 >> 2) << 5 | (0xf8 >> 3)));
    CHECK(gPictureReads == 1);
    windowed->Unlock(nullptr);

    ddraw->SetDisplayMode(640, 480, 32, 0, 0);
    windowed->Release();
    plain->Release();
    back->Release();
    primary->Release();
    ddraw4->Release();
    ddraw->Release();
    tpw::SetPictureReader(nullptr);
}

static void TestFitMouse() {
    const int gameWide = 2048, gameHigh = 1536;
    double gx = 0, gy = 0;
    // Window and game of one shape and a scale of 1/2: x2.
    tpw::fit::Rect box = tpw::fit::Letterbox(1024, 768, gameWide, gameHigh);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 512.0, 384.0, gx, gy);
    CHECK(gx == 1024.0 && gy == 768.0);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 0.0, 0.0, gx, gy);
    CHECK(gx == 0.0 && gy == 0.0);
    // Bars left and right: a click in the left bar is left of the game, in the right bar right of it; both clamp.
    box = tpw::fit::Letterbox(1600, 768, gameWide, gameHigh);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 100.0, 384.0, gx, gy);
    CHECK(gx < 0.0 && gy == 768.0);
    CHECK(tpw::fit::ClampToGame(gx, gameWide) == 0.0);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 1500.0, 384.0, gx, gy);
    CHECK(gx > gameWide);
    CHECK(tpw::fit::ClampToGame(gx, gameWide) == gameWide - 1);
    // The box's own edges: its left edge is game pixel 0, its right edge is the width (clamped to the last pixel).
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 288.0, 0.0, gx, gy);
    CHECK(gx == 0.0 && gy == 0.0);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 288.0 + 1024.0, 768.0, gx, gy);
    CHECK(gx == gameWide && gy == gameHigh);
    CHECK(static_cast<int>(tpw::fit::ClampToGame(gx, gameWide)) == gameWide - 1);
    CHECK(static_cast<int>(tpw::fit::ClampToGame(gy, gameHigh)) == gameHigh - 1);
    // Bars above and below.
    box = tpw::fit::Letterbox(1024, 1000, gameWide, gameHigh);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 512.0, 10.0, gx, gy);
    CHECK(gy < 0.0);
    CHECK(tpw::fit::ClampToGame(gy, gameHigh) == 0.0);
    tpw::fit::WindowToGame(box, gameWide, gameHigh, 512.0, 990.0, gx, gy);
    CHECK(gy > gameHigh);
    // The clamp: negative, NaN and infinite values, and a degenerate size.
    CHECK(tpw::fit::ClampToGame(-5.0, 100) == 0.0);
    CHECK(tpw::fit::ClampToGame(std::nan(""), 100) == 0.0);
    CHECK(tpw::fit::ClampToGame(1e30, 100) == 99.0);
    CHECK(tpw::fit::ClampToGame(-1e30, 100) == 0.0);
    CHECK(tpw::fit::ClampToGame(50.5, 100) == 50.5);
    CHECK(tpw::fit::ClampToGame(5.0, 0) == 0.0);
    // An empty box maps to the origin rather than dividing by zero.
    tpw::fit::WindowToGame(tpw::fit::Rect(), gameWide, gameHigh, 10.0, 10.0, gx, gy);
    CHECK(gx == 0.0 && gy == 0.0);
    tpw::fit::GameToWindow(tpw::fit::Rect(), 0, 0, 10.0, 10.0, gx, gy);
    CHECK(gx == 0.0 && gy == 0.0);

    // Both ways agree: a game pixel to the window and back, for boxes of several shapes and scales.
    const tpw::fit::Rect boxes[] = {tpw::fit::Letterbox(1024, 768, gameWide, gameHigh), tpw::fit::Letterbox(1600, 768, gameWide, gameHigh),
                                    tpw::fit::Letterbox(1024, 1000, gameWide, gameHigh), tpw::fit::Letterbox(1129, 900, gameWide, gameHigh),
                                    tpw::fit::Letterbox(2048, 1536, gameWide, gameHigh)};
    for (const tpw::fit::Rect& each : boxes) {
        for (int gameX = 0; gameX < gameWide; gameX += 211) {
            for (int gameY = 0; gameY < gameHigh; gameY += 173) {
                double wx = 0, wy = 0, backX = 0, backY = 0;
                tpw::fit::GameToWindow(each, gameWide, gameHigh, gameX, gameY, wx, wy);
                CHECK(wx >= each.left - 1e-9 && wx <= each.left + each.width + 1e-9);
                CHECK(wy >= each.top - 1e-9 && wy <= each.top + each.height + 1e-9);
                tpw::fit::WindowToGame(each, gameWide, gameHigh, wx, wy, backX, backY);
                CHECK(std::fabs(backX - gameX) < 1e-6 && std::fabs(backY - gameY) < 1e-6);
            }
        }
    }

    // Without a window nothing is fitted and the mouse is not touched.
    CHECK(tpw::config().fit);
    CHECK(!tpw::FitActive());
    double mx = 0, my = 0;
    tpw::MouseToGame(123.5, -7.25, mx, my);
    CHECK(mx == 123.5 && my == -7.25);
    int wide = -1, high = -1;
    tpw::GameSize(wide, high);
    CHECK(wide == 0 && high == 0);
    tpw::SetGameSize(640, 480);   // (no window: ignored)
    tpw::CursorPlace place;
    CHECK(!tpw::CursorPlacement(place));
}

// ---- The host sound module (platform/sound_module.cpp over platform/sound_device.cpp, SDL3 audio) ------------------------
// The module is the real CSprocketsModule over the real TbSoundSystemModule base (compiled into this program by CMake's
// target_sources). What it pulls from, the game's TbSoundPipeChannel, is not linked: the four members the module calls are
// defined below over a FakePipe, and the SDL device is the "dummy" driver, so no sound card is needed.
namespace {

// A pipe that delivers a known pattern. Call n of the callback fills the chunk with samples (n + 1) * 256 + (k & 0xff) as
// 16-bit values (bytes (n + 1) * 16 + (k & 15) for 8-bit samples) and answers true, except the call numbered overAt, which
// leaves the buffer silent and answers false (the pipe is over).
struct FakePipe {
    uint32_t index = 0;
    uint32_t sampleFlags = 0;
    TbSampleHeader header = {};
    std::atomic<uint32_t> calls{0};
    uint32_t overAt = 0xffffffffu;
    std::atomic<uint32_t> lastSize{0};
    uint32_t hookAt = 0xffffffffu;      // the call that runs hook first (a game callback commanding the module from inside the pull)
    std::function<void()> hook;
};

FakePipe* Fake(const void* pipe) {
    return static_cast<FakePipe*>(const_cast<void*>(pipe));
}

TbSoundPipeChannel* AsPipe(FakePipe* fake) {
    return reinterpret_cast<TbSoundPipeChannel*>(fake);
}

// A record of the game's that has no constructor in this program: all zero, as the game's constructors leave the words the
// test does not set.
template <class T>
struct Zeroed {
    alignas(T) unsigned char bytes[sizeof(T)];
    Zeroed() { std::memset(bytes, 0, sizeof bytes); }
    T& operator*() { return *reinterpret_cast<T*>(bytes); }
    T* operator->() { return reinterpret_cast<T*>(bytes); }
};

// The pattern sample k of call n.
int16_t PatternSample(uint32_t call, uint32_t k) {
    return static_cast<int16_t>(((call + 1) << 8) | (k & 0xff));
}

bool WaitFor(const std::function<bool()>& done, int milliseconds) {
    for (int waited = 0; waited < milliseconds; waited += 10) {
        if (done()) return true;
        SDL_Delay(10);
    }
    return done();
}

void SetUpPipe(FakePipe& pipe, uint32_t index, uint32_t rate, uint32_t bits, bool stereo, uint32_t sampleFlags = 0) {
    pipe.index = index;
    pipe.sampleFlags = sampleFlags;
    pipe.header.mSize = 100000;
    pipe.header.mRate = static_cast<uint16_t>(rate);
    pipe.header.mBits = static_cast<uint8_t>(bits);
    pipe.header.mFlags = stereo ? 1 : 0;
    pipe.calls = 0;
    pipe.overAt = 0xffffffffu;
    pipe.hookAt = 0xffffffffu;
    pipe.hook = nullptr;
}

// The info a new sample is started with: flag 0x2000 in the sample flags word (+0x0c) and nothing else.
TbError StartSample(CSprocketsModule& module, uint32_t channel, FakePipe& pipe) {
    Zeroed<TbSoundSampleInfo> info;
    info->mField0C = 0x2000;
    return module.SetChannelInfo(channel, AsPipe(&pipe), *info);
}

}  // namespace

uint32_t TbSoundPipeChannel::GetIndex() {
    return Fake(this)->index;
}

uint32_t TbSoundPipeChannel::GetSampleFlags() {
    return Fake(this)->sampleFlags;
}

TbSampleHeader* TbSoundPipeChannel::GetSampleHeader() {
    return &Fake(this)->header;
}

// The MPEG file player pool (src/sound/LbMpeg.cpp, src/sound/MpegDecode.cpp, src/sound/CSprocketsModule.cpp,
// src/sound/StreamableMpeg2.cpp, not linked here): the two members the module calls are counted.
// The pool's lock (MpegPoolQueueLock, include/CMpegBase.h), which the module holds around the maintenance, is a lock of its own.
static int gKeepFullCalls = 0;
static uint8_t gKeepFullArgument = 0xff;
static int gMaintainCalls = 0;
#ifdef TPW_PORT_FIX
static bool gMaintainLocked = false;   // the last MaintainPoolLevel ran with the pool's lock held

// Never destroyed, as src/sound/LbMpeg.cpp's.
std::recursive_mutex& SamsUtilities::MpegPoolQueueLock() {
    static std::recursive_mutex* lock = new std::recursive_mutex;
    return *lock;
}
#endif

template <>
void SamsUtilities::MpegFilePlayerPool::SetPoolKeepFull(uint8_t flag) {
    ++gKeepFullCalls;
    gKeepFullArgument = flag;
}

template <>
void SamsUtilities::MpegFilePlayerPool::MaintainPoolLevel() {
    ++gMaintainCalls;
#ifdef TPW_PORT_FIX
    // The lock is recursive, so only another thread fails to take it while the caller holds it.
    bool taken = false;
    std::thread([&taken] {
        taken = SamsUtilities::MpegPoolQueueLock().try_lock();
        if (taken) SamsUtilities::MpegPoolQueueLock().unlock();
    }).join();
    gMaintainLocked = !taken;
#endif
}

bool TbSoundPipeChannel::StreamerCallback(void* buffer, uint32_t size, void* pipe) {
    FakePipe* fake = Fake(pipe);
    const uint32_t call = fake->calls++;
    fake->lastSize = size;
    if (call == fake->hookAt && fake->hook) fake->hook();
    if (call >= fake->overAt) {
        std::memset(buffer, 0, size);
        return false;
    }
    if (fake->header.mBits == 8) {
        uint8_t* bytes = static_cast<uint8_t*>(buffer);
        for (uint32_t k = 0; k < size; ++k) bytes[k] = static_cast<uint8_t>(((call + 1) << 4) | (k & 15));
    } else {
        for (uint32_t k = 0; k < size / 2; ++k) {
            const int16_t sample = PatternSample(call, k);
            std::memcpy(static_cast<uint8_t*>(buffer) + 2 * k, &sample, 2);
        }
    }
    return true;
}

static void TestSound(const fs::path& scratch) {
    // No sound card is needed or wanted: SDL's dummy driver takes the samples and drops them.
    SetEnv("SDL_AUDIO_DRIVER", "dummy");
    UnsetEnv("TPW_SOUND_CAPTURE");
    const int baselineStreams = tpw::SoundDevice::LiveStreams();
    CHECK(baselineStreams == 0);

    CHECK(tpw::SoundBytesPerSample(8) == 1);
    CHECK(tpw::SoundBytesPerSample(16) == 2);
    CHECK(tpw::SoundBytesPerSample(32) == 4);
    CHECK(tpw::SoundBytesPerSample(12) == 0);
    CHECK(tpw::SoundBytesPerSample(0) == 0);

    // Safe mode is only kept.
    CHECK(!tpw::SoundSafeMode());
    SamsUtilities::USoundChannel::SetSafeMode(1);
    CHECK(tpw::SoundSafeMode());
    SamsUtilities::USoundChannel::SetSafeMode(0);
    CHECK(!tpw::SoundSafeMode());

    // ---- Before Init: no channels, every command that needs one answers -1 (a NULL pipe is the one exception: 0).
    TbSpeaker::AutoDelete::_mpSpeaker = nullptr;
    CSprocketsModule* module = new CSprocketsModule();
    CHECK(TbSpeaker::AutoDelete::_mpSpeaker != nullptr);   // the CSprocketsSpeaker block the base frees
    CHECK(module->Channels() == nullptr);
    CHECK(module->ChannelAt(0) == nullptr);
    CHECK(static_cast<int32_t>(module->StopChannel(0)) == -1);
    CHECK(static_cast<int32_t>(module->PauseChannel(0)) == -1);
    CHECK(static_cast<int32_t>(module->RestartChannel(0)) == -1);
    CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(1.0f, 2.0f, 3.0f))) == -1);
    CHECK(static_cast<int32_t>(module->StreamData(nullptr)) == 0);
    CHECK(static_cast<int32_t>(module->StopAll()) == 0);   // over zero channels
    CHECK(static_cast<int32_t>(module->SetOptions(5)) == 0);

    // ---- Init with 4 buffers makes 4 channels and answers 0.
    Zeroed<TbSoundSystemInfo> systemInfo;
    systemInfo->mBuffersToUse = 4;
    CHECK(static_cast<int32_t>(module->Init(*systemInfo)) == 0);
    CHECK(module->mBuffers == 4);
    CHECK(module->mRate == 22050);
    // Init sets the MPEG file player pool to be kept full and maintains it (the Tick that ends Init); each Tick maintains it.
    CHECK(gKeepFullCalls == 1 && gKeepFullArgument == 1);
    CHECK(gMaintainCalls == 1);
#ifdef TPW_PORT_FIX
    // Tick holds the pool's lock across the maintenance, which walks the queue SDL's audio thread returns players to.
    CHECK(gMaintainLocked);
    gMaintainLocked = false;
#endif
    module->Tick();
    CHECK(gMaintainCalls == 2);
#ifdef TPW_PORT_FIX
    CHECK(gMaintainLocked);
#endif
    CHECK(module->Channels() != nullptr);
    for (uint32_t i = 0; i < 4; ++i) {
        CHECK(module->ChannelAt(i) != nullptr);
        CHECK(module->ChannelAt(i)->Index() == i);
        CHECK(module->ChannelAt(i)->Chunk() == 0);
        CHECK(!module->ChannelAt(i)->GetDescription());
    }
    CHECK(module->ChannelAt(4) == nullptr);
    CHECK(module->ChannelAt(0xffffffffu) == nullptr);
    CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams + 4);
    CHECK(module->Device()->IsOpen());
    CHECK(module->Device()->StreamCount() == 4);
    CHECK(module->Listener().scale[0] == 0.01f && module->Listener().scale[1] == 0.0f);
    CHECK(module->Listener().soundDistance == 400.0);
    tpw::SoundDevice& device = *module->Device();
    // The device is frozen while a test looks at what has been pulled, so that SDL's own pulling cannot interfere.
    device.SetDevicePaused(true);

    CHECK(static_cast<int32_t>(module->StopChannel(4)) == -1);   // outside the array
    CHECK(static_cast<int32_t>(module->PauseChannel(4)) == -1);
    CHECK(static_cast<int32_t>(module->RestartChannel(4)) == -1);
    CHECK(static_cast<int32_t>(module->StopAll()) == 0);
    CHECK(static_cast<int32_t>(module->PauseAll()) == 0);
    CHECK(static_cast<int32_t>(module->RestartAll()) == 0);

    // ---- SetChannelInfo with a new sample: the pipe, the description, the 3D flag, the preroll (nothing is pulled yet).
    FakePipe mono;
    FakePipe stereo;
    FakePipe narrow;
    FakePipe odd;
    SetUpPipe(mono, 0, 22050, 16, false);
    SetUpPipe(stereo, 1, 22050, 16, true, 1);
    SetUpPipe(narrow, 2, 11025, 8, false);
    SetUpPipe(odd, 3, 22050, 12, false);
    CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
    CHECK(module->ChannelAt(0)->Chunk() == 0x1200);
    CHECK(module->ChannelAt(0)->Is3D() == 1);   // sample flags bit 0 clear: a 3D sound
    CHECK(module->ChannelAt(0)->GetDescription());
    CHECK(module->ChannelAt(0)->Pipe() == AsPipe(&mono));
    CHECK(device.Chunk(0) == 0x1200);
    CHECK(mono.calls == 0);   // Preroll pulls nothing
    CHECK(device.Pulled(0) == 0);
    CHECK(!device.IsBound(0));
    CHECK(static_cast<int32_t>(StartSample(*module, 1, stereo)) == 0);
    CHECK(module->ChannelAt(1)->Chunk() == 0x2400);
    CHECK(module->ChannelAt(1)->Is3D() == 0);   // sample flags bit 0: a 2D sound
    CHECK(static_cast<int32_t>(StartSample(*module, 2, narrow)) == 0);
    CHECK(module->ChannelAt(2)->Chunk() == 0x1200);
    CHECK(module->ChannelAt(2)->GetDescription());
    // A width SDL cannot play: no description, the command fails, and StreamData refuses the channel.
    CHECK(static_cast<int32_t>(StartSample(*module, 3, odd)) == -1);
    CHECK(!module->ChannelAt(3)->GetDescription());
    CHECK(module->ChannelAt(3)->Chunk() == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&odd))) == -1);
    CHECK(odd.calls == 0);
    // A channel that does not exist: -1 (the sample store handing over a NULL pipe fails the command as well).
    FakePipe stray;
    SetUpPipe(stray, 9, 22050, 16, false);
    CHECK(static_cast<int32_t>(StartSample(*module, 9, stray)) == -1);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&stray))) == -1);
    {
        Zeroed<TbSoundSampleInfo> info;
        info->mField0C = 0x2000;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, nullptr, *info)) == -1);
        CHECK(module->ChannelAt(0)->Pipe() == AsPipe(&mono));   // kept
    }

    // ---- The volume: 0..127 becomes the stream's gain 0.0..1.0; SetChannelInfo flag 2 and SetChannelVolume.
    {
        Zeroed<TbSoundSampleInfo> info;
        const uint32_t volumes[] = {0, 64, 127};
        const float gains[] = {0.0f, 0.504f, 1.0f};
        CHECK(std::fabs(device.Gain(0) - 1.0f) < 1e-6);   // a new stream is at full volume
        for (int i = 0; i < 3; ++i) {
            info->mFlags = 2;
            info->mVolume = volumes[i];
            CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
            CHECK(info->mFlags == 0);   // consumed
            CHECK(std::fabs(device.Gain(0) - gains[i]) < 0.001f);
            info->mFlags = 0x10;   // SetChannelVolume touches no flags
            info->mVolume = volumes[2 - i];
            CHECK(static_cast<int32_t>(module->SetChannelVolume(1, *info)) == 0);
            CHECK(info->mFlags == 0x10);
            CHECK(std::fabs(device.Gain(1) - gains[2 - i]) < 0.001f);
        }
        info->mVolume = 64;
        CHECK(std::fabs(device.Gain(1) - 0.0f) < 1e-6);
        CHECK(static_cast<int32_t>(module->SetChannelVolume(9, *info)) == -1);
        CHECK(static_cast<int32_t>(module->SetChannelVolume(4, *info)) == -1);
        CHECK(std::fabs(tpw::SoundDevice::LiveStreams() - (baselineStreams + 4)) == 0);
    }

    // ---- The flags: 0x400000 (frequency), 0x200 (distance) and 0x20 (pitch) are consumed and nothing is done; any other
    // flag stays set and the command answers -1.
    {
        Zeroed<TbSoundSampleInfo> info;
        const uint32_t consumed[] = {0x400000, 0x200, 0x20, 0x400000 | 0x200 | 0x20, 0x200 | 0x2};
        for (uint32_t flags : consumed) {
            info->mFlags = flags;
            info->mVolume = 127;
            CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
            CHECK(info->mFlags == 0);
        }
        const uint32_t unknown[] = {4, 8, 0x10, 0x40, 0x80, 0x100, 0x400, 0x800, 0x1000, 0x8000, 0x10000000};
        for (uint32_t flag : unknown) {
            info->mFlags = flag | 0x200;
            CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == -1);
            CHECK(info->mFlags == flag);   // the known part is consumed, the unknown stays
        }
        info->mFlags = 0;   // nothing to do: ok
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
    }

    // ---- Position and velocity (flags 1 and 0x800000): the Mac's test is a bitwise and of the channel's 3D byte (0 or 1) with the
    // sample flag 0x20, which never passes: both flags are consumed and nothing is read (the port's default, and the only way
    // without TPW_PORT_FIX).
    {
        const TbSoundPosition position(1.0f, 2.0f, 3.0f);
        const TbSoundPosition velocity(7.0f, 8.0f, 9.0f);
        Zeroed<TbSoundSampleInfo> info;
        info->mPosition = &position;
        info->mVelocity = &velocity;
        info->mField0C = 0x20;
        info->mFlags = 0x800000 | 1;
        CHECK(!tpw::gPortSoundPan);
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(module->ChannelAt(0)->Location()[0] == 0.0f && module->ChannelAt(0)->Location()[2] == 0.0f);
        CHECK(module->ChannelAt(0)->Velocity()[0] == 0.0f && module->ChannelAt(0)->Velocity()[2] == 0.0f);
    }
#ifdef TPW_PORT_FIX
    // With the launcher's Stereo panning on (TPW_PORT_FIX pan) the test is a logical and: the position and velocity are read
    // for a 3D channel whose sample flags have bit 0x20. The Mac's order still clears the velocity flag before it tests it for the
    // location, so a location always zeroes the velocity.
    tpw::gPortSoundPan = true;
    {
        const TbSoundPosition position(1.0f, 2.0f, 3.0f);
        const TbSoundPosition velocity(7.0f, 8.0f, 9.0f);
        Zeroed<TbSoundSampleInfo> info;
        info->mPosition = &position;
        info->mVelocity = &velocity;
        info->mField0C = 0x20;
        info->mFlags = 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(module->ChannelAt(0)->Location()[0] == 1.0f && module->ChannelAt(0)->Location()[1] == 2.0f &&
              module->ChannelAt(0)->Location()[2] == 3.0f);
        CHECK(module->ChannelAt(0)->Velocity()[0] == 0.0f && module->ChannelAt(0)->Velocity()[2] == 0.0f);
        info->mFlags = 0x800000;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(module->ChannelAt(0)->Velocity()[0] == 7.0f && module->ChannelAt(0)->Velocity()[1] == 8.0f &&
              module->ChannelAt(0)->Velocity()[2] == 9.0f);
        CHECK(module->ChannelAt(0)->Location()[0] == 0.0f);   // a fresh command: the location is not carried over
        info->mFlags = 0x800000 | 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(module->ChannelAt(0)->Location()[2] == 3.0f);
        CHECK(module->ChannelAt(0)->Velocity()[0] == 0.0f);   // the quirk
        info->mField0C = 0;   // sample flags without bit 0x20: both flags are consumed, nothing is read
        info->mFlags = 0x800000 | 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(module->ChannelAt(0)->Location()[0] == 0.0f && module->ChannelAt(0)->Velocity()[0] == 0.0f);
        info->mField0C = 0x20;   // a 2D channel (channel 1): consumed, not read
        info->mFlags = 0x800000 | 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(1, AsPipe(&stereo), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(module->ChannelAt(1)->Location()[0] == 0.0f && module->ChannelAt(1)->Velocity()[0] == 0.0f);
        info->mFlags = 0x800000 | 1 | 2 | 0x200 | 0x20 | 0x400000;   // everything the Mac handles at once
        info->mVolume = 127;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(info->mFlags == 0);
        CHECK(static_cast<int32_t>(module->SetChannelInfo(9, AsPipe(&mono), *info)) == -1);
    }
    tpw::gPortSoundPan = false;
#endif

#ifdef TPW_PORT_FIX
    // ---- Placing (the stream's pan), with the launcher's Stereo panning on: a 3D channel's sound with a place is panned from
    // the listener, whose right is top x front, at its own level however far it is (the game drops the sounds too far to hear
    // before they reach a channel), with the near speaker at 1 and the far one falling from 1 (centre) to 0.3 (side), never louder than the original. A sound with no place, or on
    // a 2D channel, plays at 1 and 1, and so does a new sample until a position comes. A listener that turns pans the placed
    // sounds again. With the setting off (the default) a placed 3D sound plays at 1 and 1, as the Mac's did.
    {
        CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(0.0f, 0.0f, 0.0f))) == 0);
        CHECK(static_cast<int32_t>(module->SetListenerDirection(TbSoundPosition(0.0f, 0.0f, 1.0f), TbSoundPosition(0.0f, 1.0f, 0.0f))) == 0);
        float left = 0.0f;
        float right = 0.0f;
        {
            CHECK(!tpw::gPortSoundPan);   // off unless the launcher turns it on
            Zeroed<TbSoundSampleInfo> off;
            off->mField0C = 0x20;
            const TbSoundPosition onTheRight(100.0f, 0.0f, 0.0f);
            off->mPosition = &onTheRight;
            off->mFlags = 1;
            CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *off)) == 0);
            device.Pan(0, &left, &right);
            CHECK(left == 1.0f && right == 1.0f);
        }
        tpw::gPortSoundPan = true;
        struct Case {
            float x, y, z;
            float left, right;
        };
        const Case cases[] = {
            {0.0f, 0.0f, 100.0f, 1.0f, 1.0f},          // straight ahead and near: the centre, 1 and 1 exactly
            {100.0f, 0.0f, 0.0f, 0.3f, 1.0f},          // on the right: the far speaker at its floor
            {-100.0f, 0.0f, 0.0f, 1.0f, 0.3f},         // on the left
            {100.0f, 0.0f, 100.0f, 0.5050f, 1.0f},     // ahead and to the right
            {0.0f, 0.0f, 800.0f, 1.0f, 1.0f},          // ahead and far: no fade
            {0.0f, -400.0f, 0.0f, 1.0f, 1.0f},         // straight below: the centre
        };
        Zeroed<TbSoundSampleInfo> info;
        info->mField0C = 0x20;
        for (const Case& c : cases) {
            const TbSoundPosition position(c.x, c.y, c.z);
            info->mPosition = &position;
            info->mFlags = 1;
            CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
            device.Pan(0, &left, &right);
            CHECK(std::fabs(left - c.left) < 0.001f && std::fabs(right - c.right) < 0.001f);
        }
        // The centre is exactly 1 and 1.
        {
            const TbSoundPosition centre(0.0f, 0.0f, 100.0f);
            info->mPosition = &centre;
            info->mFlags = 1;
            CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
            device.Pan(0, &left, &right);
            CHECK(left == 1.0f && right == 1.0f);
        }
        // All round the listener: the near speaker at 1 (never louder than the sample), the far one between 0.3 and 1, the
        // right speaker never falling and the left never rising as the sound moves right.
        {
            float lastRight = 0.0f;
            float lastLeft = 2.0f;
            for (int degrees = -90; degrees <= 90; degrees += 5) {
                const float radians = static_cast<float>(degrees) * 0.017453292f;
                const TbSoundPosition position(100.0f * std::sin(radians), 0.0f, 100.0f * std::cos(radians));
                info->mPosition = &position;
                info->mFlags = 1;
                CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
                device.Pan(0, &left, &right);
                CHECK(left <= 1.0f && right <= 1.0f);
                CHECK(left >= 0.2999f && right >= 0.2999f);
                CHECK(left == 1.0f || right == 1.0f);
                CHECK(right >= lastRight && left <= lastLeft);
                lastRight = right;
                lastLeft = left;
            }
        }
        // The listener turns to face +x: its right is -z, so a sound ahead of it before (+z) is now on its left.
        const TbSoundPosition ahead(0.0f, 0.0f, 100.0f);
        info->mPosition = &ahead;
        info->mFlags = 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        CHECK(static_cast<int32_t>(module->SetListenerDirection(TbSoundPosition(1.0f, 0.0f, 0.0f), TbSoundPosition(0.0f, 1.0f, 0.0f))) == 0);
        device.Pan(0, &left, &right);
        CHECK(left == 1.0f && std::fabs(right - 0.3f) < 0.001f);
        CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(0.0f, 0.0f, -700.0f))) == 0);   // 800 away
        device.Pan(0, &left, &right);
        CHECK(left == 1.0f && std::fabs(right - 0.3f) < 0.001f);   // still on the left, at its own level
        // No place: sample flags without 0x20.
        info->mField0C = 0;
        info->mFlags = 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        device.Pan(0, &left, &right);
        CHECK(left == 1.0f && right == 1.0f);
        // A 2D channel (1) is never panned.
        info->mField0C = 0x20;
        info->mFlags = 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(1, AsPipe(&stereo), *info)) == 0);
        device.Pan(1, &left, &right);
        CHECK(left == 1.0f && right == 1.0f);
        // A new sample starts at 1 and 1.
        info->mFlags = 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        device.Pan(0, &left, &right);
        CHECK(right < 1.0f);   // panned to the left
        CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
        device.Pan(0, &left, &right);
        CHECK(left == 1.0f && right == 1.0f);
        CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(0.0f, 0.0f, 0.0f))) == 0);
        CHECK(static_cast<int32_t>(module->SetListenerDirection(TbSoundPosition(0.0f, 0.0f, 1.0f), TbSoundPosition(0.0f, 1.0f, 0.0f))) == 0);

        // The stream of a sample set while the setting is on holds 16-bit stereo, and its counts are the sample's own bytes.
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
        CHECK(device.Queued(0) == 0x1200);
        CHECK(device.Feed(0, 0x1201) == 2);
        CHECK(device.Queued(0) == 3 * 0x1200);
        CHECK(static_cast<int32_t>(StartSample(*module, 1, stereo)) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&stereo))) == 0);
        CHECK(device.Queued(1) == 0x2400);
        CHECK(module->StopAll().mValue == 0);
        mono.calls = 0;
        stereo.calls = 0;
        tpw::gPortSoundPan = false;
    }
#else
    // ---- Placing, the Mac's way: the 3D test never passes, so a 3D sound on the right still plays at 1 and 1.
    {
        CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(0.0f, 0.0f, 0.0f))) == 0);
        CHECK(static_cast<int32_t>(module->SetListenerDirection(TbSoundPosition(0.0f, 0.0f, 1.0f), TbSoundPosition(0.0f, 1.0f, 0.0f))) == 0);
        Zeroed<TbSoundSampleInfo> info;
        info->mField0C = 0x20;
        const TbSoundPosition position(100.0f, 0.0f, 0.0f);
        info->mPosition = &position;
        info->mFlags = 1;
        CHECK(static_cast<int32_t>(module->SetChannelInfo(0, AsPipe(&mono), *info)) == 0);
        float left = 0.0f;
        float right = 0.0f;
        device.Pan(0, &left, &right);
        CHECK(left == 1.0f && right == 1.0f);
    }
#endif

    // ---- SoundToStereo: the chunks go into the streams as 16-bit stereo, the gains moving in a line from the last chunk's to
    // the new ones and reaching them on the last frame; a mono sample plays on both sides, 8 bits are widened as SDL does.
    {
        const int16_t mono16[4] = {1000, -1000, 2000, 32767};
        const float from[2] = {1.0f, 0.0f};
        const float to[2] = {0.0f, 1.0f};
        std::vector<int16_t> out;
        tpw::SoundSource source;
        source.rate = 22050;
        source.bits = 16;
        source.channels = 1;
        tpw::SoundToStereo(mono16, sizeof mono16, source, from, to, out);
        CHECK(out.size() == 8);
        CHECK(out[0] == 750 && out[1] == 250);
        CHECK(out[2] == -500 && out[3] == -500);
        CHECK(out[4] == 500 && out[5] == 1500);
        CHECK(out[6] == 0 && out[7] == 32767);
        const uint8_t stereo8[4] = {0x80, 0xff, 0x00, 0x81};
        const float level[2] = {1.0f, 1.0f};
        source.bits = 8;
        source.channels = 2;
        tpw::SoundToStereo(stereo8, sizeof stereo8, source, level, level, out);
        CHECK(out.size() == 4);
        CHECK(out[0] == 0 && out[1] == 0x7f00 && out[2] == -0x8000 && out[3] == 0x100);
        // 32 bits go to 16 as SDL converts them (a float by 2^-31, back by 2^15, to the nearest and clamped), not cut: halves
        // go to the even one.
        const int32_t wide[6] = {0x12345678, -0x12345678, 0x00018000, 0x00028000, 0x7fffffff, INT32_MIN};
        source.bits = 32;
        source.channels = 1;
        tpw::SoundToStereo(wide, sizeof wide, source, level, level, out);
        CHECK(out.size() == 12);
        CHECK(out[0] == 4660 && out[2] == -4660 && out[4] == 2 && out[6] == 2 && out[8] == 32767 && out[10] == -32768);
    }

    // ---- StreamData pulls exactly one chunk at once and queues it; the stream is bound.
    CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
    CHECK(mono.calls == 1);
    CHECK(mono.lastSize == 0x1200);
    CHECK(device.Pulled(0) == 1);
    CHECK(device.Queued(0) == 0x1200);
    CHECK(device.IsBound(0));
    CHECK(!device.IsEnded(0));
    SDL_Delay(120);   // the device is paused: SDL asks for nothing
    CHECK(mono.calls == 1);
    CHECK(device.Queued(0) == 0x1200);
    // Further chunks come only when SDL asks (its get callback, called by hand here): none for zero bytes, one chunk per
    // chunk's worth, always whole chunks.
    CHECK(device.Feed(0, 0) == 0);
    CHECK(mono.calls == 1);
    CHECK(device.Feed(0, 1) == 1);
    CHECK(mono.calls == 2);
    CHECK(device.Feed(0, 0x1200) == 1);
    CHECK(device.Feed(0, 0x1201) == 2);
    CHECK(mono.calls == 5);
    CHECK(device.Pulled(0) == 5);
    CHECK(device.Queued(0) == 5 * 0x1200);
    // The stereo chunk is 0x2400 bytes.
    CHECK(static_cast<int32_t>(StartSample(*module, 1, stereo)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&stereo))) == 0);
    CHECK(stereo.lastSize == 0x2400);
    CHECK(device.Queued(1) == 0x2400);
    CHECK(device.Feed(1, 0x2400) == 1);
    CHECK(stereo.calls == 2);
    // A channel without a sample, or beyond the array, is refused.
    FakePipe idle;
    SetUpPipe(idle, 3, 22050, 16, false);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&idle))) == -1);   // channel 3 has no description
    CHECK(idle.calls == 0);

    // ---- When SDL asks (the device runs again), it is the stream that pulls, on SDL's audio thread, until the data the
    // stream queued has been played.
    {
        const uint32_t before = device.Pulled(0);
        device.SetDevicePaused(false);
        CHECK(WaitFor([&] { return device.Pulled(0) > before + 3; }, 5000));
        CHECK(static_cast<int32_t>(module->StopChannel(0)) == 0);   // unbinds: waits for a callback in progress
        const uint32_t afterStop = mono.calls;
        SDL_Delay(60);
        CHECK(mono.calls == afterStop);   // nothing is pulled after a stop
        device.SetDevicePaused(true);
    }
    CHECK(!device.IsBound(0));
    CHECK(device.Queued(0) == 0);
    CHECK(module->ChannelAt(0)->Pipe() == nullptr);   // forgotten
    CHECK(module->ChannelAt(0)->GetDescription());   // the description stays
    CHECK(static_cast<int32_t>(module->StopChannel(0)) == 0);   // stopping twice is fine
    // A stop before the stream was ever played, and Play with no pipe set (StreamData after a stop and no new sample).
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
    CHECK(!device.IsBound(0));
    CHECK(device.Queued(0) == 0);

    // ---- A pipe that answers false ends the stream: its chunk is not played, nothing more is pulled, what was queued plays.
    SetUpPipe(stereo, 1, 22050, 16, true, 1);
    stereo.overAt = 2;
    CHECK(static_cast<int32_t>(StartSample(*module, 1, stereo)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&stereo))) == 0);
    CHECK(device.Pulled(1) == 1);
    CHECK(device.Feed(1, 1) == 1);   // call 1 delivers
    CHECK(device.Feed(1, 1) == 0);   // call 2 answers false
    CHECK(device.IsEnded(1));
    CHECK(stereo.calls == 3);
    CHECK(device.Pulled(1) == 2);
    CHECK(device.Queued(1) == 2 * 0x2400);   // the silent chunk was not queued
    CHECK(device.Feed(1, 0x10000) == 0);
    CHECK(stereo.calls == 3);   // an ended stream is not pulled again
    // A sample that is over at the first pull: nothing plays and the stream is not bound.
    SetUpPipe(stereo, 1, 22050, 16, true, 1);
    stereo.overAt = 0;
    CHECK(static_cast<int32_t>(StartSample(*module, 1, stereo)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&stereo))) == 0);
    CHECK(stereo.calls == 1);
    CHECK(device.IsEnded(1));
    CHECK(!device.IsBound(1));
    CHECK(device.Queued(1) == 0);
    // A new sample on a channel whose last one ended plays again.
    SetUpPipe(stereo, 1, 22050, 16, true, 1);
    CHECK(static_cast<int32_t>(StartSample(*module, 1, stereo)) == 0);
    CHECK(!device.IsEnded(1));
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&stereo))) == 0);
    CHECK(device.IsBound(1));

    // ---- Pause and restart: unbind and bind again, the queued data is kept.
    CHECK(static_cast<int32_t>(StartSample(*module, 2, narrow)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&narrow))) == 0);
    CHECK(narrow.lastSize == 0x1200);
    CHECK(device.IsBound(2));
    CHECK(device.Queued(2) == 0x1200);
    CHECK(static_cast<int32_t>(module->PauseChannel(2)) == 0);
    CHECK(!device.IsBound(2));
    CHECK(device.IsPaused(2));
    CHECK(device.Queued(2) == 0x1200);
    CHECK(static_cast<int32_t>(module->RestartChannel(2)) == 0);
    CHECK(device.IsBound(2));
    CHECK(!device.IsPaused(2));
    CHECK(static_cast<int32_t>(module->PauseChannel(9)) == -1);
    CHECK(static_cast<int32_t>(module->RestartChannel(9)) == -1);
    // A channel paused when its sample starts plays at once (tpw-port #78): the Mac's play is UCommandPlay() with
    // SetImmediate(1), the same command as the restart's UCommandPlay(1), so it resumed the channel. A restart after it
    // changes nothing.
    CHECK(static_cast<int32_t>(module->PauseChannel(0)) == 0);
    CHECK(device.IsPaused(0));
    mono.calls = 0;
    CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
    CHECK(device.Pulled(0) == 1);
    CHECK(device.IsBound(0));
    CHECK(!device.IsPaused(0));
    CHECK(static_cast<int32_t>(module->RestartChannel(0)) == 0);
    CHECK(device.IsBound(0));
    // A sample that is over at its first pull plays nothing, so a paused channel stays paused (the Mac sent no play).
    CHECK(static_cast<int32_t>(module->PauseChannel(0)) == 0);
    mono.overAt = 0;
    CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
    CHECK(!device.IsBound(0));
    CHECK(device.IsPaused(0));
    mono.overAt = 0xffffffffu;
    CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
    CHECK(device.IsBound(0));
    CHECK(!device.IsPaused(0));
    // A restart of a channel that never played does not bind it.
    CHECK(!device.IsBound(3));
    CHECK(static_cast<int32_t>(module->RestartChannel(3)) == 0);
    CHECK(!device.IsBound(3));

    // ---- PauseAll, RestartAll and StopAll over mixed NULL and live channels.
    delete module->Channels()[3];
    module->Channels()[3] = nullptr;
    CHECK(device.IsBound(0) && device.IsBound(1) && device.IsBound(2));
    CHECK(static_cast<int32_t>(module->StreamData(nullptr)) == 0);
    CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&odd))) == -1);   // channel 3 is NULL now
    CHECK(static_cast<int32_t>(module->StopChannel(3)) == -1);
    CHECK(static_cast<int32_t>(module->PauseChannel(3)) == -1);
    CHECK(static_cast<int32_t>(module->PauseAll()) == 0);
    CHECK(!device.IsBound(0) && !device.IsBound(1) && !device.IsBound(2));
    CHECK(device.IsPaused(0) && device.IsPaused(1) && device.IsPaused(2));
    CHECK(device.Queued(0) > 0 && device.Queued(2) > 0);
    CHECK(static_cast<int32_t>(module->RestartAll()) == 0);
    CHECK(device.IsBound(0) && device.IsBound(1) && device.IsBound(2));
    CHECK(!device.IsPaused(0) && !device.IsPaused(1) && !device.IsPaused(2));
    CHECK(static_cast<int32_t>(module->StopAll()) == 0);
    CHECK(!device.IsBound(0) && !device.IsBound(1) && !device.IsBound(2));
    CHECK(device.Queued(0) == 0 && device.Queued(1) == 0 && device.Queued(2) == 0);
    CHECK(module->ChannelAt(1)->Pipe() == nullptr);

    // ---- GetPosition: -1 for a NULL channel, else 0 and the position is not written. The listener setters need channel 0.
    {
        TbSoundPosition position(5.0f, 6.0f, 7.0f);
        CHECK(static_cast<int32_t>(module->GetPosition(1, position)) == 0);
        CHECK(position.mX == 5.0f && position.mY == 6.0f && position.mZ == 7.0f);
        CHECK(static_cast<int32_t>(module->GetPosition(3, position)) == -1);
        CHECK(static_cast<int32_t>(module->GetPosition(77, position)) == -1);
        CHECK(static_cast<int32_t>(module->SetSpeedOfSound(343.0f)) == 0);
        CHECK(static_cast<int32_t>(module->Set3DDSPFunctionality(1, 0xffff)) == 0);
        Zeroed<int> speakers;
        const TbSpeaker::Config& config = *reinterpret_cast<const TbSpeaker::Config*>(speakers.bytes);
        CHECK(static_cast<int32_t>(module->SetSpeakerConfig(config)) == 0);
        const uint32_t calls = module->Listener().calls;
        CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(1.0f, 2.0f, 3.0f))) == 0);
        CHECK(static_cast<int32_t>(module->SetListenerDirection(TbSoundPosition(0.0f, 0.0f, 1.0f), TbSoundPosition(0.0f, 1.0f, 0.0f))) == 0);
        CHECK(static_cast<int32_t>(module->SetListenerVelocity(TbSoundPosition(4.0f, 5.0f, 6.0f))) == 0);
        CHECK(module->Listener().calls == calls + 3);
        CHECK(module->Listener().position[0] == 1.0f && module->Listener().position[2] == 3.0f);
        CHECK(module->Listener().front[2] == 1.0f && module->Listener().top[1] == 1.0f);
        CHECK(module->Listener().velocity[1] == 5.0f);
        // Channel 0 NULL: the three listener commands and the speaker config answer -1 and keep the listener.
        CSprocketsChannel* zero = module->Channels()[0];
        module->Channels()[0] = nullptr;
        CHECK(static_cast<int32_t>(module->SetListenerPosition(TbSoundPosition(9.0f, 9.0f, 9.0f))) == -1);
        CHECK(static_cast<int32_t>(module->SetListenerDirection(TbSoundPosition(9.0f, 9.0f, 9.0f), TbSoundPosition(9.0f, 9.0f, 9.0f))) == -1);
        CHECK(static_cast<int32_t>(module->SetListenerVelocity(TbSoundPosition(9.0f, 9.0f, 9.0f))) == -1);
        CHECK(static_cast<int32_t>(module->SetSpeakerConfig(config)) == -1);
        CHECK(module->Listener().position[0] == 1.0f && module->Listener().calls == calls + 3);
        module->Channels()[0] = zero;
    }

    // ---- Stop and start, over and over, with the device running: after a stop returns nothing is pulled from the pipe
    // any more, and nothing deadlocks or crashes with SDL's audio thread pulling in between.
    device.SetDevicePaused(false);
    for (int round = 0; round < 40; ++round) {
        SetUpPipe(mono, 0, 22050, 16, false);
        CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
        if (round % 4 == 0) SDL_Delay(15);
        CHECK(static_cast<int32_t>(module->StopChannel(0)) == 0);
        const uint32_t calls = mono.calls;
        CHECK(calls >= 1);
        if (round % 8 == 0) {
            SDL_Delay(25);
            CHECK(mono.calls == calls);
        }
    }

    // ---- A game callback that commands the module from inside the pull (a completion handler that stops its own channel on
    // SDL's audio thread): the stream is not unbound from inside its own callback, nothing deadlocks, nothing is pulled after
    // the stop, and the channel plays again afterwards.
    {
        std::atomic<bool> hookRan{false};
        SetUpPipe(mono, 0, 22050, 16, false);
        mono.hookAt = 3;
        mono.hook = [&] {
            module->StopChannel(0);
            hookRan = true;
        };
        CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
        CHECK(WaitFor([&] { return hookRan.load(); }, 5000));
        const uint32_t calls = mono.calls;
        SDL_Delay(60);
        CHECK(mono.calls == calls);
        CHECK(module->ChannelAt(0)->Pipe() == nullptr);
        CHECK(!device.IsBound(0));
        CHECK(static_cast<int32_t>(module->StopChannel(0)) == 0);   // settles the unbind the callback could not do
        SetUpPipe(mono, 0, 22050, 16, false);
        CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
        CHECK(device.IsBound(0));
        CHECK(WaitFor([&] { return device.Pulled(0) > 2; }, 5000));   // SDL pulls again
        CHECK(static_cast<int32_t>(module->StopChannel(0)) == 0);
    }

    // ---- Close destroys everything: the streams, the device, the channels; later calls find no channel.
    module->Close();
    CHECK(module->Channels() == nullptr);
    CHECK(module->ChannelAt(0) == nullptr);
    CHECK(!module->Device()->IsOpen());
    CHECK(module->Device()->StreamCount() == 0);
    CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams);
    CHECK(static_cast<int32_t>(module->StopChannel(0)) == -1);
    CHECK(static_cast<int32_t>(module->StopAll()) == 0);
    module->Close();   // a second Close is harmless
    CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams);

    // ---- Init again after Close; this time with the capture on: every chunk pulled is appended to the file, raw, and
    // described in "<file>.log".
    // TPW_SOUND_PICTURES names a folder to keep the capture in (sound-capture.raw and its .log).
    const char* pictures = std::getenv("TPW_SOUND_PICTURES");
    const fs::path capture = pictures != nullptr && pictures[0] != '\0' ? fs::path(pictures) / "sound-capture.raw" : scratch / "capture.raw";
    std::error_code gone;
    fs::remove(capture, gone);
    fs::remove(capture.string() + ".log", gone);
    fs::remove(capture.string() + ".stereo", gone);
    fs::remove(capture.string() + ".stereo.log", gone);
    tpw::gPortSoundPan = true;   // the .stereo files exist only with the pan
    SetEnv("TPW_SOUND_CAPTURE", capture.string().c_str());
    systemInfo->mBuffersToUse = 2;
    CHECK(static_cast<int32_t>(module->Init(*systemInfo)) == 0);
    CHECK(module->mBuffers == 2);
    CHECK(module->ChannelAt(1) != nullptr && module->ChannelAt(2) == nullptr);
    CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams + 2);
    CHECK(tpw::SoundDevice::CaptureActive());
    module->Device()->SetDevicePaused(true);
    {
        SetUpPipe(mono, 0, 22050, 16, false);
        SetUpPipe(narrow, 1, 11025, 8, false);
        CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
        CHECK(static_cast<int32_t>(StartSample(*module, 1, narrow)) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&narrow))) == 0);
        CHECK(module->Device()->Feed(0, 0x1200 + 1) == 2);
        CHECK(module->StopAll().mValue == 0);
    }
    module->Close();
    CHECK(!tpw::SoundDevice::CaptureActive());
    UnsetEnv("TPW_SOUND_CAPTURE");
    {
        std::ifstream file(capture, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        // Channel 0: three 16-bit chunks (StreamData and a two-chunk Feed); channel 1: one 8-bit chunk, in the order pulled.
        CHECK(bytes.size() == 3 * 0x1200 + 0x1200);
        int16_t sample;
        std::memcpy(&sample, bytes.data(), 2);
        CHECK(sample == PatternSample(0, 0));   // chunk 0, sample 0: 0x0100
        std::memcpy(&sample, bytes.data() + 2 * 5, 2);
        CHECK(sample == PatternSample(0, 5));
        // The 8-bit chunk came second (StreamData of channel 1 ran before the Feed).
        CHECK(static_cast<uint8_t>(bytes[0x1200]) == 0x10);   // call 0, byte 0: (0 + 1) << 4
        CHECK(static_cast<uint8_t>(bytes[0x1200 + 7]) == 0x17);
        std::memcpy(&sample, bytes.data() + 0x1200 + 0x1200, 2);
        CHECK(sample == PatternSample(1, 0));   // the second chunk of channel 0
        std::memcpy(&sample, bytes.data() + 0x1200 + 0x1200 + 2 * 2303, 2);
        CHECK(sample == PatternSample(1, 2303));
        std::memcpy(&sample, bytes.data() + 0x1200 + 2 * 0x1200, 2);
        CHECK(sample == PatternSample(2, 0));
        std::ifstream log(capture.string() + ".log");
        std::string line;
        std::vector<std::string> lines;
        while (std::getline(log, line)) lines.push_back(line);
        CHECK(lines.size() == 4);
        CHECK(lines[0] == "stream 0 rate 22050 bits 16 channels 1 bytes 4608");
        CHECK(lines[1] == "stream 1 rate 11025 bits 8 channels 1 bytes 4608");
        CHECK(lines[3] == lines[0]);
        // "<file>.stereo": the same chunks as they went into the streams, 16-bit stereo at 1 and 1 (nothing is placed).
        std::ifstream stereoFile(capture.string() + ".stereo", std::ios::binary);
        std::vector<char> stereo((std::istreambuf_iterator<char>(stereoFile)), std::istreambuf_iterator<char>());
        CHECK(stereo.size() == 3 * (0x1200 / 2) * 4 + 0x1200 * 4);
        int16_t pair[2];
        std::memcpy(pair, stereo.data() + 4 * 5, 4);
        CHECK(pair[0] == PatternSample(0, 5) && pair[1] == PatternSample(0, 5));
        std::ifstream stereoLog(capture.string() + ".stereo.log");
        lines.clear();
        while (std::getline(stereoLog, line)) lines.push_back(line);
        CHECK(lines.size() == 4);
        CHECK(lines.size() == 4 && lines[0].rfind("stream 0 rate 22050 frames 2304 ms ", 0) == 0);
        CHECK(lines.size() == 4 && lines[0].find(" from 1.0000 1.0000 to 1.0000 1.0000") != std::string::npos);
        CHECK(lines.size() == 4 && lines[1].rfind("stream 1 rate 11025 frames 4608 ms ", 0) == 0);
    }
    // The same capture with the setting off: only the raw chunks and their log, and the streams take the sample as it is.
    tpw::gPortSoundPan = false;
    fs::remove(capture, gone);
    fs::remove(capture.string() + ".log", gone);
    fs::remove(capture.string() + ".stereo", gone);
    fs::remove(capture.string() + ".stereo.log", gone);
    SetEnv("TPW_SOUND_CAPTURE", capture.string().c_str());
    CHECK(static_cast<int32_t>(module->Init(*systemInfo)) == 0);
    module->Device()->SetDevicePaused(true);
    {
        SetUpPipe(mono, 0, 22050, 16, false);
        CHECK(static_cast<int32_t>(StartSample(*module, 0, mono)) == 0);
        CHECK(static_cast<int32_t>(module->StreamData(AsPipe(&mono))) == 0);
        CHECK(module->Device()->Queued(0) == 0x1200);
        CHECK(module->StopAll().mValue == 0);
    }
    module->Close();
    UnsetEnv("TPW_SOUND_CAPTURE");
    CHECK(fs::exists(capture) && fs::file_size(capture) == 0x1200);
    CHECK(!fs::exists(capture.string() + ".stereo") && !fs::exists(capture.string() + ".stereo.log"));

    // ---- Deleting the module: the base frees the speaker block, an open module is closed first.
    SetUpPipe(mono, 0, 22050, 16, false);
    systemInfo->mBuffersToUse = 3;
    CHECK(static_cast<int32_t>(module->Init(*systemInfo)) == 0);
    CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams + 3);
    delete module;   // never closed
    CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams);
    CHECK(TbSpeaker::AutoDelete::_mpSpeaker == nullptr);

    // ---- And a module created the way CModuleFactory::GenerateModule does it: new, Init, Close, delete.
    {
        TbSoundSystemModule* made = new CSprocketsModule();
        CHECK(static_cast<int32_t>(made->Init(*systemInfo)) == 0);
        CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams + 3);
        made->Close();
        delete made;
        CHECK(tpw::SoundDevice::LiveStreams() == baselineStreams);
    }
}

// The launcher's bar after Play (handoff.h): bytes read against the total, no number without a total, at most 99%
// until the game's window is shown, full once it is.
static void TestStartupFraction() {
    CHECK(tpw::StartupFraction(0, 0, false) == -1.0f);
    CHECK(tpw::StartupFraction(500, 0, false) == -1.0f);
    CHECK(tpw::StartupFraction(0, 100, false) == 0.0f);
    CHECK(std::fabs(tpw::StartupFraction(42, 100, false) - 0.42f) < 1e-6f);
    CHECK(std::fabs(tpw::StartupFraction(100, 100, false) - 0.99f) < 1e-6f);
    CHECK(std::fabs(tpw::StartupFraction(150, 100, false) - 0.99f) < 1e-6f);
    CHECK(tpw::StartupFraction(42, 100, true) == 1.0f);
    CHECK(tpw::StartupFraction(0, 0, true) == 1.0f);
    // Totals of the real size (a preload of about 17 MB and a start of about 0.5 MB).
    CHECK(std::fabs(tpw::StartupFraction(8924140, 17848280, false) - 0.5f) < 1e-6f);
}

// A test run's fixed clock (TPW_FIXED_CLOCK, platform/sams_core.cpp), in a run of its own (ctest fixed_clock, which sets
// TPW_FIXED_CLOCK=1000): 1000 microseconds a pass, a millisecond for each wait's yield, the cycles in nanoseconds, and the
// wall clock from 1 January 2001, so two runs of one script read the same times.
static void TestFixedClock() {
    using SamsUtilities::UTimer;
    CHECK(tpw::FixedClock());
    const uint64_t pass = static_cast<uint64_t>(tpw::CurrentPass());
    CHECK(UTimer::GetAbsolute() == pass * 1000);
    CHECK(UTimer::GetAbsolute() == pass * 1000);   // still within the pass
    tpw::FixedClockYield();
    tpw::FixedClockYield();
    CHECK(UTimer::GetAbsolute() == pass * 1000 + 2000);
    CHECK(UTimer::GetAbsoluteCycles() == (pass * 1000 + 2000) * 1000);
    CHECK(UTimer::GetWallSeconds() == 978307200);
}

// Without TPW_FIXED_CLOCK (a player's run) the clocks are the machine's: the wall clock is time(), a yield changes nothing.
static void TestMachineClock() {
    using SamsUtilities::UTimer;
    CHECK(!tpw::FixedClock());
    const int64_t before = static_cast<int64_t>(std::time(nullptr));
    const int64_t wall = UTimer::GetWallSeconds();
    CHECK(before <= wall && wall <= static_cast<int64_t>(std::time(nullptr)));
    const uint64_t now = UTimer::GetAbsolute();
    tpw::FixedClockYield();
    CHECK(UTimer::GetAbsolute() >= now);
}

#ifdef TPW_PORT_FIX
// ---- The guest-inspector mod's panel (platform/guest_panel.cpp) ----------------------------
void TestGuestPanel() {
    // The longest lines the game's part makes, one no face can fit, and the last row.
    std::vector<std::string> lines(13, "Happiness (higher is better): 100/100");
    lines[0] = "FOLLOWING VISITOR #4294967295";
    lines[2] = std::string(90, 'W');
    for (const float scale : {0.75f, 1.0f, 1.40625f, 2.8125f}) {
        const std::vector<uint8_t> panel = tpw::PaintGuestPanel(lines, scale), empty = tpw::PaintGuestPanel({}, scale);
        const auto wide = static_cast<size_t>(std::lround(310 * scale)), high = static_cast<size_t>(std::lround(286 * scale));
        CHECK(panel.size() == wide * high * 4 && empty.size() == panel.size());
        size_t inked = 0, outside = 0, lastRow = 0;
        const auto margin = static_cast<size_t>(10 * scale);
        for (size_t i = 0; i < wide * high; ++i) {
            CHECK(panel[i * 4 + 3] >= 240);
            if (std::memcmp(&panel[i * 4], &empty[i * 4], 4) == 0) continue;
            const size_t x = i % wide, y = i / wide;
            ++inked;
            lastRow = std::max(lastRow, y);
            outside += x < margin || x >= wide - margin || y < static_cast<size_t>(3 * scale);
        }
        std::printf("guest panel at %.2f: %zu x %zu, %zu inked pixels, %zu outside the margins, the last on row %zu\n",
                    static_cast<double>(scale), wide, high, inked, outside, lastRow);
        CHECK(outside == 0 && lastRow + 1 < high);
        // A machine may have no face at all; then the panel stays a plate. With one there is no room for an empty line below the last.
        if (tpw::gdi_text::Font::Create({}) != nullptr) CHECK(inked > 1000 && static_cast<double>(high - 1 - lastRow) < 14 * static_cast<double>(scale));
    }
    // Clear of the interface's own things at the right, in its 2048 x 1536 units: the golden tickets and keys above (they
    // end at 278), and below the adviser (from about 1026) and first person's exit button (from 1404).
    for (const auto& [wide, high] : {std::pair{640, 480}, {800, 600}, {1024, 768}, {2048, 1536}, {2880, 2160}, {1280, 720}, {1920, 1080}, {3840, 2160}}) {
        const tpw::GuestPanelPlace place = tpw::PlaceGuestPanel(wide, high);
        const double unit = high / 1536.0;
        std::printf("guest panel on %d x %d: from %d,%d, %d x %d\n", wide, high, place.left, place.top, place.wide, place.high);
        CHECK(place.top >= 278 * unit && place.top + place.high <= 1026 * unit);
        CHECK(place.left >= wide / 2 && place.left + place.wide < wide);
        const std::vector<uint8_t> panel = tpw::PaintGuestPanel(lines, place.scale);
        CHECK(panel.size() == static_cast<size_t>(place.wide) * static_cast<size_t>(place.high) * 4);
    }
}
#endif

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--fixed-clock") == 0) {
        TestFixedClock();
        std::printf("platform tests (fixed clock): %d checks passed\n", gChecks);
        return 0;
    }
#ifdef TPW_PORT_FIX
    if (argc > 1 && std::strcmp(argv[1], "--sign-cyrillic") == 0) {
        const fs::path alone = fs::temp_directory_path() / ("tpw_platform_tests_sign_" + std::to_string(getpid()));
        std::error_code old;
        fs::remove_all(alone, old);
        TestSignCyrillic(alone);
        fs::remove_all(alone, old);
        std::printf("platform tests (sign cyrillic): %d checks passed\n", gChecks);
        return 0;
    }
#endif
    // One folder per process, emptied first: a run that failed leaves its folder behind.
    const fs::path scratch = fs::temp_directory_path() / ("tpw_platform_tests_" + std::to_string(getpid()));
    std::error_code stale;
    fs::remove_all(scratch, stale);
    fs::create_directories(scratch);
    TestPaths(scratch);
    TestPacks(scratch / "packs");
    TestFilms(scratch / "films");
    TestGoldRides(scratch / "gold");
#ifdef TPW_PORT_FIX
    TestContentRides(scratch / "content");
    TestTpiContent(scratch / "tpi");
#endif
    TestLanguagePack(scratch / "language");
    TestEdition(scratch / "edition");
    TestSwearStreams();
    TestMslRuntime();
    TestCvtGlue();
    TestFindFirstFile();
    TestCompareFileTime();
    TestFileHandles();
    TestMacFileCalls();
    TestDialogs();
    TestMacDozeCursor();
    TestKeys();
    TestKeyboard();
    TestScriptedClick();
    TestAutoKeys();
    TestSeveralKeys();
    TestTableKeys();
    TestStrings();
    TestCodePages(scratch / "codepages");
    TestArena();
    TestGdi();
    TestResourceFork();
    TestGdiForkFonts();
#ifdef TPW_PORT_FIX
    TestSignCyrillic(scratch / "signcyrillic");
#endif
    TestFitArithmetic();
    TestFullScreenGrab();
    TestFitLetterbox();
    TestFitMouse();
    TestFitFullScreen();
    TestBackBufferPicture();
#ifdef TPW_PORT_FIX
    TestGuestPanel();
    TestUPixels24RGB();
    TestWideScreen();
    TestWidePick();
    TestFontScale();
#endif
    TestSound(scratch);
    TestStartupFraction();
    TestMachineClock();
    std::error_code ec;
    fs::remove_all(scratch, ec);
    std::printf("platform tests: %d checks passed\n", gChecks);
    return 0;
}
