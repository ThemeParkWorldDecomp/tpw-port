// QuickFireStaff.cpp: the quick-fire-staff mod's boots in the All Staff panel (TPW_MOD_HOOK quick_fire_staff). Not the
// original's: the panel (src/game/ui/ui_allStaffPanel.cpp) calls these two only with gModQuickFireStaff set
// (include/QuickFireStaff.h). A boot is the staff status panel's fire button, at the right end of each worker's name.

// TPW_PORT_FIX mods QuickFireStaff.cpp | Mac: no such file | Port: TPW_MOD_HOOK quick_fire_staff (gModQuickFireStaff, include/QuickFireStaff.h; off, nothing here runs): the fire button in each row of the All Staff panel | Why: tpw-mods quick-fire-staff, contributed by CornyDonkeh

#include "QuickFireStaff.h"

#include "InterfaceWindow.h"
#include "platform/arena.h"
#include "ThingReceivers.h"
#include "ui_controls.h"
#include "ui_DrawObject.h"
#include "UI_Base.h"
#include "World.h"
#include <cstdint>

namespace {

constexpr int32_t kFireBootId = 0x6f10;               // no window of the panel's script has it
constexpr uint32_t kFireBootArtwork = 0x16d7940bu;    // the draw object of button 0x50c in gStaffStatusScript
constexpr int32_t kFireBootHelpText = 0x59;           // that button's help text number (the game's own text, in its language)

// The bottom hint is the boot's: the answer to the last message 0xc.
bool gFireBootHint = false;

// The list's position of the row whose boot is under a point of the screen, or -1.
int32_t FireBootAt(InterfaceListControl2* list, int16_t x, int16_t y) {
    if (list->mItemWindows == nullptr) return -1;
    for (int32_t row = 0; row < list->mVisibleRows && list->mTopEntry + row < list->mItemCount; ++row) {
        InterfaceWindow* boot = list->mItemWindows[row]->GetWindow(kFireBootId);
        if (boot != nullptr && boot->mRect.PointIn(x, y)) return list->mTopEntry + row;
    }
    return -1;
}

// Takes the entry at `position` off the list. RemoveItem alone is not enough here: it empties the list with its first entry
// left on a free one, which the next AddItem of a sorted list takes for a used one (it then never ends), and in a scrolled
// list it can leave the top row and the current entry past the end.
void RemoveStaffEntry(InterfaceListControl2* list, int32_t position) {
    if (list->mItemCount == 1) {
        list->RemoveAllItems();
        return;
    }
    int32_t current = list->mCurrentEntry;
    list->RemoveItem(position);
    if (position < current) --current;
    if (current >= list->mItemCount) current = list->mItemCount - 1;
    int32_t top = list->mItemCount - list->mVisibleRows;
    if (top < 0) top = 0;
    if (list->mTopEntry > top) {
        list->mTopEntry = top;
        if (InterfaceWindow* bar = list->GetWindow(1)) bar->SetValue(top);
    }
    const int32_t row = current - list->mTopEntry;
    list->ChangeCurEntry(current >= 0 && row >= 0 && row < list->mVisibleRows ? row : -1);
    list->UpdateDisplay();
}

}  // namespace

// Gives a new row its boot, as the row's last child: UpdateDisplay counts the columns' windows from the first.
void AddFireBoot(InterfaceWindow* row) {
    InterfaceDrawObject* artwork = DrawObjectLibrary::FindDrawObject(kFireBootArtwork);
    if (artwork == nullptr) return;
    const CoolRect cell = row->mRect;
    const int32_t size = cell.mBottom - cell.mTop - 2;
    InterfaceWindow* boot = row->CreateObject(1, 1, kFireBootId, static_cast<int16_t>(cell.mRight - size - 2), static_cast<int16_t>(cell.mTop + 1),
                                              static_cast<int16_t>(cell.mRight - 2), static_cast<int16_t>(cell.mBottom - 1));
    boot->SetDrawObject(artwork);
    boot->setZ(static_cast<int16_t>(row->mZ + 1));
    CoolRect text = row->mClientRect;
    text.mRight = static_cast<int16_t>(cell.mRight - size - 4);
    row->SetClientRect(&text);
}

// A message to the list: true when it was the boots', with the answer in `answer`, and then the list does not hear of it.
// A click (0x11006) or a double click (0x11007) on a boot: a left click fires the row's worker as the staff status panel's
// button does without its question (StaffStatusPanel::FireMe). The second press of a double click fires nobody else, and the
// other buttons do nothing on a boot.
// The help text (0xc) on a boot is that button's too. The game asks for it only when the pointer enters the list, so each
// frame (0x1e) it is asked for again when the pointer has come onto a boot or left one, by moving or because the rows did.
bool FireBootMessage(InterfaceListControl2* list, int32_t message, int32_t a, int32_t b, int32_t* answer) {
    if (message == 0xc) {
        gFireBootHint = FireBootAt(list, gUIPointerX, gUIPointerY) >= 0;
        if (!gFireBootHint) return false;
        gUIHelpTextResult = kFireBootHelpText;
        *answer = static_cast<int32_t>(reinterpret_cast<intptr_t>(&gUIHelpTextResult));   // as the default handler answers
        return true;
    }
    if (message == 0x1e) {
        if (gUIHelpText->mWindow == list && (FireBootAt(list, gUIPointerX, gUIPointerY) >= 0) != gFireBootHint) gUIHelpText->Update();
        return false;
    }
    if (message != 0x11006 && message != 0x11007) return false;
    const int32_t position = FireBootAt(list, static_cast<int16_t>(b >> 16), static_cast<int16_t>(b));
    if (position < 0) return false;
    int32_t data = 0;
    if (message == 0x11006 && a == 0 && list->GetData(position, &data) != 0 && data != 0) {
        // The row goes first: the panel's timer (UpdateListEntries) asks every row's worker.
        RemoveStaffEntry(list, position);
        reinterpret_cast<CStaff*>(tpw::gArenaBase + static_cast<uint32_t>(data))->SackMe();
    }
    *answer = 0;
    return true;
}

