// AdmissionGuide.h: the admission-guide mod's switch (TPW_MOD_HOOK admission_guide). Its code is
// src/game/ui/AdmissionGuide.cpp; the park gate's ticket panel (src/game/ui/ui_entryPricePanel.cpp) calls it.
#pragma once


#include <cstdint>

class InterfaceWindow;

// TPW_PORT_FIX mods gModAdmissionGuide | Mac: no such flag | Port: TPW_MOD_HOOK admission_guide, set by the launcher while a tpw-mods mod that switches it on is on (platform/mods.h); set, the park gate's ticket panel shows what visitors think of each ticket price (CreateEntryPricePanel, EntryPricePanelMsg) | Why: tpw-mods admission-guide, contributed by CornyDonkeh
inline bool gModAdmissionGuide = false;

// What a visitor whose own idea of the right price is `ideal` thinks of a ticket (CPerson::FeelingAboutEntryFee): up to
// `cheap` it is cheap, from `complain` on the visitor pays and complains, from `refuse` on the visitor goes home.
struct AdmissionBands {
    uint32_t ideal, cheap, complain, refuse;
};
AdmissionBands AdmissionBandsFor(uint32_t points, uint32_t divisor);

// Puts the guide on a new ticket panel (CreateEntryPricePanel).
void BuildAdmissionGuide(InterfaceWindow* panel);
// The panel's frame message: new figures once a game turn (EntryPricePanelMsg).
void RefreshAdmissionGuide(InterfaceWindow* panel);

