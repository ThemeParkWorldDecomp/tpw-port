// CheatMenu.cpp: the cheat-menu mod's panel for the game's own cheats, a button for each that does something (TPW_MOD_HOOK cheat_menu).
// Not the original's: the game calls it only with gModCheatMenu set (include/CheatMenu.h). The buttons run the actions of
// the original's cheat keys (gKeyEntriesCheat, src/game/keyboard.cpp), and the switch at the top is the original's cheat
// mode (CCheat). Only "Call 500 test visitors" is the mod's own.

// TPW_PORT_FIX mods CheatMenu.cpp | Mac: no such file | Port: TPW_MOD_HOOK cheat_menu (gModCheatMenu, include/CheatMenu.h; off, nothing here runs): the panel for the game's cheats, with a button for each that does something | Why: tpw-mods cheat-menu, contributed by CornyDonkeh

#include "CheatMenu.h"

#include "analyser.h"
#include "Cheat.h"
#include "FS_Online.h"
#include "InterfaceWindow.h"
#include "intrface.h"
#include "keyboard.h"
#include "LargeCrowds.h"
#include "MainWindowCallback.h"
#include "MapCell.h"
#include "Mouse.h"
#include "TbGraphicFile.h"
#include "TbITable.h"
#include "Text.h"
#include "ThingReceivers.h"
#include "UI_Base.h"
#include "ui_controls.h"
#include "ui_DrawObject.h"
#include "ui_main.h"
#include "ui_tooltip.h"
#include "World.h"
#include <algorithm>
#include <cstdint>
#include <new>
#include <string>

namespace {

enum class Place { None, Path, Ride };   // where a cheat that needs a place in the park wants it

struct Cheat {
    int32_t id;   // the original's action (gKeyEntriesCheat), or kCallVisitors
    int32_t tab;
    const char16_t* name;
    Place place = Place::None;
    int32_t things = 0;   // how many people it makes
    int32_t job = -1;     // the job whose name in the game takes the name's place after "Spawn" (Name), or -1
};

enum Tab : int32_t { kMoney, kPeople, kPark, kWeather, kTickets, kEvents, kTabs };

constexpr const char16_t* kTabNames[kTabs] = {u"Money", u"People", u"Park", u"Weather", u"Tickets", u"Events"};
constexpr const char16_t* kTabNotes[kTabs] = {
    u"The bank's own rules decide on a loan.",
    u"Spawn buttons let you click a path. Visitor cheats open closed gates first.",
    u"Placement buttons let you choose a path or ride.",
    u"Make the weather worse or better, or hand it back to the game.",
    u"Each ticket can be earned once. Tickets stay earned in all your parks.",
    u"The strike and bankruptcy buttons cannot be undone. Bankruptcy ends this park.",
};

constexpr int32_t kCallVisitors = 1000, kSpawnVisitor = 13, kSpawnFive = 14, kPopulatePark = 15;

// Action 40 (force_ride_worn) does nothing in the original and has no button.
constexpr Cheat kCheats[] = {
    {28, kMoney, u"Add $10,000"},
    {24, kMoney, u"Apply for loan 1"},
    {25, kMoney, u"Apply for loan 2"},
    {26, kMoney, u"Apply for loan 3"},
    {27, kMoney, u"Apply for loan 4"},
    {kCallVisitors, kPeople, u"Call 500 test visitors"},
    {kSpawnVisitor, kPeople, u"Spawn one visitor", Place::Path, 1},
    {kSpawnFive, kPeople, u"Spawn five visitors", Place::Path, 5},
    {kPopulatePark, kPeople, u"Populate park (adds staff too)"},
    {18, kPeople, u"Spawn guard", Place::Path, 1, 6},
    {19, kPeople, u"Spawn scientist", Place::Path, 1, 8},
    {20, kPeople, u"Spawn mechanic", Place::Path, 1, 2},
    {21, kPeople, u"Spawn cleaner", Place::Path, 1, 0},
    {22, kPeople, u"Spawn entertainer", Place::Path, 1, 4},
    {23, kPeople, u"Spawn one of each staff", Place::Path, 5},
    {11, kPark, u"Complete all research"},
    {12, kPark, u"Undo research cheat"},
    {10, kPark, u"Clean all litter"},
    {8, kPark, u"Drop litter", Place::Path},
    {9, kPark, u"Drop vomit", Place::Path},
    {39, kPark, u"Break down a ride", Place::Ride},
    {0, kWeather, u"Weather -1"},
    {1, kWeather, u"Weather +1"},
    {2, kWeather, u"Weather -10"},
    {3, kWeather, u"Weather +10"},
    {5, kWeather, u"Weather off (100)"},
    {4, kWeather, u"Restore normal weather"},
    {6, kWeather, u"Toggle real-time lighting"},
    {7, kWeather, u"Toggle frame rate"},
    {29, kTickets, u"Local golden ticket 1"},
    {30, kTickets, u"Local golden ticket 2"},
    {31, kTickets, u"Local golden ticket 3"},
    {32, kTickets, u"Local golden ticket 4"},
    {33, kTickets, u"Local golden ticket 5"},
    {34, kTickets, u"Local golden ticket 6"},
    {35, kTickets, u"Global golden ticket 1"},
    {36, kTickets, u"Global golden ticket 2"},
    {37, kTickets, u"Global golden ticket 3"},
    {38, kTickets, u"Global golden ticket 4"},
    {41, kEvents, u"Staff strike + month costs"},
    {16, kEvents, u"Play / stop winning scene"},
    {17, kEvents, u"Start bankruptcy scene"},
};

constexpr int32_t kMenuId = 0x70200, kTitleId = kMenuId + 1, kSwitchId = kMenuId + 2, kNoteId = kMenuId + 3;
constexpr int32_t kCloseId = kMenuId + 4, kHintId = kMenuId + 5, kTabId = kMenuId + 10, kCheatId = kMenuId + 30;
constexpr int32_t kPromptId = kMenuId + 80, kPromptTextId = kMenuId + 81;
constexpr int32_t kRows = 10;   // the cheat buttons of a tab

constexpr int32_t kMsgClose = 4, kMsgCheck = 5, kMsgRemoved = 0x14, kMsgFrame = 0x1e, kMsgButton = 0x100;
constexpr int32_t kMsgRelease = 0x10004, kMsgPress = 0x10005, kMsgKeyDown = 0x1000a, kMsgKeyUp = 0x1000b;
constexpr int32_t kKeyF10 = 0x79, kKeyEscape = 27;

// The thing table's free rows (src/game/World.cpp) kept for the game: a full table breaks the game's lists.
constexpr int32_t kSpareThings = 64;
constexpr int32_t kParkFull = 1500;   // CArrival::HowManyPeople's limit of visitors, without the large-crowds mod

InterfaceWindow* gMenu;     // children of the game window; each is forgotten when it is told of its removal
InterfaceWindow* gPrompt;
int32_t gTab = kMoney;
const Cheat* gWaiting;      // the cheat that waits for a click in the park
int32_t gEatRelease = -1;   // the mouse button whose press was the menu's

// In a park that is the player's own: not online, where other people play, and not in first person, the main menu or the
// bankruptcy scene.
bool Available() {
    return gGameWindow != nullptr && gWorld != nullptr && gGameWorld != nullptr && TheGameType().mType != kGameTypeOnline &&
           MainMenuUp() == 0 && gBankruptWindow == nullptr && gWorld->mF1DA738 != 4 &&
           (gFirstPersonWindow == nullptr || (gFirstPersonWindow->GetAttr() & 1) == 0);
}

// The game's own cheat mode, built on first use as start_cheating (src/game/keyboard.cpp) does.
CCheat* CheatMode() {
    CCheat* cheat = reinterpret_cast<CCheat*>(gGameWinCheat);
    if (gGameWinCheatGuard == 0) {
        new (cheat) CCheat;
        gGameWinCheatGuard = 1;
    }
    return cheat;
}

// The golden ticket keys work without cheat mode in the original too (gKeyEntriesDebug).
bool Allowed(int32_t tab) { return tab == kTickets || CheatMode()->IsCheating() != 0; }

int32_t FreeThings() {
    int32_t count = 0;
    for (const CThingArrayEntry* entry = gFreeThingHead; entry != nullptr; entry = entry->mNextFree) ++count;
    return count - kSpareThings;
}

// One for each cell CWorld::PopulatePark may put a person on.
int32_t PopulateParkThings() {
    int32_t count = 0;
    for (int32_t x = 0; x < 0x80; ++x) {
        for (int32_t y = 0; y < 0x80; ++y) {
            if (CMap::IsXYValid(x, y) == 0) continue;
            const CMapCell& cell = gGameWorld->mMapCells[x + y * 0x80];
            if (cell.IsEntrance() != 0 || cell.IsPath() != 0) ++count;
        }
    }
    return count;
}

bool RoomFor(const Cheat& cheat) {
    const int32_t things = cheat.id == kPopulatePark ? PopulateParkThings() : cheat.things;
    if (things == 0) return true;
    const bool visitors = cheat.id == kPopulatePark || cheat.id == kSpawnVisitor || cheat.id == kSpawnFive;
    if (visitors && tpw::LargeCrowdsInPlay() && things > tpw::LargeCrowdsRoom()) return false;
    return things <= FreeThings();
}

// Up to 500 more visitors for the arrival vehicle, which lets one out each turn, as it does with its own. Answers how many:
// no more than the park's limit and the thing table have room for.
int32_t CallVisitors() {
    CArrival& arrival = gGameWorld->mArrival;
    CParkAnalyser* const analyser = gGameWorld->GetParkAnalyser();
    const int32_t waiting = std::max(0, arrival.mPeopleOnBus);
    const int32_t most = tpw::LargeCrowdsInPlay() ? tpw::LargeCrowdsRoom() : kParkFull - analyser->GetVisitorsInPark(0x14);
    const int32_t room = std::min(most, FreeThings()) - waiting;
    const int32_t added = std::min(500, room);
    if (added <= 0) return 0;
    if (gGameWorld->ParkGates_GetStatus() != 1) gGameWorld->SetParkOpenOrClosed(1, 0);
    arrival.mPeopleOnBus = waiting + added;
    arrival.mOffloading = 1;
    analyser->mHistory216D8.SetAtEnd(arrival.mPeopleOnBus);
    return added;
}

// Runs the cheat as its key does (CKeyTable::KeyUp); its answer.
int32_t Run(const Cheat& cheat) {
    if (!RoomFor(cheat)) return 0;
    if (cheat.id == kCallVisitors) return CallVisitors();
    for (const CKeyTableEntry& entry : gKeyEntriesCheat) {
        if (entry.mId == cheat.id && entry.mUpAction != nullptr) return reinterpret_cast<CKeyAction>(entry.mUpAction)(0);
    }
    return 0;
}

// What the menu calls the cheat. A job has the name the game gives it in its table of staff names, which differs between
// the editions (a cleaner is a janitor in the US). In another language than English the menu keeps its own words.
std::u16string Name(const Cheat& cheat) {
    constexpr uint32_t kPrimaryLanguage = 0x3ff, kEnglish = 9;   // of a Windows language id
    const TbITable* const jobs = static_cast<const TbITable*>(gText.mResourcePointers[17]);
    if (cheat.job < 0 || (gText.mLanguageId & kPrimaryLanguage) != kEnglish || jobs == nullptr || gText.mResourcePointers[1] == nullptr)
        return cheat.name;
    const char16_t* const job = UIMain_ConvertMulti(jobs->GetConstString(static_cast<uint32_t>(cheat.job)));
    if (job == nullptr || job[0] == 0) return cheat.name;
    std::u16string name = std::u16string(u"Spawn ") + job;
    char16_t& first = name[6];
    if (first >= u'A' && first <= u'Z') first = static_cast<char16_t>(first + (u'a' - u'A'));
    return name;
}

// ---- the windows

void SetText(InterfaceWindow* window, const char16_t* text) {
    if (window != nullptr) window->SetClientDrawText(const_cast<char16_t*>(text));
}

InterfaceWindow* AddText(InterfaceWindow* parent, int32_t id, int16_t left, int16_t top, int16_t right, int16_t bottom,
                         const char16_t* text, bool gold) {
    InterfaceWindow* const window = parent->CreateObject(1, 1, id, left, top, right, bottom);
    window->SetClientDrawObject(new InterfaceTextObjectSprite(nullptr));
    window->SetFont(GetFontTableEntry(4));
    window->SetFontJust(0, 1);
    window->SetFontWrap(1, 1);
    if (gold) window->SetFontColour(255, 235, 100, 255);
    else window->SetFontColour(176, 200, 216, 255);
    window->setZ(static_cast<int16_t>(parent->mZ + 3));
    SetText(window, text);
    return window;
}

void AddButton(int32_t id, int32_t left, int32_t top, int32_t width, int32_t height, const char16_t* text) {
    InterfaceWindow* const window =
        gMenu->CreateObject(2, 1, id, static_cast<int16_t>(left), static_cast<int16_t>(top),
                            static_cast<int16_t>(left + width), static_cast<int16_t>(top + height));
    MAKECOLUMNBUTTON(window, const_cast<char16_t*>(text), 4, 176, 200, 216, -1);
    static_cast<InterfaceButton*>(window)->SetTextDownColour(UI_RGBA{255, 235, 100, 255});
    window->setZ(static_cast<int16_t>(gMenu->mZ + 3));
}

// The cheat of the open tab's button `row`, or NULL.
const Cheat* CheatAt(int32_t row) {
    for (const Cheat& cheat : kCheats) {
        if (cheat.tab == gTab && row-- == 0) return &cheat;
    }
    return nullptr;
}

// The open tab's buttons and `note` below them; with no note, what the tab has to say.
void ShowTab(const char16_t* note) {
    const bool allowed = Allowed(gTab);
    SetText(gMenu->GetWindow(kSwitchId), CheatMode()->IsCheating() != 0 ? u"Cheats ON - click to disable" : u"Enable built-in cheats");
    for (int32_t i = 0; i < kTabs; ++i) static_cast<InterfaceButton*>(gMenu->GetWindow(kTabId + i))->SetState(i == gTab ? 1 : 0, 1);
    for (int32_t i = 0; i < kRows; ++i) {
        InterfaceWindow* const button = gMenu->GetWindow(kCheatId + i);
        const Cheat* const cheat = CheatAt(i);
        button->Show(cheat != nullptr ? 1 : 0);
        if (cheat == nullptr) continue;
        button->Enable(allowed ? 1 : 0);
        // The button's art has no disabled picture, and InterfaceButton leaves the text of a disabled one as it is.
        if (allowed) button->SetFontColour(176, 200, 216, 255);
        else button->SetFontColour(70, 130, 155, 255);
        SetText(button, Name(*cheat).c_str());
    }
    if (note == nullptr) note = allowed ? kTabNotes[gTab] : u"Enable cheats above. Cheat mode is saved with the park.";
    SetText(gMenu->GetWindow(kNoteId), note);
}

// The game's own hint line at the bottom of the screen says what a click on the thing under the pointer does. While a cheat
// waits the click is the menu's, so the line is empty; other windows' help, in the same place, is left alone.
void HideHint() {
    static char16_t empty[1] = {};
    if (gGameWinPointerIn != 0) SetHelpTextString(empty);
}
// The game writes its hint only when it changes (ContextMouse), so it is made to think that it has.
void HintAgain() {
    gGameWinWordC34 = 0;
    gGameWinWordC38 = -1;
}

// The waiting cheat is dropped. Its prompt goes with the next messages: this may be called from the prompt's own.
void StopWaiting() {
    gWaiting = nullptr;
    InterfaceWindow* const prompt = gPrompt;
    gPrompt = nullptr;
    if (prompt == nullptr) return;
    HintAgain();
    prompt->Show(0);
    UI_PostMessage(prompt, kMsgClose, 0, 0);
}

int32_t PromptMsg(InterfaceWindow* window, int32_t message, int32_t a, int32_t b) {
    if (window == gPrompt) {
        if (message == kMsgRemoved) {
            gPrompt = nullptr;
            gWaiting = nullptr;
            HintAgain();
        } else if (message == kMsgFrame) {
            if (gUIPanelWindow != nullptr || !Available()) StopWaiting();
            else HideHint();
        }
    }
    return window->CallDefaultWindowHandler(message, a, b);
}

// The space the text of AddText takes, in the UI's units, in lines of at most `most` units; `wrapped` when a line is broken
// for that.
struct Extent {
    int32_t across, down;
    bool wrapped;
};
Extent Measure(const char16_t* text, int32_t most) {
    constexpr int32_t kSpare = 8;   // for the parts of a pixel lost on the way to units and back
    const TbRect room = {0, 0, (most - kSpare) * gUIRealScreenWidth / 0x800, gUIRealScreenHeight};
    TbRect taken = {0, 0, 0, 0};
    UI_MeasureText(text, room, 4, 0, 0, 0, &taken);
    const bool wrapped = taken.right - taken.left > room.right;
    if (wrapped) UI_MeasureText(text, room, 4, 0, 0, 1, &taken);
    return {(taken.right - taken.left) * 0x800 / gUIRealScreenWidth + kSpare,
            (taken.bottom - taken.top) * 0x600 / gUIRealScreenHeight + kSpare, wrapped};
}

// The next click in the park says where. The prompt is as large as its text and stands at the top of the screen, in the
// middle between the money counter, whose width depends on the resolution's font, and the golden tickets. What is too long
// for one line there has a line for each sentence, if they fit.
void WaitForPlace(const Cheat& cheat) {
    UIMain_CheckPanel();   // the menu
    StopWaiting();
    const std::u16string where = Name(cheat) + (cheat.place == Place::Ride ? u": click a ride." : u": click a path.");
    const std::u16string cancel = u"Esc / right-click cancels.";
    std::u16string text = where + u" " + cancel;
    constexpr int32_t kMoneyId = 0x2f, kTicketsLeft = 1688, kGap = 15, kEdge = 20, kTop = 70, kTopEdge = 10;
    InterfaceWindow* const money = gGameWindow->GetWindow(kMoneyId);
    const int32_t from = (money != nullptr ? money->mRect.mRight : 760) + kGap, to = kTicketsLeft - kGap;
    Extent size = Measure(text.c_str(), to - from - 2 * kEdge);
    if (size.wrapped) {
        const std::u16string apart = where + u"\n" + cancel;
        const Extent two = Measure(apart.c_str(), to - from - 2 * kEdge);
        if (!two.wrapped) {
            text = apart;
            size = two;
        }
    }
    const int16_t left = static_cast<int16_t>((from + to - size.across) / 2), right = static_cast<int16_t>(left + size.across);
    const int16_t top = kTop + kTopEdge, bottom = static_cast<int16_t>(top + size.down);
    gPrompt = gGameWindow->CreateObject(1, 1, kPromptId, static_cast<int16_t>(left - kEdge), kTop, static_cast<int16_t>(right + kEdge),
                                        static_cast<int16_t>(bottom + kTopEdge));
    gPrompt->SetDrawObject(DrawObjectLibrary::FindDrawObject(const_cast<char*>("!f_plain")));
    gPrompt->setZ(static_cast<int16_t>(gGameWindow->mZ + 30));
    gPrompt->SetCallbackFunction(PromptMsg);
    AddText(gPrompt, kPromptTextId, left, top, right, bottom, text.c_str(), true);
    gWaiting = &cheat;
}

void Choose(const Cheat& cheat) {
    if (!Available() || !Allowed(cheat.tab)) return;
    if (!RoomFor(cheat)) {
        ShowTab(u"No change: the park has no room for more people.");
        return;
    }
    if (cheat.place != Place::None) {
        WaitForPlace(cheat);
        return;
    }
    // The scenes put up windows of their own.
    if (cheat.tab == kEvents) UIMain_CheckPanel();
    const int32_t result = Run(cheat);
    if (gMenu == nullptr) return;
    std::u16string note;
    if (cheat.id != kCallVisitors) {
        note = std::u16string(result != 0 ? u"Ran: " : u"No change: ") + Name(cheat);
    } else if (result > 0) {
        note = u"Called ";
        for (const char digit : std::to_string(result)) note += static_cast<char16_t>(digit);
        note += u" visitors. Close this menu and let the vehicle unload; they pay for their tickets.";
    } else {
        note = u"No visitors called: the park has no room for more.";
    }
    ShowTab(note.c_str());
}

int32_t MenuMsg(InterfaceWindow* window, int32_t message, int32_t a, int32_t b) {
    if (window != gMenu) return UIMain_DefaultPanelMsg(window, message, a, b);
    if (message == kMsgButton) {
        if (a == kCloseId) {
            UIMain_CheckPanel();
        } else if (a == kSwitchId) {
            CheatMode()->SetCheatStatus(CheatMode()->IsCheating() == 0);
            ShowTab(nullptr);
        } else if (a >= kTabId && a < kTabId + kTabs) {
            gTab = a - kTabId;
            ShowTab(nullptr);
        } else if (a >= kCheatId && a < kCheatId + kRows) {
            if (const Cheat* const cheat = CheatAt(a - kCheatId)) Choose(*cheat);
        }
        return 0;
    }
    if (message == kMsgCheck) {   // as the original's panels answer it (EntryPricePanelMsg)
        UI_SendMessage(window, kMsgClose, 0, 0);
        return 1;
    }
    // A status panel the menu took the place of goes a little later, and then leaves the game with no open panel.
    if (message == kMsgFrame && gUIPanelWindow == nullptr) UIMain_SetPanel(window);
    if (message == kMsgRemoved) gMenu = nullptr;
    return UIMain_DefaultPanelMsg(window, message, a, b);
}

void Open() {
    UIMain_CheckPanel();
    gMenu = gGameWindow->CreateObject(1, 1, kMenuId, 450, 220, 1598, 1125);   // clear of the handset, whose aerial reaches up to 1130
    gMenu->SetDrawObject(DrawObjectLibrary::FindDrawObject(const_cast<char*>("!frame")));
    gMenu->setZ(static_cast<int16_t>(gGameWindow->mZ + 30));
    gMenu->SetCallbackFunction(MenuMsg);
    AddText(gMenu, kTitleId, 480, 240, 1568, 300, u"CHEATS  -  F10", true);
    AddButton(kSwitchId, 480, 315, 730, 60, u"Enable built-in cheats");
    AddButton(kCloseId, 1230, 315, 338, 60, u"Close (F10 / Esc)");
    for (int32_t i = 0; i < kTabs; ++i) AddButton(kTabId + i, 480 + i % 3 * 365, 395 + i / 3 * 65, 350, 56, kTabNames[i]);
    for (int32_t i = 0; i < kRows; ++i) AddButton(kCheatId + i, 480 + i % 2 * 550, 545 + i / 2 * 76, 530, 65, u"-");
    AddText(gMenu, kNoteId, 480, 925, 1568, 1020, u"", false);
    AddText(gMenu, kHintId, 480, 1025, 1568, 1110, u"Placement: click a path or ride. Esc / right-click cancels.", false);
    UIMain_SetPanel(gMenu);
    ShowTab(nullptr);
}

// ---- a click in the park

// What is under the pointer now, as a press in the game window works it out (`position`: x high, y low, in the UI's units).
void PointAt(int32_t position) {
    const int32_t x = (position >> 16) * gUIRealScreenWidth / 2048;
    const int32_t y = (position & 0xffff) * gUIRealScreenHeight / 0x600;
    if (gMouse != nullptr) gMouse->ImmediateMouseHandler(x, y);
    ContextMouse(0);
}

bool PointsAt(Place place) {
    if (place == Place::Ride) {
        const CThing* const thing = gIntrface.mThingUnderPointer;
        if (thing == nullptr || thing->mKind != 3) return false;
        const RideInfo* const info = reinterpret_cast<const CObject*>(thing)->GetDBInfo();
        return info != nullptr && info->mUIType == kUIObjRide;
    }
    const int32_t cell = gIntrface.mF24;
    if (cell < 1 || cell > 0x80 * 0x80) return false;
    return CMap::IsXYValid((cell - 1) & 0x7f, (cell - 1) >> 7) != 0 && gGameWorld->mMapCells[cell - 1].IsPath() != 0;
}

}  // namespace

bool CheatMenuInput(int32_t message, int32_t a, int32_t b) {
    if (gWaiting != nullptr && (gUIPanelWindow != nullptr || !Available())) StopWaiting();
    if (message == kMsgKeyDown || message == kMsgKeyUp) {
        if (((static_cast<uint32_t>(b) >> 16) & 0xff) != 0) return false;
        const bool up = message == kMsgKeyUp;
        if (a == kKeyEscape && gWaiting != nullptr) {
            if (up) StopWaiting();
            return true;
        }
        if (a != kKeyF10 || !Available()) return false;
        if (up) {
            StopWaiting();
            if (gMenu != nullptr) UIMain_CheckPanel();
            else Open();
        }
        return true;
    }
    if (message == kMsgRelease) {
        if (a != gEatRelease) return false;
        gEatRelease = -1;
        return true;
    }
    if (message != kMsgPress) return false;
    gEatRelease = -1;
    if (gWaiting == nullptr || (a != 0 && a != 1)) return false;
    gEatRelease = a;
    if (a == 1) {
        StopWaiting();
        return true;
    }
    const Cheat& cheat = *gWaiting;
    PointAt(b);
    if (!PointsAt(cheat.place)) return true;
    StopWaiting();
    if (Allowed(cheat.tab)) Run(cheat);
    return true;
}

