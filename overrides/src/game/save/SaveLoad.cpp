// SaveLoad.cpp: name proven by __sinit_SaveLoad_cpp in the main application.

#include "ActionRecorder.h"
#include "Advisor.h"
#include "AdvisorScoring.h"
#include "analyser.h"
#include "bfl_FileSystem.h"
#include "bfl_ZLib.h"
#include "CBalanceTable.h"
#include "CFixableTime.h"
#include "CFixedTime.h"
#include "Cheat.h"
#include "Clock.h"
#include "CMessageCentre.h"
#include "CPausableFixedTime.h"
#include "CPausableTime.h"
#include "CSaveableFixedTime.h"
#include "CSaveableTime.h"
#include "CVariableTime.h"
#include "Debug.h"
#include "FS_MasterSave.h"
// TPW_PORT_FIX mods RefreshSavedCapacities | Mac: not included here | Port: include/FS_Online.h for TheGameType | Why: the fix's code in this file leaves an online game's park alone
#include "FS_Online.h"
#include "GameSys.h"
#include "HFieldTextures.h"
#include "HLSprite.h"
#include "InterfaceFontWrapper.h"
// TPW_PORT_FIX mods kLargeCrowdsRideNumber | Mac: no such header | Port: include/LargeCrowds.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "LargeCrowds.h"
#include "LbFile.h"
#include "LbTime.h"
#include "LevelSystems.h"
#include "LLCellSystem.h"
#include "MsgCheatMode.h"
#include "OptionsBalance.h"
#include "platform/arena.h"
#include "platform/msl.h"
#include "platform/samsutils.h"
#include "ppc_math.h"
// TPW_PORT_FIX mods gModPs1SaveRepair | Mac: no such header | Port: include/Ps1SaveRepair.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "Ps1SaveRepair.h"
#include "Ptr32.h"
// TPW_PORT_FIX goldbadge gPortRideBadges | Mac: no such header | Port: include/RideBadges.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "RideBadges.h"
#include "RideDB.h"
#include "rsse.h"
#include "SaveLegalText.inc"
#include "SaveLoad.h"
// TPW_PORT_FIX mods gModRefreshSavedCapacities | Mac: no such header | Port: include/SavedCapacities.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "SavedCapacities.h"
// TPW_PORT_FIX rideloadskip SkippedTimeControls | Mac: no such header | Port: include/SavedRideTypes.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "SavedRideTypes.h"
// TPW_PORT_FIX savedmods Write | Mac: no such header | Port: include/SavedMods.h, the fix's own header (tpw-port only) | Why: the fix's code in this file
#include "SavedMods.h"
#include "Serialise.h"
#include "SkyObjects.h"
#include "TbError.h"
#include "TbITable.h"
#include "TbResource.h"
#include "Text.h"
#include "ThingReceivers.h"
#include "TPCamera.h"
#include "TPCoaster.h"
#include "TPDialog.h"
#include "TPEngine.h"
#include "TPOptions.h"
#include "TPSettings.h"
#include "TPSound.h"
// TPW_PORT_FIX mods TpiBumperKind/TpiGateBuild/gTpiThemeIsMod/TpiObstacleShut/TpiTunnelTop | Mac: no such headers | Port: include/TpiBumperKind.h, include/TpiGateBuild.h, include/TpiGateFlow.h, include/TpiObstacleShut.h, include/TpiTunnelTop.h, the fixes' own headers (tpw-port only) | Why: the fixes' code in this file
#include "TpiBumperKind.h"
#include "TpiGateBuild.h"
#include "TpiGateFlow.h"
#include "TpiObstacleShut.h"
#include "TpiTunnelTop.h"
#include "tb_hfield.h"
// TPW_PORT_FIX mods TpiOutside/TpiSaveRepair/gTpiBins | Mac: no such headers | Port: include/TpiOutside.h, include/TpiSaveRepair.h, include/TpiBins.h, the fixes' own headers (tpw-port only) | Why: the fixes' code in this file
#include "TpiBins.h"
#include "TpiOutside.h"
#include "TpiSaveRepair.h"
#include "UI_Base.h"
#include "ui_main.h"
#include "UIInterface.h"
#include "VanillaTime.h"
#include "World.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <new>
#include <vector>
// TPW_PORT_FIX flyzoneload CSaveLoad::PostLoadOperations | Mac: no fence extents header | Port: include/HoardingExtents.h for tpw::RecalculateHoardingExtents | Why: the fence extents a loaded park gets in CSaveLoad::PostLoadOperations below
#include "HoardingExtents.h"

// RideDB.cpp range of the main app (SimTheme Park 2.04b3): the ride types' names. The name database (CRideNameDB, which the
// inventory files under SaveLoad.cpp) builds a ride type's name from two strings of the object names string table; the ride
// database's three-argument GetTypeName gives the name the ride's own file named, or the built one.

// 0x102a5d3c, 281 rows and a row of zeros. The ids are ride types; the strings are numbers in OBJECT_NAMES.
const RideNameEntry gRideNameTable[282] = {
    {1150, 2, 3}, {1190, 4, 5}, {1180, 6, 7}, {1170, 8, 9},
    {1108, 10, 11}, {1106, 12, 13}, {1185, 14, 15}, {1100, 16, 17},
    {1101, 18, 19}, {1104, 20, 21}, {1103, 22, 23}, {1102, 24, 25},
    {1109, 26, 27}, {1110, 28, 29}, {1112, 30, 31}, {1160, 32, 33},
    {1140, 34, 35}, {1113, 36, 37}, {1501, 38, 1}, {1500, 39, 1},
    {1502, 40, 1}, {1207, 41, 1}, {1212, 42, 1}, {1206, 43, 1},
    {1203, 44, 1}, {1202, 45, 1}, {1209, 46, 1}, {1211, 47, 1},
    {1208, 48, 1}, {1303, 49, 1}, {1304, 50, 1}, {1305, 51, 1},
    {1309, 52, 1}, {1307, 53, 1}, {1401, 54, 1}, {1418, 55, 1},
    {1425, 56, 1}, {1400, 57, 1}, {1402, 58, 1}, {1419, 59, 1},
    {1406, 60, 1}, {1417, 61, 1}, {1411, 62, 1}, {1403, 63, 1},
    {1421, 64, 1}, {1405, 65, 1}, {1407, 66, 1}, {1414, 67, 1},
    {1413, 68, 1}, {1420, 69, 1}, {1428, 70, 1}, {1429, 71, 1},
    {1424, 72, 1}, {1423, 73, 1}, {1422, 74, 1}, {1427, 75, 1},
    {1426, 76, 1}, {1430, 77, 1}, {1431, 78, 79}, {1432, 80, 81},
    {1433, 82, 1}, {1434, 83, 1}, {1435, 84, 1}, {1600, 87, 1},
    {1605, 0, 1}, {1604, 89, 1}, {1601, 85, 86}, {1603, 90, 1},
    {1602, 88, 1}, {2150, 91, 92}, {2180, 93, 94}, {2190, 95, 96},
    {2170, 97, 98}, {2102, 99, 100}, {2111, 101, 102}, {2160, 103, 104},
    {2185, 105, 106}, {2110, 107, 108}, {2117, 109, 110}, {2140, 111, 112},
    {2100, 113, 114}, {2113, 115, 116}, {2103, 117, 118}, {2112, 119, 120},
    {2116, 123, 124}, {2118, 125, 126}, {2119, 127, 128}, {2120, 129, 130},
    {2501, 131, 1}, {2500, 132, 1}, {2502, 133, 1}, {2203, 134, 1},
    {2204, 135, 1}, {2202, 136, 1}, {2201, 137, 1}, {2200, 138, 1},
    {2205, 139, 1}, {2206, 140, 1}, {2207, 141, 1}, {2304, 142, 1},
    {2305, 143, 1}, {2303, 144, 1}, {2306, 145, 1}, {2300, 146, 1},
    {2412, 147, 1}, {2413, 148, 1}, {2414, 149, 1}, {2410, 150, 1},
    {2423, 151, 1}, {2404, 152, 1}, {2406, 153, 1}, {2411, 154, 1},
    {2415, 155, 1}, {2409, 156, 1}, {2408, 157, 1}, {2400, 158, 1},
    {2401, 159, 1}, {2402, 160, 1}, {2407, 161, 1}, {2403, 162, 1},
    {2416, 163, 1}, {2417, 164, 1}, {2418, 165, 1}, {2419, 166, 1},
    {2420, 167, 1}, {2421, 168, 1}, {2422, 169, 1}, {2424, 170, 1},
    {2425, 171, 1}, {2426, 172, 173}, {2427, 174, 175}, {2428, 176, 1},
    {2429, 177, 1}, {2430, 178, 1}, {2600, 181, 1}, {2605, 0, 1},
    {2604, 183, 1}, {2601, 179, 180}, {2603, 184, 1}, {2602, 182, 1},
    {4150, 185, 186}, {4185, 187, 188}, {4190, 189, 190}, {4170, 191, 192},
    {4102, 193, 194}, {4109, 195, 196}, {4101, 197, 198}, {4105, 199, 200},
    {4112, 201, 202}, {4110, 203, 204}, {4160, 205, 206}, {4180, 207, 208},
    {4140, 209, 210}, {4104, 211, 212}, {4103, 213, 214}, {4107, 215, 216},
    {4108, 217, 218}, {4111, 219, 220}, {4106, 221, 222}, {4100, 223, 224},
    {4500, 225, 1}, {4501, 226, 1}, {4502, 227, 1}, {4208, 228, 1},
    {4207, 229, 1}, {4202, 230, 1}, {4201, 231, 1}, {4204, 232, 1},
    {4205, 233, 1}, {4206, 234, 1}, {4203, 235, 1}, {4304, 236, 1},
    {4301, 237, 1}, {4302, 238, 1}, {4303, 239, 1}, {4300, 240, 1},
    {4405, 241, 1}, {4406, 242, 1}, {4413, 243, 1}, {4422, 244, 1},
    {4401, 245, 1}, {4417, 246, 1}, {4400, 247, 1}, {4415, 248, 1},
    {4416, 249, 1}, {4418, 250, 1}, {4402, 251, 1}, {4414, 252, 1},
    {4403, 253, 1}, {4407, 254, 1}, {4404, 255, 1}, {4408, 256, 1},
    {4410, 257, 1}, {4419, 258, 1}, {4411, 259, 1}, {4412, 260, 1},
    {4420, 261, 1}, {4421, 262, 1}, {4423, 263, 1}, {4424, 264, 1},
    {4425, 265, 266}, {4426, 267, 268}, {4427, 269, 1}, {4428, 270, 1},
    {4429, 271, 1}, {4600, 274, 1}, {4605, 0, 1}, {4604, 276, 1},
    {4601, 272, 273}, {4603, 277, 1}, {4602, 275, 1}, {3150, 278, 279},
    {3185, 280, 281}, {3180, 282, 283}, {3170, 284, 285}, {3140, 286, 287},
    {3101, 288, 289}, {3107, 290, 291}, {3100, 292, 293}, {3102, 294, 295},
    {3106, 296, 297}, {3160, 298, 299}, {3104, 300, 301}, {3105, 302, 303},
    {3109, 304, 305}, {3111, 306, 307}, {3108, 310, 311}, {3112, 312, 313},
    {3114, 314, 315}, {3113, 316, 317}, {3115, 318, 319}, {3190, 320, 321},
    {3116, 322, 323}, {3500, 324, 1}, {3501, 325, 1}, {3502, 326, 1},
    {3206, 327, 1}, {3200, 328, 1}, {3207, 330, 1}, {3205, 329, 1},
    {3201, 331, 1}, {3202, 332, 1}, {3203, 333, 1}, {3204, 334, 1},
    {3300, 335, 1}, {3301, 336, 1}, {3302, 337, 1}, {3303, 338, 1},
    {3304, 339, 1}, {3409, 340, 1}, {3408, 341, 1}, {3404, 342, 1},
    {3412, 343, 1}, {3402, 344, 1}, {3403, 345, 1}, {3415, 346, 1},
    {3416, 347, 1}, {3414, 348, 1}, {3405, 349, 1}, {3400, 350, 1},
    {3410, 351, 1}, {3411, 352, 1}, {3417, 353, 1}, {3418, 354, 1},
    {3413, 355, 1}, {3401, 356, 1}, {3419, 357, 1}, {3406, 358, 1},
    {3407, 359, 1}, {3420, 360, 1}, {3421, 361, 362}, {3422, 363, 364},
    {3423, 365, 1}, {3424, 366, 1}, {3425, 367, 1}, {3600, 370, 1},
    {3605, 0, 1}, {3604, 372, 1}, {3601, 368, 369}, {3603, 373, 1},
    {3602, 371, 1}, {0, 0, 0},
};

namespace {
// The object names table (the string table gText keeps at 0x59c: its resource 1010, mObjectNames).
const TbITable* ObjectNames() { return static_cast<const TbITable*>(gText.mResourcePointers[20]); }
}  // namespace

// Both parts, then the name: "<A> <B>" (no blank when B is empty), or "<A><B>" when A ended with a hyphen. A part the table
// does not have is empty. The copy to the caller is at most 0x80 characters whatever size it asked for (a negative size is
// not cut, as the count of wcsncpy is unsigned).
bool CRideNameDB::GetName(int32_t id, char16_t* buffer, int32_t size) {
    if (!GetNameA(id, mPartA, 0x40, false)) swprintf(mPartA, 0x40, u"");
    if (!GetNameB(id, mPartB, 0x40)) swprintf(mPartB, 0x40, u"");
    bool joinWithBlank = true;
    const int32_t length = static_cast<int32_t>(wcslen(mPartA));
    if (length > 0 && mPartA[length - 1] == u'-') {
        mPartA[length - 1] = 0;
        joinWithBlank = false;
    }
    if (joinWithBlank) swprintf(mWhole, 0x40, u"%ls%ls%ls", mPartA, mPartB[0] != 0 ? u" " : u"", mPartB);
    else swprintf(mWhole, 0x40, u"%ls%ls", mPartA, mPartB);
    if (size > 0x80) size = 0x80;
    wcsncpy(buffer, mWhole, static_cast<uint32_t>(size));
    return true;
}
// The first part of a ride type's name. The table is searched from the top for 0x14a rows or up to its row of zeros; a
// found row's first string is formatted into the buffer, and with `trim` a hyphen at the end is cut off (the name goes on
// in the second part).
bool CRideNameDB::GetNameA(int32_t id, char16_t* buffer, int32_t size, bool trim) {
    for (int32_t row = 0; row < 0x14a; ++row) {
        if (gRideNameTable[row].mId == 0) return false;
        if (id == gRideNameTable[row].mId) {
            ObjectNames()->FormatString(buffer, static_cast<uint32_t>(size), gRideNameTable[row].mTextA);
            if (trim) {
                const int32_t length = static_cast<int32_t>(wcslen(buffer));
                if (length > 0 && buffer[length - 1] == u'-') buffer[length - 1] = 0;
            }
            return true;
        }
    }
    return false;
}

bool CRideNameDB::GetNameB(int32_t id, char16_t* buffer, int32_t size) {
    for (int32_t row = 0; row < 0x14a; ++row) {
        if (gRideNameTable[row].mId == 0) return false;
        if (id == gRideNameTable[row].mId) {
            ObjectNames()->FormatString(buffer, static_cast<uint32_t>(size), gRideNameTable[row].mTextB);
            return true;
        }
    }
    return false;
}

// The game clock (SimTheme Park 2.04b3): the time classes CClock (src/Clock.cpp) is built
// from, 28 functions in the inventory's Game.cpp, RideDB.cpp, SaveLoad.cpp and
// FS_MasterSave.cpp ranges, and the user interface's timeGetTime clock.
//
//   CFixedTime -> CPausableFixedTime -> CSaveableFixedTime      (ReadFixed)
//   CVariableTime -> CPausableTime -> CFixableTime -> CSaveableTime      (Read)
//
// Both chains count milliseconds of LbTime_GetClock, which is a 32-bit number that wraps.
// A reading adds the unsigned difference to the previous reading to a double and hands out
// that double as an unsigned long (CodeWarrior's saturating conversion), so a clock that
// goes backwards adds almost 2^32 milliseconds. Pausing keeps the reading it paused at and
// the time spent paused; the fixed-step mode holds the reading until NextFrame moves it.

// 0x101573f8
int32_t CSaveableFixedTime::Save(void* file) {
    uint32_t transferred;
    LbFile_Write(file, &mSavedTime, 4, &transferred);
    if ((transferred >> 2) != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    return 1;
}

// 0x101574ac
int32_t CSaveableFixedTime::Load(void* file) {
    uint32_t transferred;
    LbFile_Read(file, &mSavedTime, 4, &transferred);
    if ((transferred >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    return 1;
}

// 0x10157550
int32_t CSaveableFixedTime::ReadSaveableFixedTime() { return mAdjustment + mPausableTime.ReadPausableFixedTime(); }

// 0x101575c8
void CSaveableFixedTime::AdjustTime() {
    mAdjustment = static_cast<int32_t>(mSavedTime) - mPausableTime.ReadPausableFixedTime();
}
// 0x1015763c
int32_t CSaveableTime::Save(void* file) {
    uint32_t transferred;
    LbFile_Write(file, &mSavedTime, 4, &transferred);
    if ((transferred >> 2) != 1) {
        SamsUtilities::UDebug("write failed");
        return 0;
    }
    return 1;
}

// 0x101576ec: a failed read leaves whatever the file call put in the field.
int32_t CSaveableTime::Load(void* file) {
    uint32_t transferred;
    LbFile_Read(file, &mSavedTime, 4, &transferred);
    if ((transferred >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return 0;
    }
    return 1;
}

// ---- CSaveableTime and CSaveableFixedTime

// A saved clock is one word, mSavedTime, in a little-endian file. The Mac swaps the word
// in place around the call (stwbrx) and back again afterwards; this host is little-endian,
// so the field already is in file order and goes to the file as it is. Both ways stop
// with a text when the count of bytes moved is not four to seven (count >> 2 == 1), and
// nothing else is looked at: not the library's own result.

// 0x1015778c
int32_t CSaveableTime::ReadSaveableTime() { return mAdjustment + ReadFixableTime(); }

// 0x101577fc: after a load, makes the clock read the saved time now.
void CSaveableTime::AdjustTime() { mAdjustment = static_cast<int32_t>(mSavedTime) - ReadFixableTime(); }

namespace {
constexpr uint32_t kTrace = 0x499602d2;   // the trace level of the progress messages

// The temporary allocator, made on first use (operator new(8) and its constructor, stored in the import gMemoryTemporary).
SamsUtilities::UAllocatorTemporary& SaveTemporaryAllocator() {
    if (SamsUtilities::gMemoryTemporary == nullptr) SamsUtilities::gMemoryTemporary = new SamsUtilities::UAllocatorTemporary;
    return *SamsUtilities::gMemoryTemporary;
}
}  // namespace

// Writes the park: the version word (500, little endian), the header (SaveHeader), then the modules (SaveModules) into a memory
// file, which is packed with zlib and appended to the file. 1 on success; else 0 with mError set (1 open, 2 no memory, 3 write,
// 5 SaveModules failed). The original's file is closed and deleted on most failures.
int32_t CSaveLoad::Save(const char* path, CSaveLoadHeader* header, LoadType type) {
    GAME_ASSERTMSG(type != kLoadHeaderOnly, "Cannot have header-only save\n");
    void* handle;
    if (!LbFile_Open(handle, path, 0x40000010).Succeeded()) {
        CTRACE(0, "Failed to open %s", path);
        mError = kErrorOpenOrRead;
        return 0;
    }

    uint32_t version = 500;   // little endian in the file: the host's own order
    uint32_t written;
    if (!LbFile_Write(handle, &version, 4, &written).Succeeded()) {
        GAME_ASSERTMSG(0, "Write to %s failed", path);
        LbFile_Close(handle);
        LbFile_Delete(path);
        mError = kErrorMemoryWrite;
        return 0;
    }
    // TPW_PORT_FIX mods CSaveLoad::Save | Mac: none: no park has more things than the table | Port: TPW_MOD_HOOK large_crowds: a park of the player's (not one published online, which holds no things) with a thing past the original's table is marked in its ride record | Why: tpw-mods large-crowds: see kLargeCrowdsRideNumber in LargeCrowds.h; any other park saves as it always did
    tpw::gLargeCrowdsMark = type != kLoadOnline && tpw::ThingsPastOriginalTable();
    if (SaveHeader(handle, header) == 0) {
        GAME_ASSERTMSG(0, "Save Header FAILED!");
        LbFile_Close(handle);
        LbFile_Delete(path);
        mError = kErrorMemoryWrite;
        return 0;
    }
    CTRACE(kTrace, "Saved header: %s", path);
    LbFile_Close(handle);

    CTRACE(kTrace, "Opening memory file for saving,\n");
    // In the arena: BMP_Save's chunks keep the file's address in a 32-bit field (the Mac's file object was on the stack).
    tpw::ArenaHeld<bfl::FileSystem::CMemFile> held;
    bfl::FileSystem::CMemFile& file = *held;
    if (!file.Open(0x200).Succeeded()) {
        CTRACE(kTrace, "ERROR: Couldn't not open memory file for saving!");
        mError = kErrorNoMemory;
        return 0;
    }
    PreSaveOperations();
    if (SaveModules(&file, type) == 0) {
        GAME_ASSERTMSG(0, "Save FAILED!");
        file.Close();
        LbFile_Delete(path);
        mError = 5;
        return 0;
    }
    CTRACE(kTrace, "Saved: %s", path);

    const int32_t size = file.GetSize();
    uint8_t* raw = SaveTemporaryAllocator().Allocate(static_cast<uint32_t>(size));
    if (raw == nullptr) {
        file.Close();
        LbFile_Delete(path);
        mError = kErrorNoMemory;
        return 0;
    }
    file.Seek(0, 0);
    file.Read(raw, static_cast<uint32_t>(size));   // (nothing when the file has no access object)
    file.Close();

    uint8_t* packed = SaveTemporaryAllocator().Allocate(static_cast<uint32_t>(size));
    if (packed == nullptr) {
        LbFile_Delete(path);
        SaveTemporaryAllocator().Free(raw);
        mError = kErrorNoMemory;
        return 0;
    }
    const uint32_t packedSize = LbZLib_MemCompress(raw, packed, static_cast<uint32_t>(size), nullptr);
    GAME_ASSERTMSG(static_cast<uint32_t>(size) >= packedSize, "Need to allocate a bigger buffer during save game!");
    GAME_ASSERTMSG(packedSize != 0, "Save game is too small to be saved - increase size of Layout save padding action!");
    SaveTemporaryAllocator().Free(raw);

    bfl::FileSystem::CDiscFile disc;
    if (!disc.Open(path, 0xC0000030).Succeeded()) {
        CTRACE(0, "Failed to open %s", path);
        SaveTemporaryAllocator().Free(packed);
        LbFile_Delete(path);
        mError = kErrorOpenOrRead;
        return 0;
    }
    disc.Seek(0, 2);
    const uint32_t count = static_cast<uint32_t>(disc.Write(packed, packedSize));   // -1 without an access object
    if (packedSize != count) {
        SaveTemporaryAllocator().Free(packed);
        disc.Close();
        mError = kErrorMemoryWrite;
        return 0;
    }
    SaveTemporaryAllocator().Free(packed);
    disc.Close();
    return 1;
}

// SaveLoad.cpp (main app 0x10157fec..): the park file reader. PARTIAL: only CSaveLoad::Load
// (0x10157fec) so far; LoadHeader, LoadModules and the Pre and PostLoadOperations are declared in
// SaveLoad.h and still stand-ins.

uint32_t gSaveLoadOpenTestWord;   // 0x102a6cb8, 0 in the binary

namespace {

// The temporary allocator, made on first use (operator new(8) and its constructor, stored in the import gMemoryTemporary).
// The original tests the pointer at every use.
SamsUtilities::UAllocatorTemporary& TemporaryAllocator() {
    if (SamsUtilities::gMemoryTemporary == nullptr) SamsUtilities::gMemoryTemporary = new SamsUtilities::UAllocatorTemporary;
    return *SamsUtilities::gMemoryTemporary;
}

// The file's little endian version word as the host has it (the original, on a big endian Mac, swaps the bytes it read).
uint32_t FileWord(uint32_t word) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return __builtin_bswap32(word);
#else
    return word;
#endif
}

// The newest version this game loads for a park of the player's folder.
constexpr int32_t kNewestVersion = 500;
// The trace class of the save file messages.
constexpr uint32_t kTraceSaveLoad = 0x499602d2;

}  // namespace

// TPW_PORT_FIX v5L27 PortIsEarlySave | Mac: no such test | Port: recognises a park an early port build wrote | Why: see gPortEarlySave in SaveLoad.h
bool PortIsEarlySave(const uint8_t* modules, uint32_t size) {
    constexpr uint32_t kParticlesTag = 0x50415254;   // 'PART', the tag LoadModules reads before the message centre
    constexpr uint32_t kMessageTag = 0x4d455353;     // 'MESS', the tag after it
    constexpr uint32_t kHeaders = 0x1d;
    auto word = [modules](uint32_t at) {
        uint32_t value;
        std::memcpy(&value, modules + at, 4);
        return FileWord(value);
    };
    for (uint32_t at = 0; at + 8 + 4 * kHeaders + 4 <= size; ++at) {
        if (word(at) != kParticlesTag || word(at + 4) != kHeaders) continue;
        uint32_t total = 0;
        bool small = true;
        for (uint32_t i = 0; i < kHeaders; ++i) {
            const uint32_t count = word(at + 8 + 4 * i);
            if (count > 0xffff) small = false;
            total += count;
        }
        const uint32_t end = at + 8 + 4 * kHeaders;
        if (!small || total == 0 || word(end) != kMessageTag) continue;
        // the current format has the 2-byte ids there, and its tag after them
        if (end + 2 * total + 4 <= size && word(end + 2 * total) == kMessageTag) continue;
        return true;
    }
    return false;
}

// Reads a park file: the version word, the header, then the rest of the file, which is a zlib block of the modules. The block is
// unpacked into a memory file and LoadModules reads that. Type 0 stops after the header; type 1 (a downloaded park) skips the
// Pre and PostLoadOperations. On every failure the reason goes to mError and the answer is 0; the file objects are destroyed on
// every path (the disc file's destructor closes it).
//
// Quirks kept: the open test is the debug word's (see SaveLoad.h); a block that is not a zlib block is released with delete[]
// instead of the allocator's Free (with the port fixes, Free); the CTRACE of a short read is made before the packed buffer is freed.
//
// With the port fixes (parkload) the reader does not trust the file's sizes: what is left after the header must be 1 to
// kPortMaxPackedSave bytes and the block's unpacked size 1 to kPortMaxUnpackedSave bytes, the block is unpacked from the bytes
// read into exactly its declared size (LbZLib_PortMemDecompressChecked), and a block that does not unpack fails the load (6).
// A file with less than a block header left fails so too (truncsave), and both failures write a line to the log.
namespace {
constexpr int32_t kPortMaxPackedSave = 64 << 20;      // a park's packed modules
constexpr uint32_t kPortMaxUnpackedSave = 256u << 20; // and unpacked
}  // namespace
int32_t CSaveLoad::Load(const char* path, CSaveLoadHeader* header, LoadType type) {
    GAME_ASSERTMSG(type != kLoadHeaderOnly || header != nullptr,
                   "Cannot have a header-only load but supply no header pointer\n");
    // TPW_PORT_FIX heldpark CSaveLoad::Load | Mac: none | Port: forgets the rides a park loaded before lacked | Why: gPortMissingRides names this load's
    std::memset(gPortMissingRides, 0, sizeof gPortMissingRides);
    gPortMissingRideType = 0;
    savedmods::gMissing.clear(); // and the mods it needed (the port's fix savedmods, include/SavedMods.h)
    gPortBadThingList = false;   // (thinglist: include/SaveLoad.h)
    bfl::FileSystem::CDiscFile file;
    const bool opened = file.Open(path, 0x80000000).Succeeded();
    if (opened != (gSaveLoadOpenTestWord == 0)) {
        CTRACE(0, "Couldn't open file %s", path);
        mError = kErrorOpenOrRead;
        return 0;
    }

    uint32_t word = 0;
    if (file.Read(&word, 4) != 4) {
        DEBUG_MESSAGE("File read failed", 0);
        file.Close();
        mError = kErrorOpenOrRead;
        return 0;
    }
    const int32_t version = static_cast<int32_t>(FileWord(word));
    if (type == kLoadPark && version > kNewestVersion) {
        mError = kErrorFutureVersion;
        DEBUG_MESSAGE("Trying to load future version savegame into earlier game - get a patch\n", 0);
        file.Close();
        return 0;
    }

    if (LoadHeader(file, type, header) == 0) {
        CTRACE(kTraceSaveLoad, "Could not load saved game header!");
        file.Close();
        mError = kErrorHeader;
        return 0;
    }
    if (type == kLoadHeaderOnly) return 1;

    // what is left of the file
    const int32_t fileSize = file.GetSize();
    const int32_t position = file.Seek(0, 1);
    const int32_t remaining = static_cast<int32_t>(static_cast<uint32_t>(fileSize) - static_cast<uint32_t>(position));
    if (remaining == 0) {
        mError = kErrorEmptyOrBad;
        return 0;
    }
    // TPW_PORT_FIX parkload CSaveLoad::Load | Mac: allocates and reads what the file's size less the header's end comes to (a negative difference asks for nearly 4 GB) | Port: a negative difference, or more than kPortMaxPackedSave bytes, is refused as an empty file is (6) | Why: a damaged or crafted park (a downloaded one) asked for gigabytes
    if (remaining < 0 || remaining > kPortMaxPackedSave) {
        mError = kErrorEmptyOrBad;
        return 0;
    }
    uint8_t* packed = TemporaryAllocator().Allocate(static_cast<uint32_t>(remaining));
    if (file.Read(packed, static_cast<uint32_t>(remaining)) != remaining) {
        CTRACE(kTraceSaveLoad, "Could not read %d bytes out of compressed save file", remaining);
        TemporaryAllocator().Free(packed);
        mError = kErrorPackedRead;
        return 0;
    }
    file.Close();
    // TPW_PORT_FIX truncsave CSaveLoad::Load | Mac: reads the block's 0x1c byte header however few bytes are left | Port: a file with less than a block header left fails as a block that is not one does (6), with a line in the log | Why: a save cut short (the game closed while it saved) had its block header read past the bytes read
    if (static_cast<uint32_t>(remaining) < sizeof(ZLibCompHeader)) {
        std::fprintf(stderr, "port: the park is cut short or damaged; it was not loaded\n");
        TemporaryAllocator().Free(packed);
        mError = kErrorEmptyOrBad;
        return 0;
    }
    const uint32_t unpackedSize = LbZLib_MemDecompressedSize(packed);
    // TPW_PORT_FIX parkload CSaveLoad::Load | Mac: any unpacked size the block declares is allocated, and a block that is not one is released with delete[] (the block is the temporary allocator's) | Port: a size over kPortMaxUnpackedSave is refused as a block that is not one, and the block goes back to the allocator (Free) | Why: a damaged or crafted park asked for gigabytes, and delete[] on the allocator's block corrupts the heap
    if (unpackedSize == 0 || unpackedSize > kPortMaxUnpackedSave) {
        TemporaryAllocator().Free(packed);
        mError = kErrorEmptyOrBad;
        return 0;
    }
    uint8_t* unpacked = TemporaryAllocator().Allocate(unpackedSize);
    if (unpacked == nullptr) {
        TemporaryAllocator().Free(packed);
        mError = kErrorNoMemory;
        return 0;
    }
    // TPW_PORT_FIX parkload CSaveLoad::Load | Mac: unpacks with zlib told the input is 0xc0000000 bytes long, and goes on whatever the unpacking answers | Port: unpacks only the bytes read into exactly the declared size (LbZLib_PortMemDecompressChecked), and a block that does not unpack so fails the load (6) | Why: a damaged or crafted park (a downloaded one) was inflated past its buffer, or loaded half unpacked
    if (LbZLib_PortMemDecompressChecked(packed, static_cast<uint32_t>(remaining), unpacked, unpackedSize) != unpackedSize) {
        TemporaryAllocator().Free(packed);
        std::fprintf(stderr, "port: the park is cut short or damaged; it was not loaded\n"); // TPW_PORT_FIX truncsave (the line in the log)
        TemporaryAllocator().Free(unpacked);
        mError = kErrorEmptyOrBad;
        return 0;
    }
    TemporaryAllocator().Free(packed);
    // TPW_PORT_FIX v5L27 CSaveLoad::Load | Mac: reads every park in the current format | Port: notes a park an early port build wrote, for the readers of its modules | Why: see gPortEarlySave in SaveLoad.h
    gPortEarlySave = PortIsEarlySave(unpacked, unpackedSize);
    if (gPortEarlySave) std::fprintf(stderr, "port: the park was written by an early port build; reading it in that format\n");
    // TPW_PORT_FIX heldpark CSaveLoad::Load | Mac: reads the modules of a park whose ride records need a ride type the game has not got, and faults restoring the track rides' cars | Port: such a park is refused before any module is read, as LoadHeader refuses one whose ride record needs a missing ride (kErrorMissingRides; the player is told, and a park the player is put in is held) | Why: see gPortMissingRideType in SaveLoad.h
    if (type != kLoadOnline) {
        const savedrides::Missing missing = PortMissingSavedRideType(unpacked, unpackedSize);
        if (missing.type != 0) {
            std::fprintf(stderr, "port: the park needs ride type %u (ride %u), which this game has not got; it was not loaded\n",
                         missing.type, missing.slot);
            gPortMissingRideType = missing.type;
            gPortEarlySave = false;
            TemporaryAllocator().Free(unpacked);
            mError = kErrorMissingRides;
            return 0;
        }
    }

    // In the arena: BMP_Load's chunks keep the file's address in a 32-bit field (the Mac's file object was on the stack).
    tpw::ArenaHeld<bfl::FileSystem::CMemFile> held;
    bfl::FileSystem::CMemFile& memory = *held;
    if (!memory.Open(unpackedSize).Succeeded()) {
        TemporaryAllocator().Free(unpacked);
        mError = kErrorNoMemory;
        return 0;
    }
    if (memory.Write(unpacked, unpackedSize) < 0) {
        TemporaryAllocator().Free(unpacked);
        memory.Close();
        mError = kErrorMemoryWrite;
        return 0;
    }
    memory.Seek(0, 0);
    TemporaryAllocator().Free(unpacked);
    if (type != kLoadOnline) PreLoadOperations();
    serialise::gPortReadWatch = {true, false}; // TPW_PORT_FIX parkload CSaveLoad::Load | Mac: LoadModules' answer alone decides | Port: a failed LOADVAR or LOADVARSTRUCT while it runs fails the load too | Why: see serialise::PortReadWatch (include/Serialise.h)
    int32_t loaded = LoadModules(memory, type);
    if (serialise::gPortReadWatch.failed) loaded = 0;
    serialise::gPortReadWatch = {};
    gPortEarlySave = false;
    file.Close();
    memory.Close();
    // TPW_PORT_FIX thinglist CSaveLoad::Load | Mac: none | Port: a park refused for its list of things leaves a world with no things in it and nobody subscribed to messages, and nothing is set up from it; the park is held, so the game goes back to the menu | Why: the list was linked only up to the number that is past the table, so the park's offices and most of its people are missing
    if (gPortBadThingList) {
        std::fprintf(stderr, "port: the park names a thing past the %d this game has room for; it was not loaded\n", static_cast<int>(gThingTableLimit));
        gGameWorld->InitThingHeap();
        if (gMessageCentre != nullptr)
            for (CSubscriptionHeader& header : gMessageCentre->mSubscriptions) header.mTree.clear();
        mError = kErrorEmptyOrBad;
        return 0;
    }
    if (type != kLoadOnline) PostLoadOperations();
    if (loaded == 0) {
        GAME_ASSERTMSG(0, "Loading failed.  System state now (possibly) inconsistent.");
        mError = kErrorEmptyOrBad;
        return 0;
    }
    CTRACE(kTraceSaveLoad, "Loaded savegame: %s", path);
    return 1;
}

// SaveLoad.cpp (main app), unit v51006: CSaveLoad::SaveHeader (0x10159a08), PostLoadOperations (0x101588c4) and PreLoadOperations
// (0x101587e4).

namespace {
// TPW_PORT_FIX mods CloseTpiShutCells | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiObstacleShut.h): in one of the mod's worlds, the quads of the level's copy (gHeightfieldCopy) under the cells an obstacle that clears (Arabian Nights' rock and cliff, their nodes named "tpishut X Y W H M") closed are hidden again, as the converted level has them | Why: see CSaveLoad::PreLoadOperations, below
void CloseTpiShutCells() {
    if (!tpw::TpiWorldInPlay() || gHeightfieldHeader == nullptr || gHeightfieldCopy == nullptr) return;
    sHField* level = gHeightfieldCopy;
    const uint32_t width = level->mF18[0], height = level->mF18[1];
    tag_sNode* nodes = gHeightfieldHeader->mNodes.get();
    for (uint16_t i = 0; nodes != nullptr && i < gHeightfieldHeader->mNodeCount; ++i) {
        tpw::TpiTunnelTop top;
        if (tpw::TpiParseTunnelTop(nodes[i].mName.get(), top)) {
            // RestoreHFieldDataFromCopy restores quads only. Restore the live roof heights here too, before the
            // map, saved objects and walkers are reconstructed for a second park in this same level.
            if (gHeightfieldHeader->mHField.get() != nullptr) {
                auto* live = gHeightfieldHeader->mHField.get();
                if (tpw::TpiTunnelTopHeights(top, false, width, height, live->mHeights.get(), level->mHeights.get()))
                    DetermineHFieldFlatness(gHeightfieldHeader);
                if (gei_HField != nullptr && gei_HField->mF00 == live && gei_HField->mF12970 != nullptr)
                    tpw::TpiTunnelTopHeights(top, false, width, height, static_cast<float*>(gei_HField->mF12970), level->mHeights.get());
            }
            tpw::gTpiTunnelTopField = nullptr;
            tpw::gTpiTunnelTopOpen = false;
            tpw::gTpiTunnelTopPrepared = false;
            for (int y = top.ty; y < top.ty + top.th && uint32_t(y) < height; ++y)
                for (int x = top.tx; x < top.tx + top.tw && uint32_t(x) < width; ++x) {
                    auto& quad = level->mQuads.get()[x + uint32_t(y) * width];
                    quad.mF00 = uint16_t((quad.mF00 & ~1u) | (tpw::TpiTunnelTopWasHidden(top, x, y) ? 1u : 0u));
                }
        }
        tpw::TpiShut shut;
        if (!tpw::TpiParseShut(nodes[i].mName.get(), shut) || !shut.masked) continue;
        for (int32_t y = shut.y; y < shut.y + shut.h; ++y)
            for (int32_t x = shut.x; x < shut.x + shut.w; ++x)
                if (tpw::TpiShutHides(shut, x, y) && static_cast<uint32_t>(x) < width && static_cast<uint32_t>(y) < height)
                    level->mQuads.get()[static_cast<uint32_t>(x) + static_cast<uint32_t>(y) * width].mF00 |= 1u;
    }
}
}  // namespace

// Clears the world before a park is read: the height field, the map, the cell system, the engine objects, the things, the ride in
// first person, the bitmaps, the coasters, the particle system, the advisor (0) and the user interface.
void CSaveLoad::PreLoadOperations() {
    // TPW_PORT_FIX mods CSaveLoad::PreLoadOperations | Mac: (none: the level's copy is never changed) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, before the height field is restored from the level's copy, the quads Arabian Nights' rock and cliff closed are hidden in it again (CloseTpiShutCells, include/TpiObstacleShut.h) | Why: EngineTick1 shows those quads in the copy once the park buys the rock's or the cliff's land (TpiShowShutObstacles), so a park loaded afterwards, whose rock may stand, would otherwise start from them shown and have its saved closed cells made land by RepairTpiHiddenCells; the park's land then opens them again if it owns it; off, or an original world, the Mac's
    CloseTpiShutCells();
    RestoreLevelHeightfield();
    gGameWorld->GetMap()->DeleteMapInEngine();
    LLCC_ResetMap(0x80, 0x80);
    gGameWorld->DeleteEngineObjects();
    gGameWorld->DeleteAllThings();
    gGameWorld->InitThingHeap();
    StopRidingRideIn1stPerson();
    BMP_FreeAll();
    DestroyCoasterInstances();
    RSSE_Close();
    ADV_Kill(0);
    gUIInterface.PreLevelLoad();
}

namespace {
// TPW_PORT_FIX balloonpop PopLostBalloons | Mac: no such pass | Port: sends the lost balloons a park keeps to the pop command | Why: see CSaveLoad::PostLoadOperations, below; contributed by samueleagle91 (tpw-port PR #60)
// What CPerson::MakeBalloonPop (src/game/people/Person.cpp) does with a balloon a visitor loses, for each script of the
// balloon sprite set (10) that no visitor holds and whose next code word lies outside the script code: it goes to the pop
// command (0x1029fd84), where it fades out and ends.
void PopLostBalloons() {
    if (!gPortScriptCode) return;
    std::vector<bool> held(static_cast<size_t>(gScriptTableSize), false);
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        const CThing* thing = static_cast<const CThing*>(entry->mThing);
        if (thing == nullptr || thing->mKind != 1) continue;   // a visitor (CPerson): the balloon's handle at +0x210
        int32_t handle;
        std::memcpy(&handle, reinterpret_cast<const uint8_t*>(thing) + 0x210, sizeof handle);
        if (handle > 0 && handle < gScriptTableSize) held[static_cast<size_t>(handle)] = true;
    }
    const uint32_t codeBytes = static_cast<uint32_t>(gScriptCodeWordsEnd - gScriptCodeWords) * 4u;
    for (int32_t handle = 1; handle < gScriptTableSize; ++handle) {
        const tagSCRIPT* script = static_cast<Ptr32<tagSCRIPT>*>(gScriptTable)[handle];
        if (script == nullptr || held[static_cast<size_t>(handle)] || script->mVars[10] != 10) continue;
        if (script->mCodeBase + static_cast<uint32_t>(script->mPos) * 4u - kScriptCodeAddress < codeBytes) continue;
        ESP_ForceGoto(handle, ScriptCodeAt(0x1029fd84u));
    }
}
}  // namespace

namespace {
// TPW_PORT_FIX researchmsg MoveFinishedResearchOn | Mac: no such pass | Port: moves each research category on from a finished project | Why: see CSaveLoad::PostLoadOperations, below; contributed by samueleagle91 (tpw-port PR #57)
// What ResearchPanelCategoryComplete (src/game/ui/ui_researchPanel.cpp) does for each research category when told it is
// complete: a category whose current project is finished moves on to its next one.
void MoveFinishedResearchOn() {
    CResearchLab* lab = gGameWorld->GetResearchLab();
    if (lab == nullptr) return;
    for (int32_t category = 0; category < static_cast<int32_t>(std::size(lab->mCategories)); ++category) {
        const ResearchCat cat = static_cast<ResearchCat>(category);
        if (lab->mCategories[category].mF08 >= 0 && !lab->IsCategoryActive(cat)) lab->NextProject(cat);
    }
}
}  // namespace

namespace tpw {
// TPW_PORT_FIX newrides AddResearchForNewRides | Mac: no such pass | Port: outside the TPI Worlds mod's worlds, gives each ride of the database that has no research project what CResearchLab::SetupProjects gives it when a park starts | Why: see CSaveLoad::PostLoadOperations, below; contributed by samueleagle91 (tpw-port PR #129)
// A park's research projects are set up once, when it starts, from the rides the database has then (CResearchLab::Init); a
// ride switched on later (the Gold Edition's, or a mod's) has none. SetupProjects' own steps for each such ride: its project
// (SetupProject: a ride whose research costs nothing is made available at once), else its first upgrade level that research
// costs (SetupStatUpgrade: the levels before it that cost nothing are made available), in the next free slot. A ride the park
// set up before has a project in the list (a finished one stays), or nothing left that SetupProjects would add, so it is left
// as it is. A category with nothing left to research then takes a new project of its own, as NextProject picks one. In one
// of the TPI Worlds mod's worlds the research is RepairTpiResearch's, which runs just before, so this pass leaves it alone.
void AddResearchForNewRides() {
    CResearchLab* lab = gGameWorld->GetResearchLab();
    if (lab == nullptr || tpw::TpiWorldInPlay()) return;
    const int32_t before = lab->mProjectCount;
    for (RideInfo* ride = gRideDatabase.GetFirstRide(); ride != nullptr; ride = gRideDatabase.GetNextRide()) {
        if (ride->mLoadFailed != 0 || ride->mUIType >= 4) continue;
        bool known = false;
        for (int32_t i = 0; i < lab->mProjectCount && !known; ++i) known = lab->mProjects[i].mObjectId == ride->mId;
        if (known || lab->mProjectCount >= static_cast<int32_t>(std::size(lab->mProjects))) continue;
        CResearchProject* project = &lab->mProjects[lab->mProjectCount];
        bool added = project->SetupProject(ride) != 0;
        if (!added) added = project->SetupStatUpgrade(ride) != 0;
        if (!added) continue;
        if (lab->mBestProject < 0 || project->mScore > lab->mProjects[lab->mBestProject].mScore) lab->mBestProject = lab->mProjectCount;
        lab->mProjectCount = lab->mProjectCount + 1;
    }
    if (lab->mProjectCount == before) return;
    std::fprintf(stderr, "port: %d research projects added for rides this park did not have when it began\n", lab->mProjectCount - before);
    for (int32_t category = 0; category < static_cast<int32_t>(std::size(lab->mCategories)); ++category) {
        if (lab->mCategories[category].mF08 < 0) lab->NextProject(static_cast<ResearchCat>(category));
    }
}
}  // namespace tpw

namespace {
// TPW_PORT_FIX mods RepairPs1Rides | Mac: no such pass | Port: TPW_MOD_HOOK ps1_save_repair: moves the doors of the ps1-rides mod's rides whose saved entry and exit cells are not their record's | Why: see CSaveLoad::PostLoadOperations, below
// The map's cells as include/Ps1SaveRepair.h's grid: the world's map cells by their 1 based id, changed as the cell
// system changes them, with no cost, no cell system state and no ride deleted (CMapCell::Modify's 0x87 and ModifyType
// are not used); each cell whose type changes gets a new time stamp, as CalculateNeighbours gives a queue cell that
// becomes a path. Each cell it changes is kept in mTouched, for Redraw.
struct Ps1RepairGrid {
    using MapId = tag_IDX_TYPE<IDXTYPEUniqueNameMapId, uint16_t>;
    std::vector<uint16_t> mTouched;
    static CMapCell* Cell(uint16_t id) { return &gGameWorld->mMapCells[id - 1]; }
    static void Stamp(uint16_t id) {
        CMap* map = gGameWorld->GetMap();
        MapId cell;
        cell.mIndex = id;
        map->SetTimeStamp(map->MakeNewTimeStamp(), cell);
    }
    void Touch(uint16_t id) {
        if (std::find(mTouched.begin(), mTouched.end(), id) == mTouched.end()) mTouched.push_back(id);
    }
    void SetType(uint16_t id, int32_t type) {
        Touch(id);
        CMapCell* cell = Cell(id);
        if (static_cast<int32_t>(cell->mType) == type) return;
        cell->mType = static_cast<CELL_MODES>(type);
        Stamp(id);
    }

    uint16_t Step(uint16_t id, uint8_t dir) const {
        int32_t x = static_cast<int32_t>((id - 1u) & 0x7f), y = static_cast<int32_t>((id - 1u) >> 7);
        if ((dir & (1 | 2 | 0x80)) != 0) --y;
        if ((dir & (0x10 | 8 | 0x20)) != 0) ++y;
        if ((dir & (4 | 2 | 8)) != 0) ++x;
        if ((dir & (0x40 | 0x20 | 0x80)) != 0) --x;
        if (CMap::IsXYValid(x, y) == 0) return 0;
        return static_cast<uint16_t>(x + (y << 7) + 1);
    }
    int32_t Type(uint16_t id) const { return static_cast<int32_t>(Cell(id)->mType); }
    uint8_t Links(uint16_t id) const { return Cell(id)->GetNeighbours(); }
    uint8_t Direction(uint16_t id) const { return Cell(id)->GetDirection(); }
    uint16_t Parent(uint16_t id) const { return Cell(id)->mParentID; }
    bool Plain(uint16_t id) const { return Cell(id)->GetTrackCellEquiv()->IsTrack() == 0; }
    bool Free(uint16_t id) const {
        const CMapCell* cell = Cell(id);
        return static_cast<int32_t>(cell->mType) == ps1repair::kGrass && cell->mParentID == 0 && (cell->mFlags & 0x160) == 0 &&
               Plain(id);
    }
    void SetDoor(uint16_t id, int32_t type, uint8_t out) {
        SetType(id, type);
        Cell(id)->RemoveNeighbour(0xff);
        Cell(id)->ModifyDirection(out);
    }
    void SetBody(uint16_t id) {
        SetType(id, ps1repair::kRide);
        Cell(id)->RemoveNeighbour(0xff);
        Cell(id)->ModifyDirection(0);
    }
    void Unlink(uint16_t id, uint8_t mask) {
        Touch(id);
        Cell(id)->RemoveNeighbour(mask);
    }
    void Link(uint16_t id, uint8_t mask) {
        Touch(id);
        Cell(id)->ModifyNeighbours(mask);
    }
    // A queue cell as LLCR_PlaceRideBlock makes the one in front of a ride's entrance.
    void SetQueue(uint16_t id, uint8_t dir, uint16_t parent, bool front) {
        CMapCell* cell = Cell(id);
        SetType(id, ps1repair::kQueue);
        cell->RemoveNeighbour(0xff);
        cell->ModifyDirection(dir);
        MapId owner;
        owner.mIndex = parent;
        cell->ModifyParentID(owner);
        if (front) cell->SetFlag(0x20);
    }
    // A path as JoinQueueCell (src/game/park/LLCellRide.cpp) makes one: joined by CalculateNeighbours of mode 1, and its
    // path neighbours recalculated.
    void MakePath(uint16_t id) {
        CMapCell* cell = Cell(id);
        SetType(id, ps1repair::kPath);
        MapId none;
        none.mIndex = 0;
        cell->ModifyParentID(none);
        cell->CalculateNeighbours(static_cast<CELL_MODES>(1), 0, 0, true);
        for (uint8_t dir : ps1repair::kStraight) {
            if ((cell->GetNeighbours() & dir) == 0) continue;
            const uint16_t next = Step(id, dir);
            if (next == 0 || Type(next) != ps1repair::kPath) continue;
            Touch(next);
            Cell(next)->CalculateNeighbours(static_cast<CELL_MODES>(1), 0, 0, true);
        }
    }
    void SetEdgeFlag(uint16_t id, bool on) {
        if (on) Cell(id)->SetFlag(0x20);
        else Cell(id)->UnSetFlag(0x20);
    }
    // Each changed cell drawn again as the cell system draws a cell it changes (CMapCell::SetHFieldTile): its tile data
    // from its new type and links, its queue mesh (if any) destroyed, and a new one made if it is now a queue cell.
    void Redraw() {
        for (uint16_t id : mTouched) Cell(id)->SetHFieldTile();
        mTouched.clear();
    }
};

// Each ride of the mod that switched the hook on (gPs1SaveRepairRides) with a queue, whose saved entry and exit cells are
// not the ones its record gives at its place and rotation, has its doors moved (RepairPs1RideDoors), and its queue counted
// again (RecalculateBackOfQueue, which also has the visitors in it look at the queue again, as after the player edits it).
void RepairPs1Rides() {
    if (!gModPs1SaveRepair || gPs1SaveRepairRides.empty()) return;
    Ps1RepairGrid grid;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        if ((object->mFlags & 8) == 0) continue;
        const RideInfo* info = object->GetDBInfo();
        if (info == nullptr) continue;
        const std::string key = RideBadgeKey(info->mFolder);
        bool mine = false;
        for (const std::string& ride : gPs1SaveRepairRides) mine = mine || ride == key;
        if (!mine) continue;
        ps1repair::Doors want;
        if (!ps1repair::DoorsFor(object->mF30, object->mRotation, info->mEntryX, info->mEntryY, info->mEntryFlag, info->mExitX,
                                 info->mExitY, info->mExitFlag, &want))
            continue;
        if (object->mF32 == want.entrance.cell && object->mF34 == want.exit.cell) continue;
        if (object->mF32 == 0 || object->mF34 == 0) continue;
        const uint16_t parent = grid.Parent(object->mF32);
        const ps1repair::Result result = ps1repair::RepairPs1RideDoors(grid, parent, object->mF32, object->mF34, want);
        if (result.outcome != ps1repair::Outcome::kRepaired) {
            grid.Redraw();
            std::fprintf(stderr, "port: ps1-rides: %s at rotation %d keeps its doors (not a ride the repair knows)\n", key.c_str(),
                         static_cast<int>(object->mRotation));
            continue;
        }
        grid.Redraw();
        object->mF32 = want.entrance.cell;
        object->mF34 = want.exit.cell;
        object->RecalculateBackOfQueue();
        std::fprintf(stderr,
                     "port: ps1-rides: %s at rotation %d: doors moved, %d queue cells now paths, %d cells laid, queue %s, exit %s\n",
                     key.c_str(), static_cast<int>(object->mRotation), static_cast<int>(result.oldQueueCells),
                     static_cast<int>(result.laidCells), result.queueJoined ? "joined" : "to be built",
                     result.exitJoined ? "joined" : "to be built");
    }
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiHiddenCells | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, each map cell the park file keeps with the hidden quad's mode while the level's own quad (gHeightfieldCopy) is shown, belonging to nothing, gets that quad back (SetHeightfieldTexture's copy tile 0x37) and is reset as a new park resets it (CMapCell::Reset, its tile drawn again), keeping its saved flag 0x40, with its track cell when that has the hidden quad's mode | Why: see CSaveLoad::PostLoadOperations, below
// Each cell it resets gets a new time stamp, as the cell system's own changes do; the count goes to the log.
void RepairTpiHiddenCells() {
    if (!tpw::TpiWorldInPlay()) return;
    const sHField* level = gHeightfieldCopy;
    if (gHeightfieldHeader == nullptr || level == nullptr) return;
    const uint32_t width = level->mF18[0], height = level->mF18[1];
    CMap* map = gGameWorld->GetMap();
    int32_t mapCells = 0, trackCells = 0;
    for (uint32_t index = 0; index < 0x4000u; ++index) {
        const int32_t x = static_cast<int32_t>(index & 0x7fu), y = static_cast<int32_t>(index >> 7);
        if (static_cast<uint32_t>(x) >= width || static_cast<uint32_t>(y) >= height) continue;
        const bool levelShows = (level->mQuads.get()[static_cast<uint32_t>(x) + static_cast<uint32_t>(y) * width].mF00 & 1) == 0;
        if (!levelShows) continue;
        CMapCell* cell = &gGameWorld->mMapCells[index];
        CTrackCell* track = &gGameWorld->mTrackCells[index];
        bool changed = false;
        if (tpw::TpiStaleHiddenMapCell(static_cast<int32_t>(cell->mType), cell->mStatusFlags, cell->mParentID, cell->mFlags,
                                       levelShows)) {
            const uint16_t saved = cell->mFlags;
            SetHeightfieldTexture(gHeightfieldHeader, &gExtraTextureTable, x, y, 0, 0x37, 0);
            cell->Reset(true);
            cell->mFlags = tpw::TpiRepairedFlags(saved, cell->mFlags);
            ++mapCells;
            changed = true;
        }
        if (tpw::TpiStaleHiddenTrackCell(static_cast<int32_t>(track->mType), track->mParentID, HFieldCellStatus(x, y) != 0)) {
            track->Reset();
            ++trackCells;
            changed = true;
        }
        if (!changed) continue;
        tag_IDX_TYPE<IDXTYPEUniqueNameMapId, uint16_t> id;
        id.mIndex = static_cast<uint16_t>(index + 1u);
        map->SetTimeStamp(map->MakeNewTimeStamp(), id);
    }
    if (mapCells != 0 || trackCells != 0)
        SamsUtilities::UDebug("port: tpi-worlds: %d map cells and %d track cells saved with a hidden quad's mode reset as land",
                              static_cast<int>(mapCells), static_cast<int>(trackCells));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiWalkways | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, the level's attribute map is read again (LoadLevelAttributeMap, into the cells' attribute bytes, which are then put back as saved), and each map cell whose level attribute is 0x80 alone over a quad the level hides (gHeightfieldCopy), a bridge's walkway since converter 16 or a tunnel's since 17, that belongs to nothing and holds land, a path or a hidden quad's mode 2, 5 or 7, becomes a footbridge cell as in a new park (except the Arabian tunnel's route cells under its cleared top, which are the top's ground): a path is deleted first (CMapCell::Delete, its links cut both ways), the quad is the level's again (SetHeightfieldTexture's copy tile 0x37), the cell takes the level's attribute and is reset (CMapCell::Reset: mode 0x1e), keeping its saved flag 0x40, and its track cell, when it belongs to nothing and is no hoarding post (a post, type 0x19, stays: tpw::TpiWalkwayTrackToReset), too (mode 7) | Why: see CSaveLoad::PostLoadOperations, below
// Each cell it changes gets a new time stamp, as the cell system's own changes do; the count goes to the log.
void RepairTpiWalkways() {
    if (!tpw::TpiWorldInPlay()) return;
    const sHField* levelField = gHeightfieldCopy;
    if (gHeightfieldHeader == nullptr || levelField == nullptr) return;
    const uint32_t width = levelField->mF18[0], height = levelField->mF18[1];
    std::vector<uint8_t> saved(0x4000), level(0x4000);
    for (uint32_t index = 0; index < 0x4000u; ++index) saved[index] = gGameWorld->mMapCells[index].mStatusFlags;
    const bool read = LoadLevelAttributeMap();
    for (uint32_t index = 0; index < 0x4000u; ++index) {
        level[index] = gGameWorld->mMapCells[index].mStatusFlags;
        gGameWorld->mMapCells[index].mStatusFlags = saved[index];
    }
    if (!read) return;
    CMap* map = gGameWorld->GetMap();
    int32_t made = 0, paths = 0;
    for (uint32_t index = 0; index < 0x4000u; ++index) {
        const int32_t x = static_cast<int32_t>(index & 0x7fu), y = static_cast<int32_t>(index >> 7);
        if (static_cast<uint32_t>(x) >= width || static_cast<uint32_t>(y) >= height) continue;
        const bool levelHides = (levelField->mQuads.get()[static_cast<uint32_t>(x) + static_cast<uint32_t>(y) * width].mF00 & 1) != 0;
        CMapCell* cell = &gGameWorld->mMapCells[index];
        // The Arabian tunnel's route under its cleared top is the top's ground, the route kept apart (include/TpiTunnelTop.h).
        if (tpw::TpiTunnelCovered(static_cast<uint16_t>(index + 1u))) continue;
        if (!tpw::TpiWalkwayToFootbridge(static_cast<int32_t>(cell->mType), level[index], cell->mParentID, levelHides)) continue;
        const uint16_t saved = cell->mFlags;
        if (static_cast<int32_t>(cell->mType) == 1) {
            cell->mFlags = static_cast<uint16_t>(cell->mFlags & ~0x20u);
            cell->Delete(0, 0);
            ++paths;
        }
        SetHeightfieldTexture(gHeightfieldHeader, &gExtraTextureTable, x, y, 0, 0x37, 0);
        cell->mStatusFlags = level[index];
        cell->Reset(true);
        cell->mFlags = tpw::TpiRepairedFlags(saved, cell->mFlags);
        CTrackCell* track = &gGameWorld->mTrackCells[index];
        // A hoarding post on the walkway stays a post: reset, the fence's walk round the park (LLCC_BuildHoardingDB) would never end.
        if (tpw::TpiWalkwayTrackToReset(static_cast<int32_t>(track->mType), track->mParentID)) track->Reset();
        ++made;
        tag_IDX_TYPE<IDXTYPEUniqueNameMapId, uint16_t> id;
        id.mIndex = static_cast<uint16_t>(index + 1u);
        map->SetTimeStamp(map->MakeNewTimeStamp(), id);
    }
    if (made != 0)
        SamsUtilities::UDebug("port: tpi-worlds: %d bridge walkway cells (%d of them path) made footbridge cells", static_cast<int>(made),
                              static_cast<int>(paths));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiLostHoardingPosts | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, each hoarding post a park saved after a 0.5.5 load reset it (a footbridge cell's track cell with no parent that is no post, whose three block cells, type 0xc, still name it) is a post again (type 0x19): linked to the posts beside it that are linked back (mHoardingNeighbours), headed on along the fence, the bridge flag, the overlap counter of its shape, its tile set again (SetHFieldTile, the hoarding links read), and a new time stamp | Why: see CSaveLoad::PostLoadOperations, below
// The count goes to the log.
void RepairTpiLostHoardingPosts() {
    if (!tpw::TpiWorldInPlay()) return;
    const sHField* levelField = gHeightfieldCopy;
    if (levelField == nullptr) return;
    const int32_t width = static_cast<int32_t>(levelField->mF18[0]), height = static_cast<int32_t>(levelField->mF18[1]);
    const int32_t side = tpw::kTpiHoardingGrid;
    std::vector<tpw::TpiHoardingCell> cells(static_cast<size_t>(side * side));
    for (int32_t index = 0; index < side * side; ++index) {
        const CTrackCell& track = gGameWorld->mTrackCells[index];
        cells[index] = {static_cast<int32_t>(track.mType), track.mParentID, track.mHoardingNeighbours, track.mDirection, track.mFlags,
                        track.mOverlapCounter, static_cast<int32_t>(gGameWorld->mMapCells[index].mType) == 0x1e};
    }
    std::vector<int32_t> restored;
    if (tpw::TpiRestoreLostHoardingPosts(cells.data(), width < side ? width : side, height < side ? height : side, &restored) == 0) return;
    CMap* map = gGameWorld->GetMap();
    const uint8_t hoardingLinks = gLLCC4818;
    gLLCC4818 = 1;
    for (int32_t index : restored) {
        CTrackCell* track = &gGameWorld->mTrackCells[index];
        const tpw::TpiHoardingCell& cell = cells[index];
        track->mType = static_cast<CELL_MODES>(cell.type);
        track->mNeighbours = 0;
        track->mHoardingNeighbours = cell.hoarding;
        track->mDirection = cell.direction;
        track->mFlags = cell.flags;
        track->mOverlapCounter = cell.overlap;
        track->SetHFieldTile();
        tag_IDX_TYPE<IDXTYPEUniqueNameMapId, uint16_t> id;
        id.mIndex = static_cast<uint16_t>(index + 1);
        map->SetTimeStamp(map->MakeNewTimeStamp(), id);
    }
    gLLCC4818 = hoardingLinks;
    SamsUtilities::UDebug("port: tpi-worlds: %d hoarding posts lost over the walkways put back in the park's fence", static_cast<int>(restored.size()));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiShops | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, each shop type's control whose saved RipOffOK is below its record's gets the record's, and each placed shop whose record says Info.IsChoosable but was built without flag 4 gets it, its state 3 becoming the normal state | Why: see CSaveLoad::PostLoadOperations, below
// The counts go to the log.
void RepairTpiShops() {
    if (!tpw::TpiWorldInPlay()) return;
    CControlManager* controls = gGameWorld->GetControlManager();
    int32_t raised = 0, choosable = 0;
    for (RideInfo* ride = gRideDatabase.GetFirstRide(); ride != nullptr; ride = gRideDatabase.GetNextRide()) {
        ObjectControl* control = controls->GetObjectControl(tag_IDX_TYPE<IDXTYPEUniqueNameObjectId, uint16_t>{ride->mId}, 1);
        if (control == nullptr) continue;
        const int32_t repaired = tpw::TpiRepairedRipOffOK(control->mRipOffOK, ride->Value(kRideSlot_RipOffOK).mInteger,
                                                          ride->Value(kRideSlot_WhichUIType).mInteger);
        if (repaired == control->mRipOffOK) continue;
        control->mRipOffOK = repaired;
        ++raised;
    }
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        const RideInfo* info = object->GetDBInfo();
        if (info == nullptr ||
            !tpw::TpiShopToMakeChoosable(object->mFlags, info->Value(kRideSlot_IsChoosable).mInteger,
                                         info->Value(kRideSlot_WhichUIType).mInteger))
            continue;
        object->mFlags = static_cast<uint16_t>(object->mFlags | 4u);
        const int32_t state = tpw::TpiRepairedShopState(static_cast<int32_t>(object->mState));
        if (state != static_cast<int32_t>(object->mState)) object->SetState(static_cast<CObject::ObjectState>(state));
        ++choosable;
    }
    if (raised != 0 || choosable != 0)
        SamsUtilities::UDebug("port: tpi-worlds: %d shop types' RipOffOK raised to their records', %d placed shops made choosable",
                              static_cast<int>(raised), static_cast<int>(choosable));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiResearch | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, the control of each type whose record has no research cost, saved unavailable or named by a research project, is made again from its record (CheckAllControlsInitialised's values, available, the park's count and first build turn kept), each research project (not a statistics upgrade, upgrade level 0) whose type's record now has no research cost goes to the type of its category with its score as research cost and no project, keeping its progress (a finished one making that type available), the park's counts of the two types becoming those of their placed objects, and each type with a research cost, no project and no availability gets a new project (CResearchProject::SetupProject) | Why: see CSaveLoad::PostLoadOperations, below
using TpiObjectIdTag = tag_IDX_TYPE<IDXTYPEUniqueNameObjectId, uint16_t>;

// The types RepairTpiResearch reads: each with a research cost (and its record), each without, and the research projects (their
// indexes in the lab and their types) whose type's record now has no research cost.
struct TpiResearchState {
    std::vector<tpw::TpiResearchType> types;
    std::vector<const RideInfo*> records, freeTypes;
    std::vector<int32_t> stale;
    std::vector<uint16_t> staleTypes;
};

TpiResearchState ReadTpiResearch(const CResearchLab* lab) {
    TpiResearchState state;
    for (RideInfo* ride = gRideDatabase.GetFirstRide(); ride != nullptr; ride = gRideDatabase.GetNextRide()) {
        if (ride->mLoadFailed != 0 || ride->mUIType >= 4) continue;
        const int32_t cost = ride->Value(kRideSlot_Upgrades_CostOfResearch).mInteger;
        if (cost == 0) {
            state.freeTypes.push_back(ride);
            continue;
        }
        state.types.push_back({ride->mId, cost, ride->Value(kRideSlot_Category).mInteger, false});
        state.records.push_back(ride);
    }
    if (lab == nullptr) return state;
    for (int32_t i = 0; i < lab->mProjectCount; ++i) {
        const CResearchProject& project = lab->mProjects[i];
        if (project.mUpgradeLevel != 0) continue;
        for (tpw::TpiResearchType& type : state.types)
            if (type.id == project.mObjectId) type.hasProject = true;
        const RideInfo* record = gRideDatabase.GetRideInfo(TpiObjectIdTag{project.mObjectId});
        if (record == nullptr || record->mLoadFailed != 0 || record->mUIType >= 4 ||
            !tpw::TpiStaleResearchProject(project.mUpgradeLevel, record->Value(kRideSlot_Upgrades_CostOfResearch).mInteger))
            continue;
        state.stale.push_back(i);
        state.staleTypes.push_back(project.mObjectId);
    }
    return state;
}

// The type each stale project goes to (an index in state.types, or -1), in the lab's order, each type taken counted as having one.
std::vector<int32_t> TpiStaleProjectOwners(TpiResearchState& state, const CResearchLab* lab) {
    std::vector<int32_t> owners;
    for (int32_t i : state.stale) {
        const CResearchProject& project = lab->mProjects[i];
        const int32_t owner = tpw::TpiStaleProjectOwner(state.types.data(), static_cast<int32_t>(state.types.size()), project.mCategory,
                                                        project.mScore);
        if (owner >= 0) state.types[owner].hasProject = true;
        owners.push_back(owner);
    }
    return owners;
}

// Sets the park's count of each of the two types (ObjectControl::mNumberInPark) to its placed objects', the new type taking the
// old one's first build turn when it has none and objects of it are placed.
void RecountTpiPlacedTypes(CControlManager* controls, uint16_t oldType, uint16_t newType) {
    int32_t oldCount = 0, newCount = 0;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        const uint16_t type = reinterpret_cast<CObject*>(thing)->mObjectType;
        if (type == oldType) ++oldCount;
        if (type == newType) ++newCount;
    }
    ObjectControl* oldControl = controls->GetObjectControl(TpiObjectIdTag{oldType}, 1);
    ObjectControl* newControl = controls->GetObjectControl(TpiObjectIdTag{newType}, 1);
    if (oldControl != nullptr) oldControl->mNumberInPark = oldCount;
    if (newControl == nullptr) return;
    newControl->mNumberInPark = newCount;
    if (oldControl != nullptr && newCount != 0 && newControl->mFirstBuiltTurn == 0) newControl->mFirstBuiltTurn = oldControl->mFirstBuiltTurn;
}

// Runs once every type has a control (CheckAllControlsInitialised). The counts go to the log.
void RepairTpiResearch() {
    if (!tpw::TpiWorldInPlay()) return;
    using ObjectIdTag = TpiObjectIdTag;
    CControlManager* controls = gGameWorld->GetControlManager();
    CResearchLab* lab = gGameWorld->GetResearchLab();
    TpiResearchState state = ReadTpiResearch(lab);
    std::vector<tpw::TpiResearchType>& types = state.types;
    const std::vector<const RideInfo*>& records = state.records;
    const std::vector<uint16_t>& staleTypes = state.staleTypes;
    const int32_t count = static_cast<int32_t>(types.size());
    const std::vector<int32_t> owners = lab != nullptr ? TpiStaleProjectOwners(state, lab) : std::vector<int32_t>{};
    int32_t remade = 0, moved = 0, added = 0;
    for (const RideInfo* ride : state.freeTypes) {
        ObjectControl* control = controls->GetObjectControl(ObjectIdTag{ride->mId}, 1);
        const bool named = std::find(staleTypes.begin(), staleTypes.end(), ride->mId) != staleTypes.end();
        if (control == nullptr || !tpw::TpiFreeTypeControlToRemake(0, control->mAvailable, named)) continue;
        control->mUpgradeCost = ride->Value(kRideSlot_Upgrades_CostOfUpgrade).mInteger;
        control->mFatigueEffect = ride->Value(kRideSlot_FatigueEffect).mInteger;
        control->mRipOffOK = ride->Value(kRideSlot_RipOffOK).mInteger;
        control->mAvailable = 1;
        control->mUpgradesAvailable = 0;
        ++remade;
    }
    for (size_t n = 0; n < state.stale.size(); ++n) {
        CResearchProject& project = lab->mProjects[state.stale[n]];
        const int32_t owner = owners[n];
        if (owner < 0) continue;
        const uint16_t oldType = project.mObjectId;
        project.mObjectId = types[owner].id;
        RecountTpiPlacedTypes(controls, oldType, project.mObjectId);
        if (project.IsProjectCompleted()) {
            ObjectControl* control = controls->GetObjectControl(ObjectIdTag{project.mObjectId}, 1);
            if (control != nullptr) control->mAvailable = 1;
        }
        ++moved;
    }
    for (int32_t i = 0; lab != nullptr && i < count && lab->mProjectCount < static_cast<int32_t>(std::size(lab->mProjects)); ++i) {
        ObjectControl* control = controls->GetObjectControl(ObjectIdTag{types[i].id}, 1);
        if (control == nullptr || !tpw::TpiResearchTypeToAdd(types[i].hasProject, control->mAvailable)) continue;
        CResearchProject& project = lab->mProjects[lab->mProjectCount];
        if (project.SetupProject(records[i]) == 0) continue;
        if (lab->mBestProject < 0 || project.mScore > lab->mProjects[lab->mBestProject].mScore)
            lab->mBestProject = lab->mProjectCount;
        ++lab->mProjectCount;
        types[i].hasProject = true;
        ++added;
    }
    if (remade != 0 || moved != 0 || added != 0)
        SamsUtilities::UDebug("port: tpi-worlds: %d controls of types with no research cost made again from their records, %d research "
                              "projects moved to their types' new ids, %d added",
                              static_cast<int>(remade), static_cast<int>(moved), static_cast<int>(added));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiPlacedTypes | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, each placed object of a type whose research project RepairTpiResearch will move to another type is given that type when its saved flags say what that type's record makes and not what its own type's record now makes (TpiPlacedObjectToRetype), its ride instance (the one the save kept, FLY_RestoreMeshes) given back and made again from that type's record as a new object's is (CObject::UpdateEngine(0)) | Why: see CSaveLoad::PostLoadOperations, below
// The record's object flags that say what an object is, as CObject::CObject sets them (kTpiObjectKindFlags).
uint16_t TpiRecordKindFlags(const RideInfo* ride) {
    uint16_t flags = 0;
    if (ride->Value(kRideSlot_ProvidesRelief).mInteger != 0) flags |= 0x1;
    if (ride->Value(kRideSlot_ChillsYouOut).mInteger != 0) flags |= 0x2;
    if (ride->Value(kRideSlot_ProvidesSecurity).mInteger != 0) flags |= 0x10;
    if (ride->Value(kRideSlot_HoldsLitter).mInteger != 0) flags |= 0x40;
    if (ride->Value(kRideSlot_IsFireworks).mInteger != 0) flags |= 0x80;
    return flags;
}

// Runs once the saved ride instances are back (FLY_RestoreMeshes) and before the engine objects take theirs (RestoreEngineObjects). The
// count goes to the log.
void RepairTpiPlacedTypes() {
    if (!tpw::TpiWorldInPlay()) return;
    const CResearchLab* lab = gGameWorld->GetResearchLab();
    if (lab == nullptr) return;
    TpiResearchState state = ReadTpiResearch(lab);
    const std::vector<int32_t> owners = TpiStaleProjectOwners(state, lab);
    int32_t retyped = 0;
    for (size_t n = 0; n < state.stale.size(); ++n) {
        if (owners[n] < 0) continue;
        const uint16_t oldType = state.staleTypes[n], newType = state.types[owners[n]].id;
        const RideInfo* oldRecord = gRideDatabase.GetRideInfo(TpiObjectIdTag{oldType});
        const RideInfo* newRecord = gRideDatabase.GetRideInfo(TpiObjectIdTag{newType});
        if (oldRecord == nullptr || newRecord == nullptr) continue;
        const uint16_t oldFlags = TpiRecordKindFlags(oldRecord), newFlags = TpiRecordKindFlags(newRecord);
        for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
            CThing* thing = static_cast<CThing*>(entry->mThing);
            if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
            CObject* object = reinterpret_cast<CObject*>(thing);
            if (object->mObjectType != oldType || !tpw::TpiPlacedObjectToRetype(true, object->mFlags, oldFlags, newFlags)) continue;
            object->mObjectType = newType;
            DestroyRideInstance(object->mF1C);
            object->UpdateEngine(0);
            ++retyped;
        }
    }
    if (retyped != 0)
        SamsUtilities::UDebug("port: tpi-worlds: %d placed objects given their types' new ids", static_cast<int>(retyped));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiRideScripts | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, each placed ride whose animation set has an O group and whose saved script has SPECIAL (variable 10) still 0 gets it set, as CObject::CreateRideScript sets it at placement | Why: see CSaveLoad::PostLoadOperations, below
// Each ride's script was saved and read back whole (RSSE_Save, RSSE_Load), so this changes one variable and nothing the
// engine holds; the script reads it on its next tick. The count and each ride's type go to the log.
void RepairTpiRideScripts() {
    if (!tpw::TpiWorldInPlay()) return;
    int32_t started = 0;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        if (object->mF1C == 0 || object->mF1C >= kMaxRideInstances || gRideAnimSets[object->mF1C] == nullptr) continue;
        RSSE_SCRIPT* script = RSSE_GetScriptPointer(static_cast<int32_t>(object->mF20));
        if (script == nullptr || script->mVars.get() == nullptr) continue;
        const uint32_t oGroupFlags = gRideAnimSets[object->mF1C]->mGroups[tpw::kRideAnimKindO].mFlags;
        const int32_t special =
            script->mVarCount > tpw::kRideScriptVarSpecial ? script->mVars.get()[tpw::kRideScriptVarSpecial] : 0;
        if (!tpw::TpiRideScriptToStart(oGroupFlags, script->mVarCount, special)) continue;
        RSSE_Setvar(script, tpw::kRideScriptVarSpecial, 1);
        SamsUtilities::UDebug("port: tpi-worlds: ride %d (type %d) placed before SPECIAL was set at placement: started",
                              static_cast<int>(thing->GetThingId().mIndex), static_cast<int>(object->mObjectType));
        ++started;
    }
    if (started != 0)
        SamsUtilities::UDebug("port: tpi-worlds: %d placed rides' scripts given SPECIAL", static_cast<int>(started));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiBinScripts | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiBins.h): in one of the mod's worlds, each placed litter bin (flag 0x40) whose saved script is not converter 34's is given it (its old script killed with its flies, CObject::CreateRideScript started again), keeping Theme Park Inc's own script's contents up to the bin's capacity; a bin with converter 34's script gets CAPACITY, DIRTY and FIRERISK from the world's TpiBins.sam again | Why: see CSaveLoad::PostLoadOperations, below
// Each bin's script was saved and read back whole (RSSE_Save, RSSE_Load) with the program it was started with, so a park
// saved before converter 34 kept Theme Park Inc's bins (a flies emitter on every use from the first) or converter 33's
// (nothing kept). The new script starts as a placed bin's does: it plays the bin's build animation once, as when it was
// placed. The count goes to the log.
void RepairTpiBinScripts() {
    if (!tpw::TpiWorldInPlay()) return;
    int32_t given = 0;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        if ((object->mFlags & 0x40) == 0 || object->mF20 == 0) continue;
        RSSE_SCRIPT* script = RSSE_GetScriptPointer(static_cast<int32_t>(object->mF20));
        if (script == nullptr || script->mVars.get() == nullptr) continue;
        if (!tpw::TpiBinNeedsNewScript(script->mVarCount)) {
            RSSE_Setvar(script, tpw::kTpiBinVarCapacity, tpw::gTpiBins.capacity);
            RSSE_Setvar(script, tpw::kTpiBinVarDirty, tpw::gTpiBins.dirty);
            RSSE_Setvar(script, tpw::kTpiBinVarFireRisk, tpw::gTpiBins.fireRisk);
            continue;
        }
        const int32_t oldVars = script->mVarCount;
        const int32_t oldContents = oldVars > tpw::kTpiBinVarContents ? script->mVars.get()[tpw::kTpiBinVarContents] : 0;
        RSSE_KillScript(static_cast<int32_t>(object->mF20), 0);
        object->mF20 = 0;
        object->CreateRideScript();
        RSSE_SCRIPT* fresh = RSSE_GetScriptPointer(static_cast<int32_t>(object->mF20));
        if (fresh == nullptr || !tpw::TpiBinScript(fresh->mVarCount)) continue;
        const int32_t kept = tpw::TpiBinKeptContents(oldVars, oldContents, tpw::gTpiBins.capacity);
        RSSE_Setvar(fresh, tpw::kTpiBinVarContents, kept);
        SamsUtilities::UDebug("port: tpi-worlds: bin %d (type %d) saved with a %d variable script: given converter 34's, contents %d",
                              static_cast<int>(thing->GetThingId().mIndex), static_cast<int>(object->mObjectType),
                              static_cast<int>(oldVars), static_cast<int>(kept));
        ++given;
    }
    if (given != 0) SamsUtilities::UDebug("port: tpi-worlds: %d placed bins given converter 34's script", static_cast<int>(given));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiBumperIds | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiBumperKind.h): in one of the mod's worlds, each placed ride whose saved bumper ride id (mTrackRideHandle) has a kind outside Theme Park World's -1 to -14 gets the id BMP_Load rebuilt its ride under (tpw::TpiBumperLoadId) | Why: see CSaveLoad::PostLoadOperations, below
// BMP_Load already read the ride's chunks under the new id (ReadRideId, src/game/rides/BumperRide.cpp); this is the
// other place the id is kept, which the ride's script commands (BMP_LAUNCH and the rest, rsse.cpp) and the camera pass on.
void RepairTpiBumperIds() {
    if (!tpw::TpiWorldInPlay()) return;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        const uint32_t id = static_cast<uint32_t>(object->mF24);
        const uint32_t repaired = tpw::TpiBumperLoadId(id);
        if (repaired == id) continue;
        object->mF24 = static_cast<int32_t>(repaired);
        SamsUtilities::UDebug("port: tpi-worlds: ride %d (type %d) built from past the bumper ride templates: id %08x loaded as %08x",
                              static_cast<int>(thing->GetThingId().mIndex), static_cast<int>(object->mObjectType),
                              static_cast<unsigned>(id), static_cast<unsigned>(repaired));
    }
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiOutsideFeatures | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiOutside.h): in one of the mod's worlds, each of the world's outside features (tpw::gTpiOutside, read by CWorld::SetupNewLevel) that no placed object of the loaded park is gets placed (tpw::TpiOutsideToPlace, tpw::TpiPlaceOutside) | Why: see CSaveLoad::PostLoadOperations, below
void RepairTpiOutsideFeatures() {
    if (!tpw::TpiWorldInPlay() || tpw::gTpiOutside.count == 0) return;
    std::vector<uint16_t> placed;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        const CThing* thing = static_cast<const CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        placed.push_back(reinterpret_cast<const CObject*>(thing)->mObjectType);
    }
    uint16_t missing[tpw::kTpiMaxOutside];
    const int32_t count =
        tpw::TpiOutsideToPlace(tpw::gTpiOutside, placed.data(), static_cast<int32_t>(placed.size()), missing);
    if (count == 0) return;
    const int32_t made = tpw::TpiPlaceOutside(missing, count);
    SamsUtilities::UDebug("port: tpi-worlds: %d of the park's %d missing outside features placed", static_cast<int>(made),
                          static_cast<int>(count));
}
}  // namespace

namespace {
// TPW_PORT_FIX mods RepairTpiSpecialRides | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds (include/TpiSaveRepair.h): in one of the mod's worlds, each placed ride whose record's WearRate at its upgrade level is 0 (the converter's Theme Park Inc special rides, Info.IsSpecial) and that is not condemned gets its remaining life back to 100 (tpw::TpiSpecialRideLifeToRestore) | Why: see CSaveLoad::PostLoadOperations, below
void RepairTpiSpecialRides() {
    if (!tpw::TpiWorldInPlay()) return;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        const RideInfo* info = object->GetDBInfo();
        if (info == nullptr || object->mF4C >= 3) continue;
        const int32_t wearRate =
            info->Value(static_cast<RideBalanceSlot>(kRideSlot_Upgrades_WearRate + static_cast<int32_t>(object->mF4C) * 16))
                .mInteger;
        if (!tpw::TpiSpecialRideLifeToRestore(wearRate, object->mState, object->mF44)) continue;
        SamsUtilities::UDebug("port: tpi-worlds: ride %d (type %d) never wears out: remaining life %d restored to 100",
                              static_cast<int>(thing->GetThingId().mIndex), static_cast<int>(object->mObjectType),
                              static_cast<int>(object->mF44));
        object->mF44 = 100.0f;
    }
}
}  // namespace

namespace tpw {
// TPW_PORT_FIX mods RefreshSavedCapacities | Mac: no such pass | Port: TPW_MOD_HOOK refresh_saved_capacities (gModRefreshSavedCapacities, include/SavedCapacities.h): each placed shop, sideshow and toilet (a feature that relieves visitors) whose saved capacity is below what one placed today starts with (tpw::StartingCapacity, from its record) is given that through CObject::SetOperatingCapacity, as its constructor gives it; nothing is lowered, and in an online game nothing is done | Why: see CSaveLoad::PostLoadOperations, below
int32_t RefreshSavedCapacities() {
    if (!gModRefreshSavedCapacities || TheGameType().mType == kGameTypeOnline) return 0;
    int32_t raised = 0;
    for (CThingArrayEntry* entry = gUsedThingHead; entry != nullptr; entry = entry->mNextUsed) {
        CThing* thing = static_cast<CThing*>(entry->mThing);
        if (thing == nullptr || thing->mDead != 0 || thing->mKind != 3) continue;
        CObject* object = reinterpret_cast<CObject*>(thing);
        const RideInfo* info = object->GetDBInfo();
        if (info == nullptr) continue;
        const bool toilet = info->mUIType == kUIObjFeature && info->Value(kRideSlot_ProvidesRelief).mInteger != 0;
        if (info->mUIType != kUIObjShop && info->mUIType != kUIObjSideshow && !toilet) continue;
        const int32_t capacity = StartingCapacity(info->Value(kRideSlot_Upgrades_InitCapacity).mInteger,
                                                  info->Value(kRideSlot_MinCapacity).mInteger,
                                                  info->Value(kRideSlot_MaxCapacity).mInteger);
        if (capacity <= object->mF59) continue;
        object->SetOperatingCapacity(static_cast<uint8_t>(capacity));
        ++raised;
    }
    if (raised != 0) {
        SamsUtilities::UDebug("port: %d shops, toilets and sideshows raised to today's starting capacity", static_cast<int>(raised));
    }
    return raised;
}
}  // namespace tpw

// Rebuilds what the engine holds after a park is read. The particle system is low spec when the current detail is 0.
void CSaveLoad::PostLoadOperations() {
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: no such pass | Port: TPW_MOD_HOOK tpi_worlds, establish a purchased tunnel roof's live heights before saved rides and features rebuild, without changing the original quad mask used by the walkway repair; open its cells after that repair below | Why: a feature saved on the new roof must rebuild at roof height, while old floor paths must still be recognised as footbridge cells
    TpiPrepareTunnelTop();
    InitialiseWeather();
    InitialiseBlobShadow();
    FLY_RestoreMeshes();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a placed object keeps the type it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, before the engine objects are restored, a placed object saved under a type whose research project RepairTpiResearch moves to another type, with that type's object flags and not its own type's, is given that type and that type's building (RepairTpiPlacedTypes, include/TpiSaveRepair.h) | Why: the mod's converter 14 gave Land of Invention's staff room the security camera's id (7730), so a camera a park placed before it is saved under 7730 and loaded as a staff room's building that is no staff room (its mesh, no panel, a camera's flags); off, or an original world, a park loads as it was saved
    RepairTpiPlacedTypes();
    gGameWorld->RestoreEngineObjects();
    gGameWorld->GetMap()->UpdateMapInEngine();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a ride's doors are where its record put them) | Port: TPW_MOD_HOOK ps1_save_repair: each ride of the ps1-rides mod whose saved doors are not its record's has them moved (RepairPs1Rides, include/Ps1SaveRepair.h), once the map's tiles and queue meshes are back in the engine, and the cells it changes drawn again | Why: tpw-mods ps1-rides 0.4.1 turns its rides half a turn and gives the entrance and the exit their right roles, so parks saved with 0.4.0 keep queues and exit paths on cells that are no longer the doors; off (the default), a park loads as it was saved
    RepairPs1Rides();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park's cells are as it saved them) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, the map cells a park saved with the hidden quad's mode whose quads the level now shows become land again, as in a new park, inside the park or not as saved (RepairTpiHiddenCells, include/TpiSaveRepair.h) | Why: the mod's converter 14 shows the walkways and ramps of its bridges as land (the walkable bridges), and parks saved before it keep those cells unbuildable and, drawn from their saved mode on loading, their quads hidden again, so no path can cross the bridges; off, or an original world, a park loads as it was saved
    RepairTpiHiddenCells();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps the controls and object flags it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, each shop type's saved RipOffOK below its record's becomes the record's, and a placed shop whose record now says Info.IsChoosable but that was built without it becomes one visitors choose (RepairTpiShops, include/TpiSaveRepair.h) | Why: the mod's converter 15 gives the shops Theme Park World's room between price and worth and makes the photo booth choosable, but a park keeps the controls made from the records when it started and each object's flags as it was built, so parks saved before it still sent visitors away from every shop and never to a booth already built; off, or an original world, a park loads as it was saved
    RepairTpiShops();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park's cells are as it saved them) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, the bridges' walkway cells a park saved as land, path or a hidden quad's mode become footbridge cells as in a new park (RepairTpiWalkways, include/TpiSaveRepair.h); anything built there is kept | Why: the mod's converter 16 makes the walkways footbridge cells like Lost Kingdom's (mode 0x1e), since the deck hides a path built under it and parks were left with gaps no guest crosses (the maintainer's Land of Invention park on 0.5.3), but a park keeps each saved cell's attribute byte and mode; off, or an original world, a park loads as it was saved
    RepairTpiWalkways();
    TpiRepairTunnelTop();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park's cells are as it saved them) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, after the walkways are footbridge cells, each hoarding post of the park's fence that a 0.5.5 load reset there (its block cells still naming it) is a post again, linked to its neighbours (RepairTpiLostHoardingPosts, include/TpiSaveRepair.h) | Why: 0.5.5's walkway repair reset the posts of a fence crossing a tunnel's or bridge's walkway, so the fence had a hole: buying land froze the game (LLCC_BuildHoardingDB walked to the hole and never left, a player's Arabian Nights park) and the context help crashed on the post's block cells (a player's Polar Zone park); off, or an original world, a park loads as it was saved
    RepairTpiLostHoardingPosts();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps each ride's script as it saved it) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, each placed ride whose animation set has an O group and whose saved script has SPECIAL still 0 gets it, as a ride placed now starts with it (RepairTpiRideScripts, include/TpiSaveRepair.h) | Why: the mod's 0.5.2 sets SPECIAL only when a ride is placed (CObject::CreateRideScript), and a park keeps each script with its variables, so Golden Ticket rides placed before it (the maintainer's Diving Bell Drop in Polar Zone) still looped their O animation: crane and bell hidden, no riders, the queue stuck; off, or an original world, a park loads as it was saved
    RepairTpiRideScripts();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps each ride's script as it saved it) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, each placed litter bin whose saved script is not converter 34's is given it, keeping what Theme Park Inc's own script held, and every bin gets the world's LitterBin values (RepairTpiBinScripts, include/TpiBins.h) | Why: the mod's converter 34 makes its bins fill, get dirty and be emptied by handymen, but a park keeps each script with its program, so bins placed before it kept Theme Park Inc's script (DIRTY 0: a flies emitter on every use; slappyhead, Discord) or converter 33's (nothing kept, never dirty); off, or an original world, a park loads as it was saved
    RepairTpiBinScripts();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a ride's object keeps the bumper ride id it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, each placed ride whose saved bumper ride id has a kind outside Theme Park World's -1 to -14 gets the id BMP_Load rebuilt the ride under, the stand-in's kind -6 with its index (RepairTpiBumperIds, include/TpiBumperKind.h) | Why: before 0.5.2 the mod's The Scorpions was built from the 208 bytes past gRideTemplates and kept that word as its kind, so parks saved with it rebuilt the ride from far outside the table on loading; BMP_Load now rebuilds it as the bumper cars it is built as since 0.5.2, and its object must name it by the same id; off, or an original world, a park loads as it was saved
    RepairTpiBumperIds();
    gGameWorld->GetControlManager()->CheckAllControlsInitialised();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps the controls and research projects it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, once every type has a control, each type with no research cost saved unavailable or named by a research project has its control made again from its record, available, each research project whose type now has no research cost goes to the type it was made for, the two types' counts in the park recounted, and each researchable type with neither a project nor availability gets one (RepairTpiResearch, include/TpiSaveRepair.h) | Why: the mod's converter 14 gave Land of Invention's staff room the security camera's id (7730) and the camera the next one, but a park keeps the controls and research projects made when it started, so parks started before it kept the staff room with the camera's unresearched control and price, out of every build list, and the camera with no project, and counted their cameras as staff rooms; off, or an original world, a park loads as it was saved
    RepairTpiResearch();
    // TPW_PORT_FIX newrides CSaveLoad::PostLoadOperations | Mac: (none: a park's research projects are set up once, when it starts, from the rides the database has then, and a ride added later gets only its object control here, available when its own research costs nothing) | Port: each ride that has no research project gets the one a new park would give it (AddResearchForNewRides), once the controls are set up and after the TPI Worlds mod's own research repair (RepairTpiResearch), whose worlds it leaves alone | Why: a park begun with the Gold rides switched off and played with them on could never research the Gold rides' upgrades (Dare Devil, and the others whose upgrades cost research), and their free upgrade levels were never made available; a park that had them from the start loads as before (reported by Addable13); contributed by samueleagle91 (tpw-port PR #129)
    tpw::AddResearchForNewRides();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps the objects it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, each of the world's outside features (the converter's TpiOutside.sam) that the park has no object of is placed as a new park places it (RepairTpiOutsideFeatures, include/TpiOutside.h); a park that has them all is left as it is | Why: the mod's converter 28 places Theme Park Inc's scenery round the park (the waterfall, the water wheel, the ponds' water, the ticket booths) when a park starts, but a park keeps the objects it saved and those started before it had none, so their decor stayed missing and their ponds flat cyan (Addable13, Discord, 0.5.6); off, or an original world, a park loads as it was saved
    RepairTpiOutsideFeatures();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a ride keeps the remaining life it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, each placed ride that no longer wears (its record's WearRate 0 at its level) and is not condemned gets its remaining life back to 100 (RepairTpiSpecialRides, include/TpiSaveRepair.h) | Why: the mod's converter 28 gives Theme Park Inc's special rides (Info.IsSpecial, which Theme Park Inc never wears out, as they cannot be rebuilt) WearRate 0, but a park keeps each ride's worn life, and one saved with no life left would still be condemned at its next breakdown (Addable13, Discord, 0.5.6); off, or an original world, a park loads as it was saved
    RepairTpiSpecialRides();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps the capacities it saved) | Port: TPW_MOD_HOOK refresh_saved_capacities (gModRefreshSavedCapacities, include/SavedCapacities.h; off, the original): the park's shops, toilets and sideshows below today's starting capacity are raised to it (tpw::RefreshSavedCapacities); a second load changes nothing more | Why: tpw-mods refresh-saved-capacities, contributed by CornyDonkeh
    tpw::RefreshSavedCapacities();
    // TPW_PORT_FIX mods CSaveLoad::PostLoadOperations | Mac: (none: a park keeps the land it saved) | Port: TPW_MOD_HOOK tpi_worlds: in one of the mod's worlds, the gate ground a new park now owns (tpw::TpiOwnGateGround, include/TpiGateBuild.h) is the park's: only flag 0x40 is cleared, only on those cells, so a second load changes nothing | Why: a park saved before this fix kept that ground unowned beside Theme Park Inc's gate (Piro, Discord, 0.6.0); off, or an original world, a park loads as it was saved
    tpw::TpiOwnGateGround(gGameWorld->mMapCells, gHoardingLeft, gHoardingRight, gHoardingBottom);
    // TPW_PORT_FIX flyzoneload CSaveLoad::PostLoadOperations | Mac: (none: the fence extents stay the level's start fence's, LLCC_BuildHoardingDB being their only writer, and GAMESYSTEM_Tick's FLY_SetFlyZone overwrites the saved fly zone with them every 32 ticks) | Port: once the fence's cells are back (after the TPI Worlds mod's fence repair), its extents are those of a read-only walk of the loaded fence, or, when it does not close, of the saved fly zone (tpw::RecalculateHoardingExtents, src/game/park/LLCellRide.cpp); a new park and a land purchase are as before | Why: a flying tour (Jurassic Tours, the SimCoaster/TPI mod's Flying Pelican) based on land bought after the level's start was outside the fly zone after a load and flew diagonally off the map for its ride time, then as long again back (Addable13); Theme Park World and the TPI Worlds mod's worlds alike
    tpw::RecalculateHoardingExtents();
    RecalculateParkDarkening();
    gRestartParkClocks = 1;
    gClock.PostLoad();
    TickRideAnims();
    RegenerateRideSigns();
    gUIInterface.PostLevelLoad();
    // TPW_PORT_FIX balloonpop CSaveLoad::PostLoadOperations | Mac: (none: a lost balloon's script goes to the pop command, fades out and ends, so none is saved) | Port: each script of the balloon sprite set that no visitor holds and whose next code word lies outside the script code goes to the pop command, as CPerson::MakeBalloonPop sends a lost balloon there | Why: MakeBalloonPop sent lost balloons outside the script code in earlier port builds (src/game/people/Person.cpp), and parks saved by them keep them, frozen on the path; contributed by samueleagle91 (tpw-port PR #60)
    PopLostBalloons();
    // TPW_PORT_FIX researchmsg CSaveLoad::PostLoadOperations | Mac: (none: a category moves on as its project finishes, so none is saved on a finished one) | Port: each research category whose current project is finished moves on to its next one, as ResearchPanelCategoryComplete does when the category-updated message reaches it | Why: the translation's message type 0 (include/ThingReceivers.h) never reached it, so parks saved by earlier port builds keep categories on finished projects that no message will move on; contributed by samueleagle91 (tpw-port PR #57)
    MoveFinishedResearchOn();
    ADV_Kill(1);
    if (gPlayerSettings.mCurrent.mDetail == 0) {
        PAR_SetLowSpec(1);
    } else {
        PAR_SetLowSpec(0);
    }
    ESP_FixSpriteIDsFromDetail();
    SOUND_SetPauseOn3DSoundsOnly(0);
}

// CSaveLoad::LoadModules (main app 0x101589f0, 4,052 bytes): reads every module of a park from the memory file.

// The static CCheat of the game window and its guard byte (0x102da934 and 0x102da940; defined in src/ui_main_gamewin.cpp).
alignas(4) extern uint8_t gGameWinCheat[12];
extern int8_t gGameWinCheatGuard;

namespace {

// Reads the four byte tag that precedes a module. The answer of LbFile_Read is not looked at: the original tests only that the
// transferred count divided by 4 is 1 (so 4 to 7 pass). The tag is the file's bytes read as a little endian word. A short read
// reports "read failed", a different tag reports `text`; both end the load.
bool ReadModuleTag(void* handle, uint32_t tag, const char* text) {
    uint32_t word = 0;
    uint32_t count = 0;
    LbFile_Read(handle, &word, 4, &count);
    if ((count >> 2) != 1) {
        SamsUtilities::UDebug("read failed");
        return false;
    }
    if (word != tag) {
        GAME_ASSERTMSG(0, text);
        return false;
    }
    return true;
}

}  // namespace

// Quirks kept: the logfile calls go to the global gSaveLoad whatever `this` is; a failure never closes the logfile; a type other than
// 1 reads everything (0, 2, ...); the module tags are checked before the module they announce; the answers of ADV_Load,
// SOUND_LoadStatus and UIInterface::Load are not read.
int32_t CSaveLoad::LoadModules(bfl::FileSystem::CFile& file, LoadType type) {
    void* handle = &file;
    int32_t start = LbFile_GetPosition(handle);
    gSaveLoad.OpenLogfile(0);

    if (gActionRecorder.Serialise(handle, 0, 1, 0) != 0) {
        DEBUG_MESSAGE("Restore action recording FAILED", 0);
        return 0;
    }
    CTRACE(2, "GActionRec: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    start = LbFile_GetPosition(handle);
    if (type == kLoadOnline) {
        gSaveLoad.CloseLogfile();
        return 1;
    }
    if (gGameWorld->Load(handle) == 0) {
        DEBUG_MESSAGE("Restore world FAILED", 0);
        return 0;
    }
    gSaveLoad.CloseLogfile();
    CTRACE(2, "World: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // scripts
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x57524c44, "The SAD_AI module did not load the same number of bytes that it saved")) return 0;
    if (SCR_LoadAllScripts(handle) != 0) {
        DEBUG_MESSAGE("Restore scripts FAILED", 0);
        return 0;
    }
    CTRACE(2, "Scripts: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // particles
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x53505343, "The SAD_SPRITE_SCRIPTS module did not load the same number of bytes that it saved")) return 0;
    if (PAR_LoadStatus(handle) != 0) {
        DEBUG_MESSAGE("PAR_SaveStatus FAILED", 0);
        return 0;
    }
    PAR_KillAndHideAll2DObjects();
    CTRACE(2, "Particles: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // message centre (made on first use: the Mac's operator new(0x1d0) and __construct_array of 29 headers)
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x50415254, "The SAD_PARTICLES module did not load the same number of bytes that it saved")) return 0;
    if (gMessageCentre == nullptr) gMessageCentre = new CMessageCentre;
    if (gMessageCentre->Load(handle) != 0) {
        DEBUG_MESSAGE("Message centre load failed horribly", 0);
        return 0;
    }
    CTRACE(2, "MsgCntr: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // clock
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x4d455353, "The SAD_MESSAGE module did not load the same number of bytes that it saved")) return 0;
    if (gClock.Load(handle) == 0) {
        DEBUG_MESSAGE("Clock failed to save", 0);
        return 0;
    }
    CTRACE(2, "Clock: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // vanilla time
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x434c4f4b, "The SAD_CLOCK module did not load the same number of bytes that it saved")) return 0;
    if (!gVanillaTime.Load(handle)) {
        DEBUG_MESSAGE("Vanilla time failed to load", 0);
        return 0;
    }
    CTRACE(2, "VanillaTime: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // game system
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x56414e54, "The SAD_VANILLA_TIME module did not load the same number of bytes that it saved")) return 0;
    if (GAMESYSTEM_Load(handle) == 0) {
        DEBUG_MESSAGE("Game System failed to load", 0);
        return 0;
    }
    CTRACE(2, "GameSystem: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // rides
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x47535953, "The SAD_GAMESYS module did not load the same number of bytes that it saved")) return 0;
    if (LoadRides(handle) == 0) {
        DEBUG_MESSAGE("Ride System failed to load", 0);
        return 0;
    }
    CTRACE(2, "Ridesystem: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // track rides
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x52535953, "The SAD_RIDESYS module did not load the same number of bytes that it saved")) return 0;
    if (BMP_Load(handle) == 0) {
        DEBUG_MESSAGE("Track rides failed to load", 0);
        return 0;
    }
    CTRACE(2, "TrackRides: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // flying rides
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x5452414b, "The SAD_TRACK module did not load the same number of bytes that it saved")) return 0;
    if (FLY_Load(handle) != 0) {
        DEBUG_MESSAGE("Flying rides failed to load", 0);
        return 0;
    }
    CTRACE(2, "FlyingRides: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // RSSE
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x464c5952, "The SAD_FLYERS module did not load the same number of bytes that it saved")) return 0;
    if (RSSE_Load(handle) != 0) {
        DEBUG_MESSAGE("RSSE scripts failed to load", 0);
        return 0;
    }
    CTRACE(2, "RSSE: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // camera
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x52535345, "The SAD_RSSE module did not load the same number of bytes that it saved")) return 0;
    if (LoadCamera(handle) == 0) {
        DEBUG_MESSAGE("Camera failed to load", 0);
        return 0;
    }
    CTRACE(2, "Camera: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // coasters
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x4b414d45, "The SAD_CAMERA module did not load the same number of bytes that it saved")) return 0;
    if (LoadCoasters(handle) == 0) {
        DEBUG_MESSAGE("Coasters failed to load", 0);
        return 0;
    }
    CTRACE(2, "Coasters: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // advisor
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x434f4153, "The SAD_COASTERS module did not load the same number of bytes that it saved")) return 0;
    ADV_Load(handle);
    CTRACE(2, "Advisor: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // sound
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x41445653, "The SAD_ADV module did not load the same number of bytes that it saved")) return 0;
    SOUND_LoadStatus(handle);
    CTRACE(2, "Sound: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // cheat
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x534f554e, "The SAD_SOUND module did not load the same number of bytes that it saved")) return 0;
    if (gGameWinCheatGuard == 0) {
        new (gGameWinCheat) CCheat();
        gGameWinCheatGuard = 1;
    }
    if (reinterpret_cast<CCheat*>(gGameWinCheat)->Load(handle) == 0) {
        DEBUG_MESSAGE("Cheat system failed to load", 0);
        return 0;
    }
    CTRACE(2, "Cheat: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // advisor scoring
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x43485453, "The SAD_CHEAT module did not load the same number of bytes that it saved")) return 0;
    if (TheScoring().Load(handle) == 0) {
        DEBUG_MESSAGE("Advisor scoring system failed to load", 0);
        return 0;
    }
    CTRACE(2, "AdvisorScoring: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    // user interface
    start = LbFile_GetPosition(handle);
    if (!ReadModuleTag(handle, 0x41445343, "The SAD_ADV_SCORING module did not load the same number of bytes that it saved")) return 0;
    gUIInterface.Load(handle);
    CTRACE(2, "UI: loaded %d bytes\n", LbFile_GetPosition(handle) - start);

    LbFile_GetPosition(handle);   // the answer is dropped
    return 1;
}

// TPW_PORT_FIX savedmods ParkHasRideType | Mac: none | Port: whether the park in play has a ride, shop, sideshow or feature whose type number is in first to last | Why: a park with a mod's things in it needs the mod (savedmods::Entries)
static bool ParkHasRideType(uint32_t first, uint32_t last) {
    for (uint32_t ride = 1; ride < kMaxRideInstances; ++ride)
        if (gRideAnimSets[ride] != nullptr && gRideAnimSets[ride]->mFF8 >= first && gRideAnimSets[ride]->mFF8 <= last) return true;
    return false;
}

// Writes what LoadHeader reads, after the version word: the language byte, the legal text (0x500 bytes, little endian UTF-16, of the
// language the text system names), the 0x100-byte ride record (gParkRequiredRides in its first 0x20 bytes), the key word as it is in
// memory (the file holds the bytes 01 22 19 85), the flag word (little endian 1 when a header is given) and the header (Serialise
// with save 1). 1 on success; 0 when a write fails (negative result or a count other than the length) or Serialise answers 1.
// Quirks kept: one count variable serves every write (a write that leaves it alone is judged by the last value); an unknown language
// name selects text 0; any Serialise answer other than 1 counts as success.
int32_t CSaveLoad::SaveHeader(void* file, CSaveLoadHeader* header) {
    uint8_t block[0x501];   // [0] the language byte, then the text (the original's text is at the odd address 0x16d)
    uint8_t* const text = block + 1;
    std::memset(text, 0, 0x500);

    TbDynamicStringTemplate<char> name(gText.GetLanguageName());
    if (name == "English") {
        block[0] = 0;
    } else if (name == "Spanish") {
        block[0] = 1;
    } else if (name == "Italian") {
        block[0] = 2;
    } else if (name == "Swedish") {
        block[0] = 3;
    } else if (name == "German") {
        block[0] = 4;
    } else if (name == "French") {
        block[0] = 5;
    } else if (name == "Japanese") {
        block[0] = 6;
    } else {
        block[0] = 0;
    }

    TbDynamicStringTemplate<char16_t>& legal = gSaveLegalText[block[0]];
    const char16_t* const source = legal.mData;
    std::memcpy(text, source, static_cast<size_t>(legal.Length()) << 1);
    SamsUtilities::_USwapBlock16(reinterpret_cast<uint16_t*>(text), 0x280);

    uint32_t written = 0;
    if (!LbFile_Write(file, &block[0], 1, &written).Succeeded() || written != 1) return 0;

    if (!LbFile_Write(file, text, 0x500, &written).Succeeded() || written != 0x500) return 0;

    uint8_t rides[0x100];
    std::memset(rides, 0, 0x100);
    std::memcpy(rides, gParkRequiredRides, 0x20);
    // TPW_PORT_FIX mods CSaveLoad::SaveHeader | Mac: none | Port: TPW_MOD_HOOK large_crowds: the mark of a park with more things than the original's table, in the file alone | Why: see CSaveLoad::Save, above
    if (tpw::gLargeCrowdsMark) rides[tpw::kLargeCrowdsMarkByte] |= tpw::kLargeCrowdsMarkBit;
    // TPW_PORT_FIX savedmods CSaveLoad::SaveHeader | Mac: the record's other 0xe0 bytes are zeros | Port: with a mod on, a player's own park has there which mods it was made with (include/SavedMods.h); a park with a header, the one made to be published, never has | Why: a park refused for a missing mod can name it; the online server takes only zeros there
    // (after every bit of the first 0x20 bytes is set: a mod whose ride number is among them is one the park needs)
    if (header == nullptr) savedmods::Write(rides, savedmods::Entries(savedmods::gMods, rides, ParkHasRideType));
    if (!LbFile_Write(file, rides, 0x100, &written).Succeeded() || written != 0x100) return 0;

    // (the key goes out as the Mac holds it, most significant byte first)
    uint32_t key = __builtin_bswap32(gSaveFileKey);
    if (!LbFile_Write(file, &key, 4, &written).Succeeded() || written != 4) return 0;

    uint32_t flag = header != nullptr ? 1u : 0u;   // (little endian in the file: the host's own order)
    if (!LbFile_Write(file, &flag, 4, &written).Succeeded() || written != 4) return 0;

    if (header == nullptr) return 1;
    if (header->Serialise(file, 1, 1, 0) == 1) return 0;
    return 1;
}

// SaveLoad.cpp (main app 0x10159e50 and 0x1015b484) and the header's Serialise (0x1015b8b0, the inventory files it under Text.cpp): the
// park file's header (unit w114). LoadHeader reads what follows the version word, the header's Serialise reads or writes its fields, and
// the static initialisation of SaveLoad.cpp builds the table of the seven legal texts LoadHeader checks.

TbDynamicStringTemplate<char16_t> gSaveLegalText[7] = {
    TbDynamicStringTemplate<char16_t>(kSaveLegalText0), TbDynamicStringTemplate<char16_t>(kSaveLegalText1),
    TbDynamicStringTemplate<char16_t>(kSaveLegalText2), TbDynamicStringTemplate<char16_t>(kSaveLegalText3),
    TbDynamicStringTemplate<char16_t>(kSaveLegalText4), TbDynamicStringTemplate<char16_t>(kSaveLegalText5),
    TbDynamicStringTemplate<char16_t>(kSaveLegalText6),
};   // 0x1037fe1c

uint32_t gSaveFileKey = 0x01221985;   // 0x102a6cb4

namespace {

// The file's key word as the Mac compares it: the original loads the four bytes it read with a big endian load and compares that with the
// key, no swap in between. The saver writes the key from memory in the same way, so the Mac's files hold the bytes 01 22 19 85, and a
// file saved by the PC game (85 19 22 01) is refused.
uint32_t KeyWordAsLoadedOnTheMac(uint32_t raw) {
    uint8_t bytes[4];
    std::memcpy(bytes, &raw, 4);
    return static_cast<uint32_t>(bytes[0]) << 24 | static_cast<uint32_t>(bytes[1]) << 16 | static_cast<uint32_t>(bytes[2]) << 8 |
           static_cast<uint32_t>(bytes[3]);
}

}  // namespace

// Reads what follows the version word of a park file and answers 1, or 0 when it cannot. The file is: one byte (the language of the legal
// text), 0x500 bytes (the legal text, 640 little endian UTF-16 units), 0x100 bytes (the ride record), four bytes (the key word), four
// bytes (a little endian int: 1 when the header follows, 0 when not) and the header. Every read fails when its result is negative or its
// count is not the length asked for; a failed read answers 0 and leaves mError alone. `type` 2 (a park of the player's folder) lets the
// ride database leave out its preview rides.
//
// Quirks kept: the language byte is not range checked (the table has 7 texts; with the port fixes, 7 or more fails as a text that does
// not match); the text is compared as a NUL terminated string and the original does not terminate it (the host buffer has one more
// unit, 0, so a text with no 0 is compared in its 640 units); the text mismatch, a failing Serialise and a failed read leave mError as
// it was, while a ride record the database cannot satisfy sets 8 and a wrong key 6; gParkRequiredRides is overwritten before the key
// is read, so it holds the record of a file whose key is wrong; a flag word other than 0 and 1 reads the header too (with a NULL
// header the original calls Serialise on NULL and crashes); a flag of 0 with a header asks for one the file does not have: the assert
// reports and the answer is 1 with the header untouched.
int32_t CSaveLoad::LoadHeader(bfl::FileSystem::CFile& file, LoadType type, CSaveLoadHeader* header) {
    void* const handle = &file;
    uint32_t count = 0;

    uint8_t language = 0;
    if (!LbFile_Read(handle, &language, 1, &count).Succeeded() || count != 1) return 0;

    char16_t text[0x281];
    text[0x280] = 0;
    if (!LbFile_Read(handle, text, 0x500, &count).Succeeded() || count != 0x500) return 0;
    SamsUtilities::_USwapBlock16(reinterpret_cast<uint16_t*>(text), 0x280);
    // TPW_PORT_FIX parkload CSaveLoad::LoadHeader | Mac: the language byte indexes the seven legal texts unchecked | Port: a language of 7 or more is a text that does not match (the assertion, then 0) | Why: a damaged or crafted park (a downloaded one) made the comparison read past the table
    if (language >= sizeof gSaveLegalText / sizeof *gSaveLegalText) {
        GAME_ASSERTMSG(0, "The save game legal text has been jiggered with!\n");
        return 0;
    }
    // (the original's index is the byte zero extended, times 0x14, from the table; here the same element)
    if (*(gSaveLegalText + language) != text) {
        GAME_ASSERTMSG(0, "The save game legal text has been jiggered with!\n");
        return 0;
    }

    char rides[0x100];
    if (!LbFile_Read(handle, rides, 0x100, &count).Succeeded() || count != 0x100) return 0;
    // TPW_PORT_FIX savedmods CSaveLoad::LoadHeader | Mac: the record's other 0xe0 bytes are not looked at | Port: the mods a player's own park was made with are read there; a park that needs one that is not on is refused as one whose rides are missing is (below) | Why: the player is told which mods (PortTellMissingRides); a record that is damaged or of a later format changes nothing
    if (type == kLoadPark && savedmods::gModsKnown) {
        savedmods::Record record;
        const savedmods::Found found = savedmods::Read(reinterpret_cast<const uint8_t*>(rides), record);
        if (found == savedmods::Found::kDamaged || found == savedmods::Found::kNewer)
            std::fprintf(stderr, "port: the park's list of mods is %s; the park is judged by its rides\n",
                         found == savedmods::Found::kNewer ? "of a later version" : "damaged");
        for (const std::string& line : savedmods::Lines(record, savedmods::gMods)) std::fprintf(stderr, "port: %s\n", line.c_str());
        savedmods::gMissing = savedmods::NotOn(record, savedmods::gMods);
    }
    // TPW_PORT_FIX mods CSaveLoad::LoadHeader | Mac: none | Port: TPW_MOD_HOOK large_crowds: where the park would get the larger table, the mark of one that needs it is met and taken off; anywhere else it stays, a ride no game has, so the park is refused and kept (heldpark) | Why: tpw-mods large-crowds: see kLargeCrowdsRideNumber in LargeCrowds.h
    if (type != kLoadOnline && tpw::LargeThingTableWanted())
        rides[tpw::kLargeCrowdsMarkByte] = static_cast<char>(static_cast<uint8_t>(rides[tpw::kLargeCrowdsMarkByte]) & ~tpw::kLargeCrowdsMarkBit);
    // (the world is only the receiver of the call: the function never reads it)
    if (gGameWorld->DoIHaveTheseRides(rides, type == kLoadPark ? 1 : 0) == 0) {
        // TPW_PORT_FIX heldpark CSaveLoad::LoadHeader | Mac: none | Port: keeps the rides the park needs that the database has not got (DoIHaveTheseRides has built gRidesOwned whole before it answers) | Why: the player is told which (PortTellMissingRides)
        if (type != kLoadHeaderOnly)
            for (size_t i = 0; i < sizeof gPortMissingRides; ++i)
                gPortMissingRides[i] = static_cast<uint8_t>(static_cast<uint8_t>(rides[i]) & ~gRidesOwned[i]);
        mError = kErrorMissingRides;
        return 0;
    }
    // TPW_PORT_FIX savedmods CSaveLoad::LoadHeader | Mac: none | Port: every ride is there, and a mod the park needs is not on | Why: see above
    if (!savedmods::gMissing.empty()) {
        mError = kErrorMissingRides;
        return 0;
    }
    std::memcpy(gParkRequiredRides, rides, 0x20);

    uint32_t key = 0;
    if (!LbFile_Read(handle, &key, 4, &count).Succeeded() || count != 4) return 0;
    if (KeyWordAsLoadedOnTheMac(key) != gSaveFileKey) {
        mError = kErrorEmptyOrBad;
        return 0;
    }

    uint32_t flagWord = 0;
    if (!LbFile_Read(handle, &flagWord, 4, &count).Succeeded() || count != 4) return 0;
    flagWord = serialise::UnswapWord(flagWord);

    if (flagWord == 0 && header != nullptr) {
        GAME_ASSERTMSG(0, "You didn't save a header with this file but you've requested to load one - the load will work but you'll get a "
                          "duff header back\n");
    } else if (flagWord == 1 && header == nullptr) {
        GAME_ASSERTMSG(0, "You saved a header with this file but haven't requested to load it again - the load would fail if I hadn't "
                          "picked this up\n");
        CSaveLoadHeader skipped;
        if (skipped.Serialise(handle, 0, 1, 0) != 0) return 0;
    } else if (flagWord != 0 || header != nullptr) {
        if (header->Serialise(handle, 0, 1, 0) != 0) return 0;
    }
    return 1;
}

// CSaveLoad::SaveModules (main app, SaveLoad.cpp; unit v5628): writes the park's modules to the save file, each followed by its tag.

uint32_t gSaveModulesTagTestWords[17] = {};   // 0x102a6cbc .. 0x102a6cfc

namespace {

const char kDelimiterFailed[] = "Couldn't write delimeter";   // (sic)

// Writes a module's tag, the four characters as a big-endian word in the source, byte reversed into the file (the PC's order), and
// answers whether the write's result passes the comparison with the tag's constant word: (result >= 0) == (word == 0).
bool WriteTag(void* file, uint32_t tag, int32_t index) {
    uint32_t word = serialise::SwapWord(tag);
    const bool succeeded = LbFile_Write(file, &word, 4, nullptr).Succeeded();
    return succeeded == (gSaveModulesTagTestWords[index] == 0);
}

}  // namespace

// The modules in order: the action recorder (alone for type 1, the online park), the world, the scripts, the particles, the message
// centre, the clock, the vanilla time, the game system, the rides, the track rides, the flying rides, the RSSE scripts, the camera,
// the coasters, the advisor, the sound, the cheat state, the advisor scoring and the interface. A module that fails, or a tag whose
// write does not pass, answers 0 at once. The debug log (gSaveLoad's, opened with state 0) covers the recorder and the world.
//
// Quirks kept: `this` is not used; a failing action recorder returns without closing the log; the message centre is made when there
// is none (the original tests operator new's answer, which is never NULL); the scripts, the advisor, the sound and the interface
// answer nothing that is read; the advisor's size is traced with the coasters' text, and the interface's with "UI: loaded"; the
// position read after the last trace is not used.
int32_t CSaveLoad::SaveModules(void* file, LoadType type) {
    int32_t start = LbFile_GetPosition(file);
    gSaveLoad.OpenLogfile(0);
    if (gActionRecorder.Serialise(file, 1, 1, 0) != 0) return 0;
    CTRACE(2, "GActionRec: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);
    if (type == kLoadOnline) {
        gSaveLoad.CloseLogfile();
        return 1;
    }

    if (gGameWorld->Save(file) == 0) {
        DEBUG_MESSAGE("Save world FAILED", 0);
        gSaveLoad.CloseLogfile();
        return 0;
    }
    gSaveLoad.CloseLogfile();
    if (!WriteTag(file, 0x57524c44u /* WRLD */, 0)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "World: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    SCR_SaveAllScripts(file);
    if (!WriteTag(file, 0x53505343u /* SPSC */, 1)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Scripts: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (PAR_SaveStatus(file, 0) != 0) {
        DEBUG_MESSAGE("PAR_SaveStatus failed", 0);
        return 0;
    }
    if (!WriteTag(file, 0x50415254u /* PART */, 2)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Particles: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (gMessageCentre == nullptr) gMessageCentre = new CMessageCentre;
    if (gMessageCentre->Save(file) != 0) {
        DEBUG_MESSAGE("Message centre save failed horribly", 0);
        return 0;
    }
    if (!WriteTag(file, 0x4d455353u /* MESS */, 3)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "MessageCentre: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (gClock.Save(file) == 0) {
        DEBUG_MESSAGE("Clock failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x434c4f4bu /* CLOK */, 4)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Clock: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (!gVanillaTime.Save(file)) {
        DEBUG_MESSAGE("Vanilla time failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x56414e54u /* VANT */, 5)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "VanillaTime: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (GAMESYSTEM_Save(file) == 0) {
        DEBUG_MESSAGE("Game System failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x47535953u /* GSYS */, 6)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "GameSystem: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (SaveRides(file) == 0) {
        DEBUG_MESSAGE("Ride System failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x52535953u /* RSYS */, 7)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "RideSystem: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (BMP_Save(file) == 0) {
        DEBUG_MESSAGE("Track rides failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x5452414bu /* TRAK */, 8)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "TrackRides: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (FLY_Save(file) != 0) {
        DEBUG_MESSAGE("Flying rides failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x464c5952u /* FLYR */, 9)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "FlyingRides: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (RSSE_Save(file) != 0) {
        DEBUG_MESSAGE("RSSE scripts failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x52535345u /* RSSE */, 10)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "RSSE: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (SaveCamera(file) == 0) {
        DEBUG_MESSAGE("Camera failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x4b414d45u /* KAME */, 11)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Camera: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    if (SaveCoasters(file) == 0) {
        DEBUG_MESSAGE("Coasters failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x434f4153u /* COAS */, 12)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Coasters: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    ADV_Save(file);
    if (!WriteTag(file, 0x41445653u /* ADVS */, 13)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Coasters: saved %d bytes\n", LbFile_GetPosition(file) - start);   // (sic: the coasters' text)
    start = LbFile_GetPosition(file);

    SOUND_SaveStatus(file);
    if (!WriteTag(file, 0x534f554eu /* SOUN */, 14)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Sound: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    // the function's static CCheat, made on first use (no destructor is registered)
    if (gGameWinCheatGuard == 0) {
        new (gGameWinCheat) CCheat();
        gGameWinCheatGuard = 1;
    }
    if (reinterpret_cast<CCheat*>(gGameWinCheat)->Save(file) == 0) {
        DEBUG_MESSAGE("Cheat system failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x43485453u /* CHTS */, 15)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "Cheat: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    // (the original inlines the shared static: guard byte 0x102b4100, object 0x102b3ac8, its destructor registered)
    if (TheScoring().Save(file) == 0) {
        DEBUG_MESSAGE("Advisor scoring system failed to save", 0);
        return 0;
    }
    if (!WriteTag(file, 0x41445343u /* ADSC */, 16)) {
        DEBUG_MESSAGE(kDelimiterFailed, 0);
        return 0;
    }
    CTRACE(2, "AdvisorScoring: saved %d bytes\n", LbFile_GetPosition(file) - start);
    start = LbFile_GetPosition(file);

    gUIInterface.Save(file);
    CTRACE(2, "UI: loaded %d bytes\n", LbFile_GetPosition(file) - start);
    LbFile_GetPosition(file);
    return 1;
}

// Unit v51118: small stand-ins of the main app (CTimeSig's three members are inline in include/TimeSig.h and are tested through it;
// CSkyObjects, CSaveLoad, InterfaceFontWrapper, the ride database and balance destructors, two messages, and the std containers'
// destructors, constructors and allocator functions of the master save).

void CSaveLoad::OpenLogfile(int32_t) {}
void CSaveLoad::CloseLogfile() {}
// 0x1015b3dc, 0x1015b370, 0x1015b3a4: the debug log is gone; the Mac answers 0, 0 and 1 in r3 (the members are declared void).
void CSaveLoad::WriteSerialiseLog(int32_t, const char*, LogfileState) {}
// 0x1015b428
void CSaveLoad::PreSaveOperations() { gClock.PreSave(); }
