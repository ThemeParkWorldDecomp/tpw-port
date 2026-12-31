// AdmissionGuide.cpp: the admission-guide mod's price guide on the park gate's ticket panel (TPW_MOD_HOOK
// admission_guide). Not the original's: the panel (src/game/ui/ui_entryPricePanel.cpp) calls it only with
// gModAdmissionGuide set (include/AdmissionGuide.h). It only reads: the park's attraction points and the balance values
// that CPerson::FeelingAboutEntryFee uses. It draws no random number, so the park goes on as it would without it.

// TPW_PORT_FIX mods AdmissionGuide.cpp | Mac: no such file | Port: TPW_MOD_HOOK admission_guide (gModAdmissionGuide, include/AdmissionGuide.h; off, nothing here runs): the prices visitors find ideal, cheap, reasonable, expensive and overpriced, on the park gate's ticket panel | Why: tpw-mods admission-guide, contributed by CornyDonkeh

#include "AdmissionGuide.h"

#include "analyser.h"
#include "InterfaceWindow.h"
#include "MainBalance.h"
#include "ThingReceivers.h"
#include "UI_Base.h"
#include "ui_controls.h"
#include "ui_DrawObject.h"
#include "ui_main.h"
#include "World.h"
#include <cmath>
#include <cstdint>
#include <string>

namespace {

// The guide's windows: the frame, five names from kNameId, five values from kValueId, and the note. No window of the
// panel's script has these ids.
constexpr int32_t kFrameId = 0x6e100;
constexpr int32_t kNameId = kFrameId + 1;
constexpr int32_t kValueId = kFrameId + 101;
constexpr int32_t kNoteId = kFrameId + 106;
constexpr int32_t kRows = 5;

constexpr uint32_t kDearestTicket = 10000;   // the ticket box goes no further (gEntryPriceScript)
constexpr float kNoTicket = 1000000.0f;      // a price past any ticket, which still fits a whole number

std::u16string gShown[kRows];   // the value each row shows now
uint32_t gShownTurn;            // the game turn they are from

std::u16string Dollars(uint32_t amount) {
    const std::string digits = std::to_string(amount);
    return u"$" + std::u16string(digits.begin(), digits.end());
}

// The prices from `low` up to but not including `end` that the ticket box can reach.
std::u16string Range(uint32_t low, uint32_t end) {
    if (end > kDearestTicket + 1) end = kDearestTicket + 1;
    if (low >= end) return u"-";
    const uint32_t high = end - 1;
    if (low == high) return Dollars(low);
    return Dollars(low) + u"-" + Dollars(high).substr(1);
}

void ShowValue(InterfaceWindow* frame, int32_t row, const std::u16string& text) {
    if (gShown[row] == text) return;
    InterfaceWindow* window = frame->GetWindow(kValueId + row);
    if (window == nullptr) return;
    gShown[row] = text;
    window->SetClientDrawText(gShown[row].data());
}

void ShowValues(InterfaceWindow* frame) {
    gShownTurn = gGameWorld->mTurn;
    const uint32_t points = static_cast<uint32_t>(gGameWorld->GetParkAnalyser()->GetTotalParkAttractionPoints());
    const uint32_t least = static_cast<uint32_t>(gMainBalance.mValues[13].mInteger);
    const uint32_t offset = static_cast<uint32_t>(gMainBalance.mValues[14].mInteger);
    const uint32_t rolls = (least >> 1) + 1;   // each visitor rolls a divisor of least .. least + rolls - 1
    const uint32_t low = AdmissionBandsFor(points, least + rolls - 1).ideal;
    const uint32_t high = AdmissionBandsFor(points, least).ideal;
    const AdmissionBands typical = AdmissionBandsFor(points, least + rolls / 2);
    // With nothing in the park worth paying for, a visitor finds every price up to the offset right and none cheap.
    const bool nothing = typical.ideal <= offset;
    ShowValue(frame, 0, Range(low < kDearestTicket ? low : kDearestTicket, high + 1));
    ShowValue(frame, 1, nothing ? u"-" : Range(0, typical.cheap + 1));
    ShowValue(frame, 2, Range(nothing ? 0 : typical.cheap + 1, typical.complain));
    ShowValue(frame, 3, Range(typical.complain, typical.refuse));
    ShowValue(frame, 4, typical.refuse > kDearestTicket ? u"-" : Dollars(typical.refuse) + u"+");
}

}  // namespace

AdmissionBands AdmissionBandsFor(uint32_t points, uint32_t divisor) {
    AdmissionBands bands;
    bands.ideal = static_cast<uint32_t>(gMainBalance.mValues[14].mInteger) + (divisor == 0 ? points : points / divisor);
    const auto times = [&](int32_t value) {
        return std::fmin(static_cast<float>(bands.ideal) * gMainBalance.mValues[value].mFloat, kNoTicket);
    };
    bands.cheap = static_cast<uint32_t>(std::floor(times(15)));
    bands.complain = static_cast<uint32_t>(std::ceil(times(16)));
    bands.refuse = static_cast<uint32_t>(std::ceil(times(17)));
    return bands;
}

// The frame lies under the ticket box, left of the open and closed button. A child's place is in the screen's own units,
// not from its parent's corner.
void BuildAdmissionGuide(InterfaceWindow* panel) {
    constexpr int16_t kLeft = 773, kTop = 635, kRight = 1303, kBottom = 874;
    constexpr int16_t kRowHeight = 36;
    constexpr int16_t kValueLeft = 1008;
    if (panel == nullptr) return;
    InterfaceWindow* frame = panel->CreateObject(1, 1, kFrameId, kLeft, kTop, kRight, kBottom);
    if (frame == nullptr) return;
    frame->SetDrawObject(DrawObjectLibrary::FindDrawObject(const_cast<char*>("!f_plain")));
    frame->setZ(static_cast<int16_t>(panel->mZ + 2));
    auto line = [&](int32_t id, int16_t left, int16_t top, int16_t right, bool first, const char16_t* text) {
        InterfaceWindow* window = frame->CreateObject(1, 1, id, left, top, right, static_cast<int16_t>(top + kRowHeight));
        if (window == nullptr) return;
        window->SetClientDrawObject(new InterfaceTextObjectSprite(nullptr));
        window->SetFont(GetFontTableEntry(4));
        window->SetFontJust(0, 1);
        window->SetFontWrap(1, 0);
        if (first) window->SetFontColour(0xff, 0xdc, 0x40, 0xff);
        else window->SetFontColour(0xb0, 0xc8, 0xd8, 0xff);
        window->setZ(static_cast<int16_t>(panel->mZ + 3));
        if (text != nullptr) window->SetClientDrawText(const_cast<char16_t*>(text));
    };
    static const char16_t* const kNames[kRows] = {u"Ideal:", u"Cheap:", u"Reasonable:", u"Expensive:", u"Overpriced:"};
    int16_t top = kTop + 10;
    for (int32_t row = 0; row < kRows; ++row, top += kRowHeight) {
        gShown[row].clear();
        line(kNameId + row, kLeft + 20, top, kValueLeft - 5, row == 0, kNames[row]);
        line(kValueId + row, kValueLeft, top, kRight - 15, row == 0, nullptr);
    }
    line(kNoteId, kLeft + 20, top + 3, kRight - 15, false, u"Typical prices; visitors vary.");
    ShowValues(frame);
}

void RefreshAdmissionGuide(InterfaceWindow* panel) {
    if (gGameWorld->mTurn == gShownTurn) return;
    if (InterfaceWindow* frame = panel->GetWindow(kFrameId)) ShowValues(frame);
}

