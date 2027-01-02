// PatrolManager.cpp: the patrol-manager mod's list of staff and numbered patrol zones on the park map (TPW_MOD_HOOK
// patrol_manager). Not the original's: the map calls it only with gModPatrolManager set (include/PatrolManager.h).
// A zone is a box of map cells. The staff keep it as the original's own patrol area (CStaff::SetPatrolArea), which the
// park's save holds; staff with the same box are in the same zone. What the save has no place for, the zones' numbers
// and the zones nobody is in, is kept in a small file of the mod's own beside the player's saves.

// TPW_PORT_FIX mods PatrolManager.cpp | Mac: no such file | Port: TPW_MOD_HOOK patrol_manager (gModPatrolManager, include/PatrolManager.h; off, nothing here runs): the list of staff and the numbered patrol zones on the park map | Why: tpw-mods patrol-manager, contributed by CornyDonkeh

#include "PatrolManager.h"

#include "DrawRenderClasses.h"
#include "DrawState.h"
#include "FS_Online.h"
#include "FS_UserInfo.h"
#include "InterfaceFont.h"
#include "InterfaceWindow.h"
#include "LLCellSystem.h"
#include "MainWindowCallback.h"
#include "platform/macdoze.h"
#include "ThingReceivers.h"
#include "ThingTable.h"
#include "TPGlobals.h"
#include "TPMain.h"
#include "TPString.h"
#include "TbITable.h"
#include "TbTList.h"
#include "Text.h"
#include "UI_Base.h"
#include "ui_controls.h"
#include "ui_DrawObject.h"
#include "ui_main.h"
#include "World.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Zone {
    int32_t id, kind, x0, y0, x1, y1;   // the kind is its staff's, the cells are both included
};
struct Worker {
    int32_t id, kind, zone;   // the thing table row; the zone's id, 0 for none
};

constexpr int32_t kKinds[] = {5, 4, 6, 7};   // the things' kinds: cleaners, mechanics, guards, entertainers. Scientists do not patrol.

constexpr int32_t kBaseId = 0x6f000, kPaneId = kBaseId + 30;
enum : int32_t {   // the windows' ids, from kBaseId
    kToggle = 0, kTitle = 1, kPrevKind = 2, kNextKind = 3, kZoneText = 4, kPageText = 5, kHint = 6, kPrevZone = 7, kNextZone = 8,
    kPrevPage = 9, kRow = 10, kNextPage = 18, kNewZone = 20, kRedraw = 21, kAssign = 22, kFree = 23, kDelete = 24, kCloseList = 25,
};
constexpr int32_t kRows = 8;         // the staff of a page
constexpr int32_t kRowText = 490;    // the units a row's text has
constexpr int32_t kPageUnits = 236;

constexpr int32_t kMsgClose = 4, kMsgButton = 0x100, kMsgCheckButton = 0x101;
constexpr int32_t kMsgEnter = 0x10001, kMsgMove = 0x10003, kMsgRelease = 0x10004, kMsgPress = 0x10005, kMsgClick = 0x10006;
constexpr int32_t kMsgKeyDown = 0x1000a, kMsgKeyUp = 0x1000b;
constexpr int32_t kMapTitle = 0x991;

constexpr int32_t kMaxZones = 200;    // how many the player can have; the staff's own are always shown
constexpr int32_t kMaxId = 9999;

InterfaceWindow* gRoot;   // the map panel, null while the map is closed
InterfaceWindow* gPane;   // its child with the list, made when first asked for
bool gShown;
enum class Drawing { None, New, Change } gDrawing = Drawing::None;   // a zone is to be dragged on the map
bool gDragging;           // and the button is down
int32_t gFromX, gFromY, gToX, gToY;
int32_t gKind = 5, gZone, gWorker, gPage;   // what the list shows and has selected; ids, 0 for none
int32_t gZoneBefore;      // what was selected when the drawing of a new zone began
std::vector<Zone> gZones;
std::vector<Worker> gWorkers;
bool gUnsaved;            // the player changed something, and the zone file has not been written since
bool gFileBehind;         // the zone file lacks something of gZones
std::string gLaterTurn;   // the turn of the zone file when that is later than the park's own, else empty
bool gOnlyNew;            // the last zones written are still in the ".new" file, and there is no other
std::u16string gNotice;
int32_t gClickedWorker;   // the row pressed last, for the second click
uint32_t gClickedAt;

template <class T> T& Field(CUI2DMap* map, size_t offset) { return *reinterpret_cast<T*>(map->mBytes + offset); }

std::u16string Number(int32_t value) {
    const std::string digits = std::to_string(value);
    return std::u16string(digits.begin(), digits.end());
}

// ---- the staff

// What the game calls the staff of the list, one or several of them: its table of staff names has both for each job, and the
// editions differ (a cleaner is a janitor in the US). In another language than English the list keeps its own words.
std::u16string JobName(bool several) {
    struct Job { int32_t kind; uint32_t text; const char16_t* one; const char16_t* all; };
    static constexpr Job kJobs[] = {{5, 0, u"Cleaner", u"Cleaners"}, {4, 2, u"Mechanic", u"Mechanics"}, {7, 4, u"Entertainer", u"Entertainers"}, {6, 6, u"Guard", u"Guards"}};
    constexpr uint32_t kPrimaryLanguage = 0x3ff, kEnglish = 9;   // of a Windows language id
    const Job* job = kJobs;
    while (job->kind != gKind) ++job;
    const TbITable* const names = static_cast<const TbITable*>(gText.mResourcePointers[17]);
    if ((gText.mLanguageId & kPrimaryLanguage) == kEnglish && names != nullptr && gText.mResourcePointers[1] != nullptr) {
        const char16_t* const name = UIMain_ConvertMulti(names->GetConstString(job->text + (several ? 1 : 0)));
        if (name != nullptr && name[0] != 0) return name;
    }
    return several ? job->all : job->one;
}

// The same in capital letters, or in small ones.
std::u16string Letters(std::u16string text, bool capital) {
    for (char16_t& letter : text) {
        if (capital && letter >= u'a' && letter <= u'z') letter = static_cast<char16_t>(letter - (u'a' - u'A'));
        if (!capital && letter >= u'A' && letter <= u'Z') letter = static_cast<char16_t>(letter + (u'a' - u'A'));
    }
    return text;
}

// The worker, or null when the row holds another thing or none by now.
CStaff* StaffOf(const Worker& worker) {
    const auto* const thing = static_cast<const uint8_t*>(gThingArray[worker.id].mThing);
    return thing != nullptr && thing[2] == worker.kind ? static_cast<CStaff*>(gThingArray[worker.id].mThing) : nullptr;   // +2: CThing's kind
}

std::vector<Worker*> StaffOfKind() {
    std::vector<Worker*> list;
    for (Worker& worker : gWorkers)
        if (worker.kind == gKind && StaffOf(worker) != nullptr) list.push_back(&worker);
    return list;
}

std::vector<Zone*> ZonesOfKind() {
    std::vector<Zone*> list;
    for (Zone& zone : gZones)
        if (zone.kind == gKind) list.push_back(&zone);
    return list;
}

Zone* SelectedZone() {
    for (Zone& zone : gZones)
        if (zone.id == gZone && zone.kind == gKind) return &zone;
    return nullptr;
}

Worker* SelectedWorker() {
    for (Worker& worker : gWorkers)
        if (worker.id == gWorker && worker.kind == gKind && StaffOf(worker) != nullptr) return &worker;
    return nullptr;
}

int32_t StaffIn(const Zone& zone) {
    int32_t count = 0;
    for (const Worker* worker : StaffOfKind()) count += worker->zone == zone.id;
    return count;
}

// A new zone's number: one above the highest, or the first free one when that is too high to show.
int32_t NewId() {
    int32_t highest = 0;
    for (const Zone& zone : gZones) highest = std::max(highest, zone.id);
    if (highest < kMaxId) return highest + 1;
    int32_t id = 1;
    while (std::any_of(gZones.begin(), gZones.end(), [id](const Zone& zone) { return zone.id == id; })) ++id;
    return id;
}

void SendTo(Worker& worker, const Zone* zone) {
    CStaff* const staff = StaffOf(worker);
    if (staff == nullptr) return;
    worker.zone = zone != nullptr ? zone->id : 0;
    if (zone == nullptr) {
        staff->CancelPatrolArea();
        return;
    }
    decltype(staff->mPatrolRegionBL) from{}, to{};
    from.mIndex = static_cast<uint16_t>(zone->x0 + zone->y0 * 0x80 + 1);
    to.mIndex = static_cast<uint16_t>(zone->x1 + zone->y1 * 0x80 + 1);
    staff->SetPatrolArea(from, to);
}

// ---- the zone file

const char kFileHead[] = "TPW patrol zones 1";
constexpr uint32_t kMaxFile = 16384;
NS_MacDoze::InternalHandle* const kNoFile = reinterpret_cast<NS_MacDoze::InternalHandle*>(static_cast<intptr_t>(-1));

// "<the player's folder for the theme><separator>patrol-zones.txt", as CFSLoadSave::SaveInternal names a park's file. Empty
// with no player, and in an online park, which has no saves of the player's.
std::string ZoneFile() {
    if (gWorld == nullptr || gUserInfo == nullptr || gUserInfo->mGameUser < 0 || TheGameType().mType == kGameTypeOnline) return {};
    TbDynamicStringTemplate<char16_t> path = gUserInfo->ReturnUsersPathWithTheme();
    path += gTPGlobals.mWideSeparator;
    path += u"patrol-zones.txt";
    TbDynamicStringTemplate<char> narrow;
    UniStringToString(narrow, path);
    return narrow.mData != nullptr ? narrow.mData : "";
}

NS_MacDoze::InternalHandle* OpenZones(const std::string& name) {   // null when there is no such file
    NS_MacDoze::InternalHandle* const file = NS_MacDoze::CreateFile(name.c_str(), 0x80000000u, 1, nullptr, 3, 0, nullptr);
    return file != kNoFile ? file : nullptr;
}

// The next number of the text, -1 when there is none or it is too large to be one of ours.
int64_t ReadNumber(const std::string& text, size_t& at) {
    while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r')) ++at;
    int64_t value = -1;
    for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at) {
        value = std::max<int64_t>(value, 0) * 10 + (text[at] - '0');
        if (value > 0xffffffffll) return -1;
    }
    return value;
}

// The file's zones. It counts only for a park that has run at least as long as the one it was written in: a new park, or an
// older save, has only the zones its staff are in. Anything in it that is not a zone of this map is left out.
void ReadZones() {
    const std::string name = ZoneFile();
    if (name.empty()) return;
    NS_MacDoze::InternalHandle* file = OpenZones(name);
    // WriteZones takes the old file away only when the new one is written, flushed and closed. So with no file by its own name, the
    // new one is whole and the last one written, unless it is the very first and was cut short: then it has no line end.
    const bool fresh = file == nullptr;
    if (fresh) file = OpenZones(name + ".new");
    if (file == nullptr) return;
    // The size first: ReadFile fails when the file has fewer bytes than it is asked for (platform/file_handles.cpp).
    const uint32_t size = NS_MacDoze::GetFileSize(file, nullptr);   // 0xffffffff when it cannot tell
    std::string text(size <= kMaxFile ? size : 0, '\0');
    uint32_t done = 0;
    const bool whole = !text.empty() && NS_MacDoze::ReadFile(file, text.data(), size, &done, nullptr) != 0 && done == size;
    NS_MacDoze::CloseHandle(file);
    if (!whole) return;
    if (text.compare(0, sizeof(kFileHead) - 1, kFileHead) != 0 || (fresh && text.back() != '\n')) return;
    gOnlyNew = fresh;
    size_t at = sizeof(kFileHead) - 1;
    const int64_t turn = ReadNumber(text, at);
    if (turn > gWorld->mTurn) gLaterTurn = std::to_string(turn);
    if (turn < 0 || turn > gWorld->mTurn) return;
    const int32_t lastX = std::min(126, Field<int32_t>(&gUI2DMap, 0x24) - 2), lastY = std::min(126, Field<int32_t>(&gUI2DMap, 0x28) - 2);
    while (gZones.size() < static_cast<size_t>(kMaxZones)) {
        int64_t value[6];
        for (int64_t& number : value)
            if ((number = ReadNumber(text, at)) < 0) return;
        const bool ours = value[0] >= 1 && value[0] <= kMaxId && value[1] >= 4 && value[1] <= 7 && value[2] >= 1 && value[3] >= 1 &&
                          value[2] <= value[4] && value[3] <= value[5] && value[4] <= lastX && value[5] <= lastY;
        if (!ours) continue;
        const Zone zone = {static_cast<int32_t>(value[0]), static_cast<int32_t>(value[1]), static_cast<int32_t>(value[2]),
                           static_cast<int32_t>(value[3]), static_cast<int32_t>(value[4]), static_cast<int32_t>(value[5])};
        if (std::none_of(gZones.begin(), gZones.end(), [&](const Zone& other) { return other.id == zone.id; })) gZones.push_back(zone);
    }
}

// Writes the zones, once the player has changed something, to a new file, which then takes the old one's place. A write that fails
// leaves the old file as it was; one that is stopped after the old file is gone leaves the new one whole, and ReadZones reads that.
// A file from later than this park is not replaced: it is another park's, or a later save's, and is kept by a name with its turn.
void WriteZones() {
    if (!gUnsaved || !gFileBehind) return;
    gUnsaved = false;
    const std::string name = ZoneFile();
    if (name.empty()) return;
    std::string text = std::string(kFileHead) + "\n" + std::to_string(gWorld->mTurn) + "\n";
    for (size_t i = 0; i < gZones.size() && i < static_cast<size_t>(kMaxZones); ++i) {
        const Zone& zone = gZones[i];
        for (const int32_t value : {zone.id, zone.kind, zone.x0, zone.y0, zone.x1, zone.y1}) text += std::to_string(value) + " ";
        text.back() = '\n';
    }
    const std::string fresh = name + ".new";
    if (gOnlyNew) gOnlyNew = NS_MacDoze::MoveFile(fresh.c_str(), name.c_str()) == 0;   // it is not written over while it is the only one
    NS_MacDoze::InternalHandle* const file = gOnlyNew ? kNoFile : NS_MacDoze::CreateFile(fresh.c_str(), 0x40000000u, 0, nullptr, 2, 0, nullptr);
    bool good = file != kNoFile && file != nullptr;
    if (good) {
        uint32_t done = 0;
        good = NS_MacDoze::WriteFile(file, text.data(), static_cast<uint32_t>(text.size()), &done, nullptr) != 0 && done == text.size();
        good = NS_MacDoze::FlushFileBuffers(file) != 0 && good;
        good = NS_MacDoze::CloseHandle(file) != 0 && good;
        const bool whole = good;
        if (good && !gLaterTurn.empty()) {
            const std::string kept = name.substr(0, name.size() - 4) + "-" + gLaterTurn + ".txt";
            good = NS_MacDoze::MoveFile(name.c_str(), kept.c_str()) != 0;
            if (good) {
                gNotice = u"The other zone file is kept as patrol-zones-" + std::u16string(gLaterTurn.begin(), gLaterTurn.end()) + u".txt.";
                gLaterTurn.clear();
            }
        } else if (good) {
            NS_MacDoze::DeleteFile(name.c_str());   // MoveFile refuses a name that is taken
        }
        good = good && NS_MacDoze::MoveFile(fresh.c_str(), name.c_str()) != 0;
        if (!good) {
            NS_MacDoze::InternalHandle* const old = OpenZones(name);
            if (old != nullptr) NS_MacDoze::CloseHandle(old);
            gOnlyNew = whole && old == nullptr;
            if (!gOnlyNew) NS_MacDoze::DeleteFile(fresh.c_str());
        }
    }
    gFileBehind = !good;
    if (!good) gNotice = u"The zone numbers could not be saved. Your staff keep their areas.";
}

// The file's zones, then the staff; a worker whose box is none of them brings a zone of its own. That alone writes no file.
void ReadPark() {
    gWorkers.clear();
    gZones.clear();
    gUnsaved = gFileBehind = gOnlyNew = false;
    gLaterTurn.clear();
    ReadZones();
    for (int32_t id = 1; id < gThingTableLimit; ++id) {
        const auto* const thing = static_cast<const uint8_t*>(gThingArray[id].mThing);
        if (thing == nullptr || std::find(std::begin(kKinds), std::end(kKinds), thing[2]) == std::end(kKinds)) continue;
        Worker worker = {id, thing[2], 0};
        const CStaff* const staff = StaffOf(worker);
        const int32_t from = staff->mPatrolRegionBL.mIndex - 1, to = staff->mPatrolRegionTR.mIndex - 1;
        if (staff->HasPatrolArea() != 0 && from >= 0 && to >= 0) {
            const Zone box = {0, worker.kind, from & 0x7f, from >> 7, to & 0x7f, to >> 7};
            if (box.x0 <= box.x1 && box.y0 <= box.y1 && box.y1 < 0x80) {
                for (const Zone& zone : gZones)
                    if (zone.kind == box.kind && zone.x0 == box.x0 && zone.y0 == box.y0 && zone.x1 == box.x1 && zone.y1 == box.y1) worker.zone = zone.id;
                if (worker.zone == 0) {
                    worker.zone = NewId();
                    gZones.push_back({worker.zone, box.kind, box.x0, box.y0, box.x1, box.y1});
                    gFileBehind = true;
                }
            }
        }
        gWorkers.push_back(worker);
    }
}

// ---- the list

int32_t PaneMsg(InterfaceWindow* window, int32_t message, int32_t a, int32_t b);

void SetText(int32_t id, const std::u16string& text) {
    if (InterfaceWindow* const window = gPane->GetWindow(kBaseId + id)) window->SetClientDrawText(const_cast<char16_t*>(text.c_str()));
}

// The text's width in the UI's units.
int32_t TextUnits(const std::u16string& text) {
    InterfaceFont* const font = GetFontTableEntry(4);
    if (font == nullptr || gUIRealScreenWidth <= 0 || text.empty()) return 0;
    return font->GetWidth(text.c_str(), 0, static_cast<int16_t>(text.size() - 1)) * 2048 / gUIRealScreenWidth;
}

// The game gives the staff its own cheats make no name. They show as their job and their place in the park's table of things,
// which stays theirs until they leave, also in a saved park.
std::u16string RowText(const Worker& worker) {
    std::u16string name = StaffOf(worker)->GetName(), where = worker.zone != 0 ? u"   #" + Number(worker.zone) : u"   free";
    if (name.empty()) {
        name = JobName(false);
        where = u" " + Number(worker.id) + where;
    }
    if (TextUnits(name + where) <= kRowText) return name + where;
    while (name.size() > 1 && TextUnits(name + u"." + where) > kRowText) name.pop_back();
    return name + u"." + where;
}

void Refresh() {
    if (gPane == nullptr) return;
    const std::vector<Worker*> staff = StaffOfKind();
    const std::vector<Zone*> zones = ZonesOfKind();
    if (gDrawing != Drawing::New && SelectedZone() == nullptr) gZone = zones.empty() ? 0 : zones.front()->id;
    if (SelectedWorker() == nullptr) gWorker = staff.empty() ? 0 : staff.front()->id;
    const int32_t count = static_cast<int32_t>(staff.size());
    gPage = std::clamp(gPage, 0, std::max(0, (count - 1) / kRows));
    SetText(kTitle, Letters(JobName(true), true));
    for (int32_t i = 0; i < kRows; ++i) {
        auto* const button = static_cast<InterfaceButton*>(gPane->GetWindow(kBaseId + kRow + i));
        const int32_t index = gPage * kRows + i;
        button->Show(index < count ? 1 : 0);
        if (index >= count) continue;
        SetText(kRow + i, RowText(*staff[index]));
        button->SetState(staff[index]->id == gWorker ? 1 : 0, 1);
    }
    const Zone* const zone = SelectedZone();
    SetText(kZoneText, zone != nullptr ? u"ZONE #" + Number(zone->id) + u"   " + Number(StaffIn(*zone)) + u" staff"
                       : zones.empty() ? u"No patrol zones" : u"New zone");
    std::u16string page = Number(count == 0 ? 0 : gPage * kRows + 1) + u"-" + Number(std::min(count, (gPage + 1) * kRows));
    const std::u16string of = u" / " + Number(count);
    if (TextUnits(page + of) <= kPageUnits) page += of;
    SetText(kPageText, page);
}

InterfaceWindow* Button(InterfaceWindow* parent, int32_t id, int32_t left, int32_t top, int32_t right, int32_t bottom, const char16_t* label) {
    InterfaceWindow* const window = parent->CreateObject(2, parent == gPane ? 0x401 : 1, kBaseId + id, left, top, right, bottom);
    MAKECOLUMNBUTTON(window, const_cast<char16_t*>(label), 4, 0xb0, 0xc8, 0xd8, -1);
    static_cast<InterfaceButton*>(window)->SetTextDownColour({0xff, 0xf0, 0x40, 0xff});
    window->setZ(static_cast<int16_t>(parent->mZ + 3));
    return window;
}

void Caption(int32_t id, int32_t left, int32_t top, int32_t right, int32_t bottom, const char16_t* label) {
    InterfaceWindow* const window = gPane->CreateObject(1, 0x401, kBaseId + id, left, top, right, bottom);
    window->SetClientDrawObject(new InterfaceTextObjectSprite(nullptr));
    window->SetFont(GetFontTableEntry(4));
    window->SetFontJust(1, 1);
    window->SetFontWrap(0, 0);
    window->SetFontColour(0xb0, 0xc8, 0xd8, 0xff);
    window->setZ(static_cast<int16_t>(gPane->mZ + 3));
    window->SetClientDrawText(const_cast<char16_t*>(label));
}

// Beside the map's own buttons, which it leaves free: the round ones that move the map start at 1079.
void MakePane() {
    gPane = gRoot->CreateObject(1, 1, kPaneId, 100, 90, 665, 1060);
    gPane->SetDrawObject(DrawObjectLibrary::FindDrawObject(const_cast<char*>("!frame")));
    gPane->setZ(static_cast<int16_t>(gRoot->mZ + 15));
    gPane->SetCallbackFunction(PaneMsg);
    Caption(kTitle, 25, 20, 535, 70, u"");
    Button(gPane, kPrevKind, 25, 75, 270, 127, u"< Staff type");
    Button(gPane, kNextKind, 285, 75, 535, 127, u"Staff type >");
    Caption(kZoneText, 25, 132, 535, 182, u"");
    Button(gPane, kPrevZone, 25, 186, 270, 238, u"< Zone");
    Button(gPane, kNextZone, 285, 186, 535, 238, u"Zone >");
    for (int32_t i = 0; i < kRows; ++i) Button(gPane, kRow + i, 25, 246 + i * 52, 535, 294 + i * 52, u"");
    Button(gPane, kPrevPage, 25, 668, 155, 718, u"< Staff");
    Caption(kPageText, 160, 668, 400, 718, u"");
    Button(gPane, kNextPage, 405, 668, 535, 718, u"Staff >");
    Button(gPane, kNewZone, 25, 728, 270, 782, u"(N)ew zone");
    Button(gPane, kRedraw, 285, 728, 535, 782, u"Redraw zone");
    Button(gPane, kAssign, 25, 788, 270, 842, u"(A)ssign staff");
    Button(gPane, kFree, 285, 788, 535, 842, u"Free roam");
    Button(gPane, kDelete, 25, 848, 270, 902, u"Delete zone");
    Button(gPane, kCloseList, 285, 848, 535, 902, u"Close list");
    Caption(kHint, 25, 910, 535, 950, u"Double-click: staff panel");
}

// The list and the map as they are now, and the notice (or what to do) in the map's own title line.
void ShowAll() {
    Refresh();
    gUI2DMap.UpdateMap();
    InterfaceWindow* const title = gRoot->GetWindow(kMapTitle);
    if (title == nullptr) return;
    const std::u16string text = !gNotice.empty() ? gNotice : gShown ? u"Choose staff and a numbered patrol zone." : u"";
    title->SetClientDrawText(const_cast<char16_t*>(text.c_str()));
}

// The end of the drawing, done or not. A new zone that was not made leaves selected what was before.
void StopDrawing() {
    if (gDrawing == Drawing::New && gZone == 0) gZone = gZoneBefore;
    gDrawing = Drawing::None;
    gDragging = false;
}

void ShowList(bool shown) {
    gShown = shown;
    StopDrawing();
    gNotice.clear();
    gClickedWorker = 0;
    if (shown) {
        if (gPane == nullptr) MakePane();
        ReadPark();
    } else {
        WriteZones();
    }
    gPane->Show(shown ? 1 : 0);
    if (InterfaceWindow* const toggle = gRoot->GetWindow(kBaseId + kToggle)) toggle->Show(shown ? 0 : 1);
    gRoot->CaptureKb(0);
    ShowAll();
}

void SetKind(int32_t kind) {
    StopDrawing();
    gKind = kind;
    gPage = gZone = gWorker = 0;
}

void NextWorker(bool back) {
    const std::vector<Worker*> staff = StaffOfKind();
    if (staff.empty()) return;
    const int32_t count = static_cast<int32_t>(staff.size());
    int32_t index = 0;
    while (index < count && staff[index]->id != gWorker) ++index;
    index = index == count ? 0 : (index + (back ? count - 1 : 1)) % count;
    gWorker = staff[index]->id;
    gPage = index / kRows;
}

void NextZone(bool back) {
    StopDrawing();
    const std::vector<Zone*> zones = ZonesOfKind();
    if (zones.empty()) return;
    const size_t count = zones.size();
    size_t index = 0;
    while (index < count && zones[index]->id != gZone) ++index;
    index = index == count ? 0 : (index + (back ? count - 1 : 1)) % count;
    gZone = zones[index]->id;
}

void StartDrawing(Drawing what) {
    StopDrawing();
    if (what == Drawing::Change && SelectedZone() == nullptr) {
        gNotice = u"Choose a zone to redraw.";
    } else if (what == Drawing::New && gZones.size() >= static_cast<size_t>(kMaxZones)) {
        gNotice = u"No more zones: delete one first.";
    } else {
        gDrawing = what;
        if (what == Drawing::New) {
            gZoneBefore = gZone;
            gZone = 0;
        }
        gNotice = u"Drag on the map. Right-click cancels.";
    }
}

void DeleteZone() {
    const Zone* const zone = SelectedZone();
    if (zone == nullptr) return;
    const int32_t id = zone->id;
    for (Worker& worker : gWorkers)
        if (worker.zone == id) SendTo(worker, nullptr);
    gZones.erase(std::remove_if(gZones.begin(), gZones.end(), [id](const Zone& other) { return other.id == id; }), gZones.end());
    StopDrawing();
    gUnsaved = gFileBehind = true;
    gNotice = u"Zone removed; its staff roam freely.";
}

// A row was clicked. The second click in time closes the map and opens the worker's own panel: true.
bool ClickRow(int32_t row) {
    const std::vector<Worker*> staff = StaffOfKind();
    const size_t index = static_cast<size_t>(gPage * kRows + row);
    if (index >= staff.size()) return false;
    const Worker worker = *staff[index];
    const uint32_t now = static_cast<uint32_t>(IveGotTicks());
    const bool second = gClickedWorker == worker.id && static_cast<int32_t>(now - gClickedAt) < gUIDoubleClickTime;
    gWorker = gClickedWorker = worker.id;
    gClickedAt = now;
    if (!second) return false;
    CStaff* const person = StaffOf(worker);
    UI_SendMessage(gRoot, kMsgClose, 0, 0);
    UIMain_GotoStatusPanelForThing(person);
    return true;
}

// A button of the list, or its key.
void Press(int32_t button) {
    gNotice.clear();
    if (button >= kRow && button < kRow + kRows) {
        if (ClickRow(button - kRow)) return;
    } else {
        gClickedWorker = 0;
    }
    const int32_t kind = static_cast<int32_t>(std::find(std::begin(kKinds), std::end(kKinds), gKind) - std::begin(kKinds));
    switch (button) {
    case kPrevKind: SetKind(kKinds[(kind + 3) % 4]); break;
    case kNextKind: SetKind(kKinds[(kind + 1) % 4]); break;
    case kPrevZone: NextZone(true); break;
    case kNextZone: NextZone(false); break;
    case kPrevPage: --gPage; break;
    case kNextPage: ++gPage; break;
    case kNewZone: StartDrawing(Drawing::New); break;
    case kRedraw: StartDrawing(Drawing::Change); break;
    case kAssign:
        if (Worker* const worker = SelectedWorker()) {
            const Zone* const zone = SelectedZone();
            if (zone != nullptr) {
                SendTo(*worker, zone);
                gUnsaved = true;
            }
            gNotice = zone != nullptr ? JobName(false) + u" assigned to zone #" + Number(zone->id) : u"Create or choose a zone first.";
        }
        break;
    case kFree:
        if (Worker* const worker = SelectedWorker()) {
            SendTo(*worker, nullptr);
            gUnsaved = true;
            gNotice = JobName(false) + u" now roams freely.";
        }
        break;
    case kDelete: DeleteZone(); break;
    case kCloseList: ShowList(false); return;
    default: break;
    }
    WriteZones();
    gRoot->CaptureKb(0);
    ShowAll();
}

int32_t PaneMsg(InterfaceWindow* window, int32_t message, int32_t a, int32_t b) {
    if (message != kMsgButton || window != gPane || !gShown) return window->CallDefaultWindowHandler(message, a, b);
    Press(a - kBaseId);
    return 0;
}

// ---- the map

// The map cell under the pointer, worked out as CUI2DMap::MapAreaCallbackResult does, and kept inside the map's border.
void PointedCell(CUI2DMap* map, float pixels, int32_t& cellX, int32_t& cellY) {
    const float across = gPortWideMap ? static_cast<float>(gUIUnitWidth) : 2048.0f, down = gPortWideMap ? static_cast<float>(gUIUnitHeight) : 1536.0f;
    const float screenW = static_cast<float>(gScreenWidth), screenH = static_cast<float>(gScreenHeight);
    const int32_t mapW = Field<int32_t>(map, 0x24), mapH = Field<int32_t>(map, 0x28);
    const float zoom = Field<float>(map, 0x5c) * pixels;
    const float mouseX = static_cast<float>(Field<int32_t>(map, 0x10)) * screenW / across;
    const float mouseY = (down - static_cast<float>(Field<int32_t>(map, 0x14))) * screenH / down;
    const float x = Field<float>(map, 0x54) + (mouseX - 0.5f * screenW) / (zoom * (480.0f / static_cast<float>(mapW)));
    const float y = Field<float>(map, 0x58) + (mouseY - 0.5f * screenH) / (zoom * (425.0f / static_cast<float>(mapH)));
    // Clamped before the cast, which has no answer for a number out of range.
    const auto cell = [](float at, int32_t size) { return static_cast<int32_t>(std::clamp(at, 1.0f, std::max(1.0f, static_cast<float>(std::min(126, size - 2))))); };
    cellX = cell(x, mapW);
    cellY = cell(y, mapH);
}

void SetPointer(CUI2DMap* map, int32_t position) {
    Field<int32_t>(map, 0x10) = static_cast<int32_t>(static_cast<uint32_t>(position) >> 16);
    Field<int32_t>(map, 0x14) = static_cast<int32_t>(static_cast<uint32_t>(position) & 0xffff);
}

// The dragged box becomes the new zone, or the selected one's place, and then its staff's too.
void EndDrag() {
    const int32_t x0 = std::min(gFromX, gToX), y0 = std::min(gFromY, gToY), x1 = std::max(gFromX, gToX), y1 = std::max(gFromY, gToY);
    Zone* zone = gDrawing == Drawing::Change ? SelectedZone() : nullptr;
    StopDrawing();
    if (!LLCC_IsPatrolAreaLegal(x0, y0, x1, y1)) {
        gNotice = u"No accessible park land in that area.";
        return;
    }
    if (zone == nullptr) {
        gZones.push_back({NewId(), gKind, x0, y0, x1, y1});
        zone = &gZones.back();
    } else {
        *zone = {zone->id, zone->kind, x0, y0, x1, y1};
        for (Worker& worker : gWorkers)
            if (worker.zone == zone->id) SendTo(worker, zone);
    }
    gZone = zone->id;
    gUnsaved = gFileBehind = true;
    const int32_t staff = StaffIn(*zone);
    gNotice = u"Zone #" + Number(gZone);
    if (staff == 0) gNotice += u" ready. Select staff, then Assign.";
    else gNotice += u" redrawn. Its " + Number(staff) + u" " + Letters(JobName(staff > 1), false) + (staff > 1 ? u" keep to it." : u" keeps to it.");
    WriteZones();
}

// The zone at the cell, and the next one there when it was selected already.
void SelectAt(int32_t x, int32_t y) {
    std::vector<int32_t> hit;
    for (const Zone* zone : ZonesOfKind())
        if (x >= zone->x0 && x <= zone->x1 && y >= zone->y0 && y <= zone->y1) hit.push_back(zone->id);
    if (hit.empty()) return;
    const auto at = std::find(hit.begin(), hit.end(), gZone);
    gZone = at == hit.end() || at + 1 == hit.end() ? hit.front() : *(at + 1);
}

}  // namespace

void PatrolManagerOpen(InterfaceWindow* panel) {
    gRoot = panel;
    gPane = nullptr;
    gShown = false;
    gUnsaved = false;
    gNotice.clear();
    // The staff the map itself shows (its +0x1c), else cleaners.
    const int32_t filter = Field<int32_t>(&gUI2DMap, 0x1c);
    SetKind(filter == 1 ? 4 : filter == 3 ? 7 : filter == 4 ? 6 : 5);
    Button(panel, kToggle, 105, 95, 480, 163, u"Patrol manager");
}

void PatrolManagerClose(InterfaceWindow* panel) {
    if (panel != gRoot) return;
    WriteZones();
    gRoot = gPane = nullptr;
    gShown = false;
    StopDrawing();
    gWorkers.clear();
    gZones.clear();
}

bool PatrolManagerShown() { return gShown; }

bool PatrolManagerPanel(InterfaceWindow* panel, int32_t message, int32_t a, int32_t b) {
    if (gRoot == nullptr || panel != gRoot) return false;
    if (message == kMsgButton && a == kBaseId + kToggle) {
        ShowList(true);
        return true;
    }
    if (!gShown) return false;
    if (message == kMsgCheckButton) {   // the map's own choice of staff; the map goes on with it
        const int32_t kind = a == 0x98f ? 5 : a == 0x98e ? 4 : a == 0x98c ? 7 : a == 0x98d ? 6 : 0;
        if (kind != 0) {
            SetKind(kind);
            gNotice.clear();
            ShowAll();
        }
        return false;
    }
    if (message != kMsgKeyDown && message != kMsgKeyUp) return false;
    const int32_t modifiers = (static_cast<uint32_t>(b) >> 16) & 0xff;
    const bool down = message == kMsgKeyDown;
    if (a == 0x1b && modifiers == 0 && gDrawing != Drawing::None) {   // the map closes on the key's release
        if (!down) {
            StopDrawing();
            gNotice = u"Drawing cancelled.";
            ShowAll();
        }
        return true;
    }
    // A letter comes as its upper-case character; 'a' and 'n' are key codes of the number pad. Shift may be held, the other modifiers not.
    if ((modifiers & 0x3c) != 0) return false;
    if (a == '\t') {
        if (down) {
            gNotice.clear();
            gClickedWorker = 0;
            NextWorker((modifiers & 3) != 0);
            ShowAll();
        }
        return true;
    }
    if (a != 'A' && a != 'N') return false;
    if (down) Press(a == 'A' ? kAssign : kNewZone);
    return true;
}

bool PatrolManagerMap(CUI2DMap* map, InterfaceWindow* window, int32_t message, int32_t a, int32_t b, float pixels) {
    if (!gShown) return false;
    int32_t x = 0, y = 0;
    switch (message) {
    case kMsgEnter:
    case kMsgMove:
        SetPointer(map, a);
        if (gDragging) {
            PointedCell(map, pixels, x, y);
            if (x != gToX || y != gToY) {
                gToX = x;
                gToY = y;
                map->UpdateMap();
            }
        }
        window->CallDefaultWindowHandler(message, a, b);
        return true;
    case kMsgPress:
        if (gDrawing == Drawing::None || (a != 0 && a != 1)) return false;
        if (a == 1) {
            StopDrawing();
            gNotice = u"Drawing cancelled.";
            ShowAll();
            return true;
        }
        SetPointer(map, b);
        PointedCell(map, pixels, gFromX, gFromY);
        gToX = gFromX;
        gToY = gFromY;
        gDragging = true;
        map->UpdateMap();
        return true;
    case kMsgRelease:   // it comes here wherever the pointer is by now
        if (a != 0 || !gDragging) return false;
        SetPointer(map, b);
        PointedCell(map, pixels, gToX, gToY);
        EndDrag();
        ShowAll();
        return true;
    case kMsgClick:
        if (a != 0) return false;
        SetPointer(map, b);
        PointedCell(map, pixels, x, y);
        SelectAt(x, y);
        gNotice.clear();
        ShowAll();
        return true;
    default:
        return false;
    }
}

namespace {

// The map's picture as a place to draw on. The pixels are written here and not with the original's drawing functions: its
// CColour::GetFormattedValue leaves one bit of what the map's 16-bit format shows as red, too little for the zones' colours.
struct Picture {
    const TbRenderArea& area;
    const TbRect& clip;
    int32_t bytes;   // of a pixel

    // The colour in the picture's own format, opaque: each of the four masks takes the top bits of its part.
    uint32_t Value(const uint8_t (&rgb)[3]) const {
        uint32_t value = 0;
        for (int32_t i = 0; i < 4; ++i) {
            uint32_t mask = 0;
            std::memcpy(&mask, area.mF00 + 4 * i, 4);
            if (mask == 0) continue;
            const uint32_t lowest = mask & (~mask + 1);
            value |= static_cast<uint32_t>(static_cast<uint64_t>(i < 3 ? rgb[i] : 255) * (mask / lowest) / 255) * lowest;
        }
        return value;
    }
    void Fill(int32_t left, int32_t bottom, int32_t right, int32_t top, uint32_t value) const {   // the last column and row not included
        for (int32_t y = std::max(bottom, clip.top); y < std::min(top, clip.bottom); ++y)
            for (int32_t x = std::max(left, clip.left); x < std::min(right, clip.right); ++x)
                std::memcpy(area.mData + y * static_cast<int32_t>(area.mStride) + x * bytes, &value, static_cast<size_t>(bytes));
    }
    void Frame(int32_t left, int32_t bottom, int32_t right, int32_t top, int32_t line, uint32_t value) const {
        Fill(left, bottom, right, std::min(bottom + line, top), value);
        Fill(left, std::max(top - line, bottom), right, top, value);
        Fill(left, bottom, std::min(left + line, right), top, value);
        Fill(std::max(right - line, left), bottom, right, top, value);
    }
};

struct Dot { int32_t x, y; };   // the middle of a person's dot, on the map's picture

// The dots the map shows (CUI2DMapSprite::UpdateVisibilityAndColour's rule). They are sprites over the finished picture, so a
// number can only stand clear of them.
std::vector<Dot> ShownDots(CUI2DMap* map, int32_t perX, int32_t perY) {
    using SpriteList = TbTList<CUI2DMapSprite*, CUI2DMapSprite*>;
    std::vector<Dot> dots;
    SpriteList* list = nullptr;
    std::memcpy(&list, map->mBytes + 0x20080, sizeof(list));
    if (list == nullptr) return dots;
    for (const SpriteList::CNode* node = list->mHead; node != nullptr; node = node->mNext) {
        const CUI2DMapSprite* const sprite = node->mData;
        const bool shown = (sprite->mMode == 1 && (Field<uint32_t>(map, 0x18) & static_cast<uint32_t>(sprite->mMatch)) != 0) ||
                           (sprite->mMode == 2 && Field<int32_t>(map, 0x1c) == sprite->mMatch) || (sprite->mMode == 3 && Field<int32_t>(map, 0x20) == sprite->mMatch);
        if (!shown || sprite->mKind < 0 || sprite->mKind > 2) continue;   // the others are the areas round a thing
        dots.push_back({15 + static_cast<int32_t>(static_cast<float>(perX) * sprite->mX), 42 + static_cast<int32_t>(static_cast<float>(perY) * sprite->mY)});
    }
    return dots;
}

}  // namespace

void PatrolManagerDraw(CUI2DMap* map, bfl::draw::CDraw& draw) {
    const TbRenderArea& area = draw.mViewPort;
    if (!gShown || area.mData == nullptr || area.mPalettised != 0 || area.mDepth < 16 || area.mDepth > 32) return;
    const Picture picture{area, draw.mClipRect, static_cast<int32_t>((area.mDepth + 7) / 8)};
    // The cells' places on the map's picture, as UpdateAllDrawRelated has them.
    const int32_t perX = static_cast<int32_t>(480.0f / static_cast<float>(Field<int32_t>(map, 0x24)));
    const int32_t perY = static_cast<int32_t>(425.0f / static_cast<float>(Field<int32_t>(map, 0x28)));
    const std::vector<Dot> dots = ShownDots(map, perX, perY);
    const auto box = [&](const Zone& zone, bool selected) {
        // Blue, red, violet, light blue, orange, white; the selected one yellow. All in steps of 17, which the picture's 4 bits hold.
        static constexpr uint8_t kPalette[6][3] = {{68, 136, 255}, {255, 68, 68}, {204, 102, 255}, {68, 238, 238}, {255, 153, 51}, {255, 255, 255}};
        static constexpr uint8_t kSelected[3] = {255, 255, 0}, kBlack[3] = {0, 0, 0};
        const uint32_t colour = picture.Value(selected ? kSelected : kPalette[(zone.id - 1) % 6]), black = picture.Value(kBlack);
        const int32_t x0 = 15 + perX * zone.x0, y0 = 42 + perY * zone.y0, x1 = 15 + perX * (zone.x1 + 1), y1 = 42 + perY * (zone.y1 + 1);
        picture.Frame(x0, y0, x1, y1, selected ? 2 : 1, colour);
        // The number, in digits of 3 by 5 dots, in the zone's upper left corner. The picture's rows go up the screen, so a digit's
        // first row has the highest y. A dot is 3 pixels of the picture, which 640x480 still shows, or 2 in a small zone; when that
        // is too large as well, the number stands on top of the zone.
        static constexpr const char* kDigits[10] = {"111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
                                                    "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111"};
        const std::string number = std::to_string(zone.id);
        const int32_t dotsAcross = 4 * static_cast<int32_t>(number.size()) + 1, dotsDown = 7;   // with a dot of black round each digit
        const auto fits = [&](int32_t dot) { return dotsAcross * dot + 4 <= x1 - x0 && dotsDown * dot + 4 <= y1 - y0; };
        const int32_t dot = fits(3) ? 3 : 2, wide = dotsAcross * dot, high = dotsDown * dot;
        const bool inside = fits(dot);
        int32_t left = x0 + (inside ? 2 : 0), top = inside ? y1 - 2 : y1 + high;
        // From there it moves aside for a person's dot, 4 pixels round and one to spare: along the zone's upper side, then its lower
        // one; from the top of a small zone up, then along. With no free place at all it stays in the corner.
        constexpr int32_t kClear = 5;
        const auto covered = [&](int32_t x, int32_t y) {
            return std::any_of(dots.begin(), dots.end(), [&](const Dot& at) {
                return at.x > x - kClear && at.x < x + wide + kClear && at.y > y - high - kClear && at.y < y + kClear;
            });
        };
        const int32_t firstX = left, firstY = top, lastX = inside ? x1 - 2 - wide : x0 + wide, rows = inside ? 2 : 2 * kClear;
        bool found = false;
        for (int32_t row = 0; row < rows && !found; ++row) {
            const int32_t y = inside ? (row == 0 ? firstY : y0 + 2 + high) : firstY + row;
            for (int32_t x = firstX; x <= lastX && !found; ++x) {
                if (covered(x, y)) continue;
                left = x;
                top = y;
                found = true;
            }
        }
        const auto fill = [&](int32_t column, int32_t row, int32_t columns, int32_t rowsDown, uint32_t with) {
            picture.Fill(left + column * dot, top - (row + rowsDown) * dot, left + (column + columns) * dot, top - row * dot, with);
        };
        fill(0, 0, dotsAcross, dotsDown, black);
        for (int32_t digit = 0; digit < static_cast<int32_t>(number.size()); ++digit)
            for (int32_t i = 0; i < 15; ++i)
                if (kDigits[number[static_cast<size_t>(digit)] - '0'][i] == '1') fill(1 + 4 * digit + i % 3, 1 + i / 3, 1, 1, colour);
    };
    for (const Zone* zone : ZonesOfKind()) box(*zone, zone->id == gZone);
    if (!gDragging) return;
    box({gDrawing == Drawing::Change ? gZone : NewId(), gKind, std::min(gFromX, gToX), std::min(gFromY, gToY), std::max(gFromX, gToX),
         std::max(gFromY, gToY)}, true);
}

