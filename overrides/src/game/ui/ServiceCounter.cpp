// ServiceCounter.cpp: the live-service-counter mod's count on the status panels of toilets, shops and sideshows
// (TPW_MOD_HOOK live_service_counter). Not the original's: the panels call it only with gModLiveServiceCounter set
// (include/ServiceCounter.h). It reads the object and its script, writes to neither and draws no random number, so the
// park goes on, and is saved, as it would be without it.

// TPW_PORT_FIX mods ServiceCounter.cpp | Mac: no such file | Port: TPW_MOD_HOOK live_service_counter (gModLiveServiceCounter, include/ServiceCounter.h; off, nothing here runs): the visitors a toilet, shop or sideshow is serving now, counted from its script, on the customers' row of its status panel | Why: tpw-mods live-service-counter, contributed by CornyDonkeh

#include "ServiceCounter.h"

#include "FS_Online.h"
#include "InterfaceWindow.h"
#include "rsse.h"
#include "ThingReceivers.h"
#include <algorithm>
#include <cstdint>
#include <string>

namespace {

// The script's variables (CObject's MayLoadNext and LetGuestOff, src/game/Object.cpp).
constexpr int32_t kVarLeaving = 1;    // the guest to let off
constexpr int32_t kVarCapacity = 2;
constexpr int32_t kVarLoad = 5;       // the guests on

// The places of a script in one row: its limbo, walk, bounce and head tables, then the guest it is letting off. A table
// the script does not have is NULL with a count of 0.
class Places {
public:
    explicit Places(const RSSE_SCRIPT& script)
        : mScript(script),
          mLimbo(script.mLimbo.get() == nullptr ? 0 : std::max(script.mLimboCount, 0)),
          mWalk(script.mWalk.get() == nullptr ? 0 : std::max(script.mWalkCount, 0)),
          mBounce(script.mBounce.get() == nullptr ? 0 : std::max(script.mBounceCount, 0)),
          mHeads(script.mSaveWords.get() == nullptr ? 0 : std::max(script.mSaveWordCount, 0)) {}

    int32_t Count() const { return mLimbo + mWalk + mBounce + mHeads + 1; }

    // The thing id of the guest in place `i`, 0 when it is free.
    uint32_t Guest(int32_t i) const {
        if (i < mLimbo) return mScript.mLimbo.get()[i].mPeep;
        i -= mLimbo;
        if (i < mWalk) return mScript.mWalk.get()[i].mState == 0 ? 0 : mScript.mWalk.get()[i].mPeep;
        i -= mWalk;
        if (i < mBounce) return mScript.mBounce.get()[i].mPeep;
        i -= mBounce;
        if (i < mHeads) return static_cast<uint32_t>(mScript.mSaveWords.get()[i]);
        return static_cast<uint32_t>(std::max(Variable(kVarLeaving), 0));
    }

    int32_t Variable(int32_t index) const {
        return mScript.mVars.get() == nullptr || index >= mScript.mVarCount ? 0 : mScript.mVars.get()[index];
    }

private:
    const RSSE_SCRIPT& mScript;
    int32_t mLimbo, mWalk, mBounce, mHeads;
};

}  // namespace

ServiceUse ServiceUseOf(const CObject& object) {
    ServiceUse use = {0, object.mF59};
    const RSSE_SCRIPT* script = RSSE_GetScriptPointer(static_cast<int32_t>(object.mF20));
    if (script == nullptr) return use;
    const Places places(*script);
    for (int32_t i = 0; i < places.Count(); ++i) {
        const uint32_t guest = places.Guest(i);
        if (guest == 0) continue;
        // A guest can be in two tables at once (walking to a head): counted at the first.
        bool counted = false;
        for (int32_t j = 0; j < i && !counted; ++j) counted = places.Guest(j) == guest;
        if (!counted) ++use.serving;
    }
    // A script that keeps no guest in a table still counts them.
    use.serving = std::max(use.serving, places.Variable(kVarLoad));
    if (places.Variable(kVarCapacity) > 0) use.capacity = places.Variable(kVarCapacity);
    return use;
}

void ShowServiceCounter(InterfaceWindow* panel, int32_t label, int32_t figure, const CObject& object) {
    if (TheGameType().mType == kGameTypeOnline) return;
    // The text is drawn at once and not kept (InterfaceTextObjectSprite::Change).
    char16_t name[] = u"Using now";
    InterfaceWindow* window = panel->GetWindow(label);
    if (window != nullptr) window->SetClientDrawText(name);
    window = panel->GetWindow(figure);
    if (window == nullptr) return;
    const ServiceUse use = ServiceUseOf(object);
    const std::string digits = std::to_string(use.serving) + "/" + std::to_string(use.capacity);
    std::u16string text(digits.begin(), digits.end());
    window->SetText(text.data());
}

