// A park with more visitors than its limit (1,500, online 500) and the bus that takes visitors home (the port's fix
// arrivals): the real CArrival::CreatePeople and CArrival::HowManyPeople (src/game/people/Arrival.cpp) for a made-up park;
// the park analyser, the weather, the clock and the arrival vehicle are the test's stand-ins. In the original the size of
// the load is negative then, and the bus stands at its stop, with people waiting to go home, until the next load is due:
// a build without the port's fixes makes this test, and it fails.
#include "analyser.h"
#include "Arrival.h"
#include "Debug.h"
#include "FS_Online.h"
#include "History.h"
#include "MainBalance.h"
#include "ThingReceivers.h"
#include "TimeSig.h"
#include "World.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

int32_t gVisitors;    // the visitors in the park
int32_t gStatus;      // the bus: 2 at its stop, 4 on its way out
int32_t gHistory;     // the last load noted in the arrivals graph
int32_t gFailures = 0;
CParkAnalyser* gAnalyser;
CWeather* gDry;
CArrival* gArrival;

void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++gFailures;
}

}  // namespace

// The globals and functions of other files the two functions read.
CMainBalance gMainBalance;
CMainBalance::~CMainBalance() {}
void CBalanceTable::Init() {}
const BalanceDescription* CMainBalance::GetBalanceDescription(int32_t) { return nullptr; }
BalanceValue* CMainBalance::GetBalanceValuesStart() { return mValues; }
#ifdef TPW_PORT_FIX
CThingArrayEntry* gUsedThingHead;
#endif
CWorld* gWorld;
CGameType::CGameType() { mType = kGameTypeNormal; }
void GAME_ASSERTMSG(int32_t, const char*, ...) {}
void CTRACE(uint32_t, const char*, ...) {}
template <> void CHistory<int32_t, 5>::SetAtEnd(int32_t value) { gHistory = value; }
CWorld& CWorldSavvy::GetWorld() const { return *gWorld; }
CWeather* CWorld::GetWeather() { return gDry; }
CParkAnalyser* CWorld::GetParkAnalyser() { return gAnalyser; }
int32_t CParkAnalyser::GetVisitorsInPark(uint32_t) const { return gVisitors; }
int32_t CParkAnalyser::GetTotalParkAttractionPoints() { return 1000; }
int32_t CWorld::ArrivalVehicle_GetStatus() { return gStatus; }
int32_t CWorld::ArrivalVehicle_PeopleWaitingToLeave() { return 1; }
tag_IDX_TYPE<IDXTYPEUniqueNameThingId, uint16_t> CWorld::ArrivalVehicle_DoNextLeg(int32_t) {
    gStatus = gStatus == 2 ? 4 : 2;
    return {0};
}
int32_t CArrival::CreatePerson() {
    ++gVisitors;
    return 1;
}

namespace {

// A load falls due in a park of so many visitors with the bus at its stop; the bus drives off and comes back for the people
// who wait to go home. Answers the turns it then stands there (at most 400; the next load is not due for 600).
int32_t TurnsAtStop(GameType type, int32_t visitors) {
    gLoansGameTypeGuard = 1;
    reinterpret_cast<CGameType*>(gLoansGameTypeStorage)->mType = type;
    gVisitors = visitors;
    gArrival->mPeopleOnBus = gArrival->mOffloading = 0;
    gHistory = 0;
    gStatus = 2;
    gWorld->mTurn += 100000;
    do {
        gStatus = 2;   // people wait, so the bus drives on as soon as the last one is out, and it is back a turn later
        gArrival->CreatePeople();
        ++gWorld->mTurn;
    } while (gArrival->mOffloading != 0);
    gStatus = 2;
    int32_t turns = 0;
    while (gStatus == 2 && turns < 400) {
        gArrival->CreatePeople();
        ++gWorld->mTurn;
        ++turns;
    }
    return turns;
}

}  // namespace

int main() {
    gWorld = static_cast<CWorld*>(std::calloc(1, sizeof(CWorld)));
    gAnalyser = static_cast<CParkAnalyser*>(std::calloc(1, sizeof(CParkAnalyser)));
    gDry = static_cast<CWeather*>(std::calloc(1, sizeof(CWeather)));
    gArrival = static_cast<CArrival*>(std::calloc(1, sizeof(CArrival)));
    gMainBalance.mValues[178].mInteger = 5;    // the smallest load
    gMainBalance.mValues[179].mInteger = 150;  // the seconds between two loads
    gMainBalance.mValues[182].mInteger = 12;   // the points for a visitor: a load of 100

    Check(TurnsAtStop(kGameTypeNormal, 1000) == 1 && gVisitors == 1100 && gHistory == 100, "under the limit: a load of 100 comes, and the bus drives on for those who go home");
    Check(TurnsAtStop(kGameTypeNormal, 1500) == 1 && gVisitors == 1500 && gHistory == 0, "at 1,500: nobody comes, and the bus drives on");
    Check(TurnsAtStop(kGameTypeNormal, 1501) == 1 && gVisitors == 1501, "at 1,501: the same");
    Check(TurnsAtStop(kGameTypeNormal, 6000) == 1 && gVisitors == 6000, "at 6,000: the same");
    Check(gHistory == 0 && gArrival->mPeopleOnBus == 0, "at 6,000: the graph and the load say 0, not a negative number");
    Check(TurnsAtStop(kGameTypeOnline, 501) == 1 && gVisitors == 501 && gHistory == 0, "online at 501: the same");
    Check(TurnsAtStop(kGameTypeNormal, 1450) == 1 && gVisitors == 1500 && gHistory == 50, "just under the limit: the load is still cut to it");

    std::printf(gFailures == 0 ? "all passed\n" : "%d failed\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
