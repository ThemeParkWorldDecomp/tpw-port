// GuestInspector.cpp: the guest-inspector mod's panel with a pinned visitor's figures (TPW_MOD_HOOK guest_inspector). Not
// the original's: the game calls it only with gModGuestInspector set (include/GuestInspector.h). It only reads the visitor;
// platform/guest_panel.cpp draws the lines.

// TPW_PORT_FIX mods GuestInspector.cpp | Mac: no such file | Port: TPW_MOD_HOOK guest_inspector (gModGuestInspector, include/GuestInspector.h; off, nothing here runs): the pinned visitor's figures and the camera that follows the visitor | Why: tpw-mods guest-inspector, contributed by CornyDonkeh

#include "GuestInspector.h"

#include "analyser.h"
#include "platform/samsutils.h"
#include "PortFreeCamera.h"
#include "TbAudioSystem.h"
#include "TbITable.h"
#include "TbVTag.h"
#include "Text.h"
#include "TrueTypeRender.h"
#include "ThingReceivers.h"
#include "ThingTable.h"
#include "TPCamera.h"
#include "UI_Base.h"
#include "ui_main.h"
#include "World.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

namespace {

// A visitor's fields by Mac offset, as in src/game/people/Person.cpp.
constexpr int32_t kHappiness = 0x19c, kCash = 0x1a0, kThirst = 0x1a4, kHunger = 0x1a8, kToilet = 0x1ac, kNausea = 0x1b0;
constexpr int32_t kLitter = 0x1b4, kFatigue = 0x1b8, kSecondsLeft = 0x1bc, kArrival = 0x1d4;
constexpr int32_t kNumber = 0x1d8, kRide = 0x1dc, kState = 0x220;

struct {
    CWorld* world = nullptr;
    CThing* guest = nullptr;   // never read before the thing table says it is still there
    uint16_t id = 0;
    uint32_t arrival = 0;
    bool follow = true;
} gPinned;

template <class T> T Field(const CThing* thing, int32_t offset) {
    T value;
    std::memcpy(&value, reinterpret_cast<const uint8_t*>(thing) + offset, sizeof value);
    return value;
}

int32_t Meter(const CThing* guest, int32_t offset) {
    const float value = Field<float>(guest, offset);
    return std::isfinite(value) ? static_cast<int32_t>(std::clamp(value, 0.0f, 100.0f)) : 0;
}

void LetGo() {
    gPinned = {};
    gPinnedGuestLines = nullptr;
}

// The pinned visitor, if it is still the same one in the same park. The table's row is looked at before the visitor is: a
// row is emptied before a visitor's memory is freed, and it may have been given to another thing since.
CThing* PinnedGuest() {
    CThing* const guest = gPinned.guest;
    if (guest == nullptr) return nullptr;
    if (gModGuestInspector && gWorld != nullptr && gWorld == gPinned.world && gThingArray[gPinned.id].mThing == guest &&
        guest->mKind == 1 && guest->mDead == 0 && Field<uint32_t>(guest, kArrival) == gPinned.arrival) {
        return guest;
    }
    LetGo();
    return nullptr;
}

// A panel, the park map, the cheat menu or a dialog of the game is open. A dialog's holder is a child of the root window
// with the id 1 (Dialog, ui_ErrorDisplay.cpp), as the first person window is, which is always there.
bool PanelOpen() {
    if (gUIPanelWindow != nullptr) return true;
    if (gUIRootWindow == nullptr) return false;
    for (InterfaceWindow* window = gUIRootWindow->GetChild(0); window != nullptr; window = window->GetNext()) {
        if (window != gGameWindow && window != gFirstPersonWindow && window->GetID() == 1) return true;
    }
    return false;
}

// The game's text as the panel's font reads it (Mac Roman, platform/gdi_text.h), with a capital first.
std::string Narrow(const char16_t* text) {
    static constexpr uint8_t kLetters[] = {   // Latin-1's from 0xc0 on
        0xcb, 0xe7, 0xe5, 0xcc, 0x80, 0x81, 0xae, 0x82, 0xe9, 0x83, 0xe6, 0xe8, 0xed, 0xea, 0xeb, 0xec, '?',  0x84, 0xf1, 0xee, 0xef, 0xcd,
        0x85, '?',  0xaf, 0xf4, 0xf2, 0xf3, 0x86, '?',  '?',  0xa7, 0x88, 0x87, 0x89, 0x8b, 0x8a, 0x8c, 0xbe, 0x8d, 0x8f, 0x8e, 0x90, 0x91,
        0x93, 0x92, 0x94, 0x95, '?',  0x96, 0x98, 0x97, 0x99, 0x9b, 0x9a, 0xd6, 0xbf, 0x9d, 0x9c, 0x9e, 0x9f, '?',  '?',  0xd8};
    static_assert(sizeof kLetters == 0x40);
    std::string narrow;
    for (; *text != 0; ++text) {
        const char16_t letter = *text;
        narrow += letter < 0x80 ? static_cast<char>(letter) : letter >= 0xc0 && letter < 0x100 ? static_cast<char>(kLetters[letter - 0xc0]) : '?';
    }
    if (!narrow.empty() && narrow[0] >= 'a' && narrow[0] <= 'z') narrow[0] = static_cast<char>(narrow[0] - ('a' - 'A'));
    return narrow;
}

// What the visitor is doing, in the game's own words: the line of the visitor's own panel (VisitorStatusPanel::
// UpdateStatusWindow). Empty for the state the game has no words for, and
// in a translation written in Cyrillic, whose letters the panel's font does not have.
std::string Doing(const CThing* guest) {
    constexpr uint32_t kStates = 0x16, kUsing = 0x10;   // the states in the game's table; the one that names a ride or shop
    const TbITable* const words = static_cast<const TbITable*>(gText.mResourcePointers[9]);
    const uint32_t state = Field<uint32_t>(guest, kState);
    if (words == nullptr || state >= kStates || gPortSignCodePage == 1251) return {};
    char16_t text[0x100] = {};
    if (state == kUsing) {
        const uint16_t index = Field<uint16_t>(guest, kRide);
        void* const thing = index < gThingTableLimit ? gThingArray[index].mThing : nullptr;
        if (thing == nullptr || static_cast<const CThing*>(thing)->mKind != 3) return {};
        char16_t name[0x40] = {};
        static_cast<CObject*>(thing)->GetUIName(name, 0x3f);
        TbUniStringVTag tag(0, name);
        words->FormatString(text, 0xff, kUsing, &tag);
    } else {
        words->FormatString(text, 0xff, state);
    }
    return Narrow(text);
}

}  // namespace

bool GuestInspectorClick(CThing* thing) {
    if (thing == nullptr || gWorld == nullptr || thing->mKind != 1 || thing->mDead != 0) return false;
    if (SamsUtilities::gKeyboard == nullptr) SamsUtilities::gKeyboard = new (std::nothrow) SamsUtilities::UKeyboard;
    if (SamsUtilities::gKeyboard == nullptr) return false;
    const uint32_t keys = SamsUtilities::gKeyboard->GetModifiers();
    if ((keys & 0x1000u) == 0) return false;
    if (PinnedGuest() == thing) {
        LetGo();
        return true;
    }
    gPinned.world = gWorld;
    gPinned.guest = thing;
    gPinned.id = thing->GetThingId().mIndex;
    gPinned.arrival = Field<uint32_t>(thing, kArrival);
    gPinned.follow = (keys & 0x200u) == 0;
    gPinnedGuestLines = PinnedGuestLines;
    return true;
}

void FollowPinnedGuest() {
    if (!gPinned.follow) return;
    CThing* const guest = PinnedGuest();
    if (guest == nullptr || (gFirstPersonFlags & 0x16u) != 0) return;
    // SetCameraPOI ends the Free camera's fly mode, which would then never start.
    if (gPortFreeCamera && (gPortFree.fly || gPortFree.flyWanted)) return;
    UIMain_ZoomToPeep(reinterpret_cast<CPeep*>(guest));
}

std::vector<std::string> PinnedGuestLines() {
    const CThing* const guest = PinnedGuest();
    if (guest == nullptr || gPortExternalView || MainMenuUp() != 0 || PanelOpen()) return {};
    std::vector<std::string> lines;
    char text[96];
    const auto add = [&](const char* format, auto... values) {
        std::snprintf(text, sizeof text, format, values...);
        lines.emplace_back(text);
    };
    // The number the game's own texts give the visitor, who has none before paying to come in.
    const auto number = static_cast<unsigned>(Field<uint32_t>(guest, kNumber));
    if (number != 0) add(gPinned.follow ? "FOLLOWING VISITOR #%u" : "VISITOR #%u", number);
    else lines.emplace_back(gPinned.follow ? "FOLLOWING NEW VISITOR" : "NEW VISITOR");
    lines.push_back(Doing(guest));
    add("Cash: $%u", static_cast<unsigned>(Field<uint32_t>(guest, kCash)));
    const int seconds = std::max(0, static_cast<int>(Field<int32_t>(guest, kSecondsLeft)));
    add("Time remaining: %d:%02d", seconds / 60, seconds % 60);
    add("Happiness (higher is better): %d/100", static_cast<int>(Meter(guest, kHappiness)));
    add("Thirst: %d/100", static_cast<int>(Meter(guest, kThirst)));
    add("Hunger: %d/100", static_cast<int>(Meter(guest, kHunger)));
    add("Toilet need: %d/100", static_cast<int>(Meter(guest, kToilet)));
    add("Nausea: %d/100", static_cast<int>(Meter(guest, kNausea)));
    add("Litter: %d/100", static_cast<int>(Meter(guest, kLitter)));
    add("Fatigue: %d/100", static_cast<int>(Meter(guest, kFatigue)));
    lines.emplace_back("Needs: lower is better");
    lines.emplace_back("Ctrl-click same visitor to close");
    return lines;
}

