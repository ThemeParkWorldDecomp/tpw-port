// launcher_ui.cpp: the launcher's screens (launcher_ui.h).
#include "launcher_ui.h"
#include "net.h"
#include "unofficial_language.h"
#include "updater.h"
#include "versions.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <utility>

namespace tpw::ui {

using assets::Edition;
using assets::EditionStatus;
using assets::ImportProgress;
using assets::ImportReport;

namespace {
constexpr float kBuntingBottom = 24;   // the bunting hangs above this line
constexpr float kTitleTop = 26;
constexpr float kContentTop = 80;      // the screens start below the title
// The version label beside the title: a much smaller face than the title's, kTitleVersionGap points to its right.
constexpr Style kTitleVersionStyle = style::kBodyBold;
constexpr float kTitleVersionGap = 10;
constexpr float kTileHeight = 158;
constexpr float kEditedBadgeH = 26;    // the Customized settings badge at a small tile's bottom (EditedBadge)
constexpr const char* kEditedLabel = "Customized settings";
// The Show Ride Badges row's line, in the style of every Settings row: what the switch does, under its name.
constexpr const char* kRideBadgesLine = "Rides not in the standard edition get a GOLD or PS1 corner badge in Buy Ride";
constexpr size_t kLogLimit = 4000;     // rows kept in the checking log
constexpr float kNoticeSeconds = 4.5f;
constexpr float kRelaunchSeconds = 1.0f;   // nothing under way for this long before a built update relaunches
constexpr float kStartupNoticeSeconds = 9.0f;   // the startup check's notice: the window may still be opening
constexpr float kBannerHeight = 44;    // the update banner under the title (DrawUpdateBanner)
constexpr const char* kAboutLabel = "About / Game Data";   // the header's third button (DrawHeader)
constexpr float kDiamondW = 22, kDiamondH = 18;              // the Mods button's diamond (Diamond)
constexpr float kAboutWidth = 700;     // the About / Game Data and Licenses boxes' widest

Rgba ToneColour(LogRow::Tone tone) {
    switch (tone) {
        case LogRow::Good: return colour::kLimeDeep;
        case LogRow::Same: return colour::kInkSoft;
        case LogRow::Odd: return colour::kOrangeDeep;
        case LogRow::Bad: return colour::kRed;
    }
    return colour::kInk;
}

void Merge(ImportReport& into, const ImportReport& r) {
    into.cancelled = into.cancelled || r.cancelled;
    into.aborted = into.aborted || r.aborted;
    into.firstRelease = into.firstRelease || r.firstRelease;
    into.update20.older = into.update20.older || r.update20.older;
    into.update20.seen = into.update20.seen || r.update20.seen;
    into.update20.known = into.update20.known || r.update20.known;
    into.update20.waiting = r.update20.waiting;   // the last part of the drop knows
    into.update20.written += r.update20.written;
    into.update20.refused.insert(into.update20.refused.end(), r.update20.refused.begin(), r.update20.refused.end());
    into.entries += r.entries;
    into.containers += r.containers;
    into.hashed += r.hashed;
    into.bytesHashed += r.bytesHashed;
    into.matched += r.matched;
    into.written += r.written;
    into.alreadyThere += r.alreadyThere;
    into.differentVersions.insert(into.differentVersions.end(), r.differentVersions.begin(), r.differentVersions.end());
    std::sort(into.differentVersions.begin(), into.differentVersions.end());
    into.differentVersions.erase(std::unique(into.differentVersions.begin(), into.differentVersions.end()),
                                 into.differentVersions.end());
    into.unknownFiles += r.unknownFiles;
    into.unknownBytes += r.unknownBytes;
    into.errors.insert(into.errors.end(), r.errors.begin(), r.errors.end());
    into.playStation.insert(into.playStation.end(), r.playStation.begin(), r.playStation.end());
    into.playStationConverted = into.playStationConverted || r.playStationConverted;
    into.themeParkInc.insert(into.themeParkInc.end(), r.themeParkInc.begin(), r.themeParkInc.end());
    into.themeParkIncConverted = into.themeParkIncConverted || r.themeParkIncConverted;
    into.themeParkIncAddOn.insert(into.themeParkIncAddOn.end(), r.themeParkIncAddOn.begin(), r.themeParkIncAddOn.end());
    into.themeParkIncAddOnAdded = into.themeParkIncAddOnAdded || r.themeParkIncAddOnAdded;
    into.themeParkIncAddOnAlready = into.themeParkIncAddOnAlready || r.themeParkIncAddOnAlready;
    into.playStation2.insert(into.playStation2.end(), r.playStation2.begin(), r.playStation2.end());
    into.playStation2Converted = into.playStation2Converted || r.playStation2Converted;
    into.translations.insert(into.translations.end(), r.translations.begin(), r.translations.end());
    into.notTranslations.insert(into.notTranslations.end(), r.notTranslations.begin(), r.notTranslations.end());
    into.programs.insert(into.programs.end(), r.programs.begin(), r.programs.end());
    into.installers.insert(into.installers.end(), r.installers.begin(), r.installers.end());
    into.translatedOnly.insert(into.translatedOnly.end(), r.translatedOnly.begin(), r.translatedOnly.end());
    std::sort(into.translatedOnly.begin(), into.translatedOnly.end());
    into.translatedOnly.erase(std::unique(into.translatedOnly.begin(), into.translatedOnly.end()), into.translatedOnly.end());
}

// What Play hands the game for an edition's Language (LaunchChoice::language): the kept one while the data folder still
// offers it, else nothing, the edition's own.
std::string PlayLanguage(Edition edition, const std::vector<assets::LanguageStatus>& languages, const std::string& kept) {
    const std::vector<LanguageChoice> choices = LanguageChoices(edition, languages);
    const int i = LanguageChoiceIndex(choices, kept);
    return i > 0 ? choices[static_cast<size_t>(i)].name : std::string();
}

// A cloud: overlapping circles on a flat base, in one opaque colour so the overlaps do not show.
void Cloud(Canvas& canvas, float cx, float cy, float s, Rgba c) {
    canvas.FillRound({cx - 46 * s, cy - 2 * s, 92 * s, 24 * s}, 12 * s, c);
    canvas.FillCircle(cx - 24 * s, cy + 2 * s, 17 * s, c);
    canvas.FillCircle(cx + 2 * s, cy - 8 * s, 24 * s, c);
    canvas.FillCircle(cx + 26 * s, cy + 2 * s, 16 * s, c);
}

// The Mods button's diamond while no mod is on, in `r` (kDiamondW x kDiamondH): a cut gem seen from the side, a flat
// table on top, a crown of five facets and a pavilion of three down to the point, in four blues lit from the top left,
// with a white glint, outlined in ink like the rest of the launcher.
void Diamond(Canvas& canvas, const Rect& r) {
    auto at = [&](float u, float v) { return Point{r.x + u * r.w, r.y + v * r.h}; };
    const float girdle = 0.32f;
    const Point left = at(0, girdle), right = at(1, girdle), bottom = at(0.5f, 1);
    const Point topLeft = at(0.24f, 0), topMid = at(0.5f, 0), topRight = at(0.76f, 0);
    const Point g1 = at(0.35f, girdle), g2 = at(0.65f, girdle);
    canvas.FillTriangle(left, topLeft, g1, colour::kGemPale);
    canvas.FillTriangle(topLeft, topMid, g1, colour::kGemLight);
    canvas.FillTriangle(topMid, g2, g1, colour::kGemPale);
    canvas.FillTriangle(topMid, topRight, g2, colour::kGemLight);
    canvas.FillTriangle(topRight, right, g2, colour::kGemMid);
    canvas.FillTriangle(left, g1, bottom, colour::kGemMid);
    canvas.FillTriangle(g1, g2, bottom, colour::kGemLight);
    canvas.FillTriangle(g2, right, bottom, colour::kGemDeep);
    // The facets' edges, faint, and the outline.
    const Rgba edge = colour::kGemDeep.WithAlpha(110);
    canvas.Polyline({left, right}, 0.9f, edge);
    canvas.Polyline({topLeft, g1, topMid, g2, topRight}, 0.9f, edge);
    canvas.Polyline({g1, bottom, g2}, 0.9f, edge);
    canvas.Polyline({left, topLeft, topRight, right, bottom, left}, 1.6f, colour::kInk);
    // A four-pointed glint on the dark facet.
    const Point c = at(0.69f, 0.54f);
    const float s = r.h * 0.2f, k = s * 0.3f;
    canvas.FillTriangle({c.x, c.y - s}, {c.x + k, c.y}, {c.x - k, c.y}, colour::kPaper);
    canvas.FillTriangle({c.x, c.y + s}, {c.x - k, c.y}, {c.x + k, c.y}, colour::kPaper);
    canvas.FillTriangle({c.x - s, c.y}, {c.x, c.y - k}, {c.x, c.y + k}, colour::kPaper);
    canvas.FillTriangle({c.x + s, c.y}, {c.x, c.y + k}, {c.x, c.y - k}, colour::kPaper);
}

// A Game data row laid out in a box `inW` wide: beside the badge and left of the state's word, its tag beside the name
// where it fits, else on a line of its own under it, and its line wrapped onto as many lines as it needs, never cut
// (the maintainer, 2026-11-16); a row with one line and its tag beside the name keeps the height every row had.
constexpr float kGameDataBadgeR = 15;
struct GameDataRowLayout {
    float textW = 0;
    bool tagBelow = false;
    std::vector<std::string> lines;
    float height = 0;
};
GameDataRowLayout LayOutGameDataRow(Text& text, const GameDataRow& r, float inW) {
    const float wordW = std::max(text.Width(style::kBodyBold, "Unlocked"), text.Width(style::kBodyBold, "Locked"));
    const float small = text.LineHeight(style::kSmall);
    GameDataRowLayout l;
    l.textW = inW - (12 + 2 * kGameDataBadgeR + 12) - (12 + wordW + 12);
    l.tagBelow = !r.tag.empty() &&
                 text.Width(style::kBodyBold, r.name) + 10 + text.Width(style::kSmall, r.tag) > l.textW;
    l.lines = text.Wrap(style::kSmall, r.line, l.textW);
    l.height = 10 + text.LineHeight(style::kBodyBold) + (l.tagBelow ? small : 0) + 3 +
               static_cast<float>(l.lines.size()) * small + 10;
    return l;
}
}  // namespace

// ---- file dialogs: SDL calls back on a thread of its own; results wait here for the next frame.

struct LauncherUi::DialogInbox {
    struct Result {
        DialogPurpose purpose;
        std::vector<std::string> paths;
        std::string error;
    };
    std::mutex mutex;
    std::vector<Result> results;
};

namespace {
struct DialogRequest {
    std::shared_ptr<void> inbox;   // keeps the inbox alive while a dialog is open
    void (*deliver)(void* inbox, int purpose, std::vector<std::string> paths, std::string error);
    int purpose;
};

void SDLCALL DialogDone(void* userdata, const char* const* filelist, int /*filter*/) {
    std::unique_ptr<DialogRequest> request(static_cast<DialogRequest*>(userdata));
    std::vector<std::string> paths;
    std::string error;
    if (!filelist) {
        error = SDL_GetError();
    } else {
        for (const char* const* p = filelist; *p; ++p) paths.emplace_back(*p);
    }
    request->deliver(request->inbox.get(), request->purpose, std::move(paths), std::move(error));
    SDL_Event wake{};
    wake.type = SDL_EVENT_USER;
    SDL_PushEvent(&wake);
}
}  // namespace

LauncherUi::LauncherUi(SDL_Renderer* renderer, ImportBackend& backend)
    : canvas_(renderer), text_(canvas_), ui_(canvas_, text_), backend_(backend),
      inbox_(std::make_shared<DialogInbox>()) {
    RefreshStatus();
    std::string last = backend_.LastChoice();
    playIndex_ = last == "us" ? 0 : 1;
    for (int i = 0; i < 2; ++i) gold_[i] = backend_.Setting(GoldKey(kEditions[i])) != "0";   // on unless switched off
    for (int i = 0; i < 2; ++i) language_[i] = backend_.Setting(LanguageKey(kEditions[i]));
    RefreshLanguages();
    skipIntro_ = backend_.Setting(kSkipIntroKey) == "1";
    backToLauncher_ = backend_.Setting(kBackToLauncherKey) == "1";
    smoothZoom_ = backend_.Setting(kSmoothZoomKey) == "1";   // tpw-port PR #20 by samueleagle91
    farZoom_ = backend_.Setting(kFarZoomKey) == "1";
    severalKeys_ = backend_.Setting(kSeveralKeysKey) == "1";
    wasdCamera_ = backend_.Setting(kWasdCameraKey) == "1";
    freeCamera_ = backend_.Setting(kFreeCameraKey) == "1";
    freeSwipe_ = FreeSwipeZooms(backend_.Setting(kFreeSwipeKey)) ? 1 : 0;
    freeInvert_ = backend_.Setting(kFreeInvertKey) == "1";
    freeSensitivity_ = FreeQuarters(backend_.Setting(kFreeSensitivityKey));
    freeFlySpeed_ = FreeQuarters(backend_.Setting(kFreeFlySpeedKey));
    freeSmoothing_ = backend_.Setting(kFreeSmoothingKey) != "0";
    freeThroughGround_ = backend_.Setting(kFreeThroughGroundKey) == "1";
    freeGamepad_ = backend_.Setting(kFreeGamepadKey) != "0";
    for (const SamOption& option : SamOptions()) samChoices_.push_back(SamChoice(option, backend_.Setting(option.key)) + 1);
    samRects_.resize(SamOptions().size());
    drawDistance_ = DrawDistanceSetting(backend_.Setting(kDrawDistanceKey));
    frameRate_ = FrameRateSetting(backend_.Setting(kFrameRateKey));
    pcSoundPicks_ = backend_.Setting(kPcSoundPicksKey) != "0";
    rideBadges_ = backend_.Setting(kRideBadgesKey) != "0";
    hideLightningFlash_ = backend_.Setting(kHideLightningFlashKey) == "1";
    fullScreen_ = backend_.Setting(kFullScreenKey) != "0";
    renderer_ = backend_.Setting(kRendererKey) == "vulkan" ? 1 : 0;   // OpenGL unless Vulkan was chosen
    fillNotch_ = backend_.Setting(kFillNotchKey) == "1";   // off by default: full screen stays below the notch
    checkUpdates_ = backend_.Setting(kCheckUpdatesKey) != "0";   // on by default (updater.h says why)
    soundPan_ = backend_.Setting(kSoundPanKey) == "1";   // tpw-port PR #19 by samueleagle91
    onlineServer_ = backend_.Setting(kOnlineServerKey);
    {   // tpw-port PR #24 by samueleagle91
        const std::string size = backend_.Setting(kInterfaceSizeKey);
        interfaceSize_ = size == "85" ? 1 : size == "70" ? 2 : 0;
    }
    // files the startup check (assets/importer.h) found changed and removed
    std::string startup = backend_.StartupNotice();
    if (!startup.empty()) {
        ShowNotice(startup, true);
        noticeLeft_ = kStartupNoticeSeconds;
    }
}

LauncherUi::~LauncherUi() {
    if (verify_.valid()) verify_.wait();
}

void LauncherUi::Browse(bool folder, DialogPurpose purpose) {
    if (!window_) {
        ShowNotice("Choosing files needs a window", true);
        return;
    }
    auto* request = new DialogRequest;
    ++fileDialogs_;
    request->inbox = inbox_;
    request->purpose = static_cast<int>(purpose);
    request->deliver = [](void* inbox, int p, std::vector<std::string> paths, std::string error) {
        auto* box = static_cast<DialogInbox*>(inbox);
        std::lock_guard<std::mutex> lock(box->mutex);
        box->results.push_back({static_cast<DialogPurpose>(p), std::move(paths), std::move(error)});
    };
    if (folder)
        SDL_ShowOpenFolderDialog(DialogDone, request, window_, nullptr, purpose == DialogPurpose::Import);
    else
        SDL_ShowOpenFileDialog(DialogDone, request, window_, nullptr, 0, nullptr, true);
}

void LauncherUi::PollDialogs() {
    std::vector<DialogInbox::Result> results;
    {
        std::lock_guard<std::mutex> lock(inbox_->mutex);
        results.swap(inbox_->results);
    }
    for (DialogInbox::Result& r : results) {
        --fileDialogs_;
        if (!r.error.empty()) {
            ShowNotice("The file dialog failed: " + r.error, true);
            continue;
        }
        if (r.paths.empty()) continue;   // cancelled
        if (r.purpose == DialogPurpose::Import) {
            OfferPaths(r.paths);
        } else {
            std::string err;
            if (backend_.ChangeDataFolder(r.paths.front(), err)) {
                settingsMessage_ = "The data folder is now the one you chose.";
                RefreshStatus();
            } else {
                settingsMessage_ = "That folder cannot be used: " + err;
            }
        }
    }
}

// ---- events

void LauncherUi::HandleEvent(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            input_.mouseX = e.motion.x;
            input_.mouseY = e.motion.y;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button != SDL_BUTTON_LEFT) break;
            input_.mouseX = e.button.x;
            input_.mouseY = e.button.y;
            input_.down = input_.pressed = true;
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button != SDL_BUTTON_LEFT) break;
            input_.mouseX = e.button.x;
            input_.mouseY = e.button.y;
            input_.down = false;
            input_.released = true;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            input_.wheel += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            input_.mouseX = input_.mouseY = -1e6f;
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (onlineServerEditing_ && e.text.text != nullptr) input_.typed += e.text.text;
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            gameSettingsStale_ = true;   // the window is back: the game may have changed its files (RefreshGameSettings)
            break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
            frameRateTopStale_ = true;   // the Frame rate limit slider's top is read again (DrawSettings)
            break;
        case SDL_EVENT_KEY_DOWN:
            if (onlineServerEditing_) {   // the Online server field has the keyboard
                if (e.key.key == SDLK_BACKSPACE) {
                    ++input_.erased;
                } else if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER || e.key.key == SDLK_ESCAPE) {
                    input_.entered = true;
                } else if (e.key.key == SDLK_V && (e.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL)) != 0) {
                    if (char* pasted = SDL_GetClipboardText()) {
                        input_.typed += pasted;
                        SDL_free(pasted);
                    }
                }
                break;
            }
            if (e.key.key == SDLK_ESCAPE) {
                if (languageAskOpen_ && LanguageAskShown()) languageAskOpen_ = false;
                else if (LanguageAskShown()) languageAsked_.push_back(languageOffers_.front().name);
                else if (!languageOffers_.empty()) languageOffers_.erase(languageOffers_.begin());
                else if (HeldParkOpen()) ForgetHeldPark();
                else if (languageOpen_ >= 0) languageOpen_ = -1;
                else if (gamePlayerOpen_) gamePlayerOpen_ = false;
                else if (editedOpen_ >= 0) editedOpen_ = -1;
                else if (armedRemove_ >= 0) armedRemove_ = -1;
                else if (licensesOpen_) licensesOpen_ = false;
                else if (aboutOpen_) aboutOpen_ = false;
                else if (settingsOpen_) settingsOpen_ = false;
                else if (modsOpen_ && modAsked_ >= 0) modAsked_ = -1;
                else if (modsOpen_) modsOpen_ = false;
                else if (screen_ == Screen::Result || screen_ == Screen::Play) screen_ = Screen::Home;
            }
            break;
        // The whole window takes a drop, wherever the pointer is: no position is kept (DrawDropOverlay).
        case SDL_EVENT_DROP_BEGIN:
            dragging_ = true;
            dropped_.clear();
            break;
        case SDL_EVENT_DROP_POSITION:
            dragging_ = true;
            break;
        case SDL_EVENT_DROP_FILE:
            // Some systems send the files with no DROP_BEGIN first (macOS "Open With" and Dock drops).
            dragging_ = true;
            if (e.drop.data) dropped_.emplace_back(e.drop.data);
            break;
        case SDL_EVENT_DROP_COMPLETE: {
            // Also sent when a drag leaves the window without dropping anything.
            std::vector<std::string> paths;
            paths.swap(dropped_);
            dragging_ = false;
            if (!paths.empty()) OfferPaths(paths);
            break;
        }
        case SDL_EVENT_DROP_TEXT:   // text is not a disc
        default:
            break;
    }
}

// ---- the import

void LauncherUi::OfferPaths(const std::vector<std::string>& paths) {
    if (paths.empty()) return;
    if (verify_.valid()) {
        ShowNotice("Wait for the check of an edition to finish", true);
        return;
    }
    gameDataReturn_ = gameDataReturn_ || aboutOpen_;   // the drop is checked as anywhere, then the box comes back
    aboutOpen_ = settingsOpen_ = modsOpen_ = licensesOpen_ = false;
    editedOpen_ = -1;
    missingOpen_ = -1;
    armedRemove_ = -1;
    modAsked_ = -1;
    if (backend_.Running()) {
        queued_.push_back(paths);
        ShowNotice("Added: checked as soon as this one is done", false);
        return;
    }
    StartImport(paths);
}

bool LauncherUi::StartImport(const std::vector<std::string>& paths) {
    if (!roundStarted_) {
        for (int i = 0; i < 6; ++i) before_[i] = all_[i];
        RefreshLanguages();
        languagesBefore_.clear();
        for (Edition edition : {assets::kEditionUs, assets::kEditionEur}) {
            const auto choices = LanguageChoices(edition, languages_);
            for (size_t i = 1; i < choices.size(); ++i) languagesBefore_.push_back(choices[i].name);
        }
        languageOffers_.clear();
        roundPaths_.clear();
        round_ = ImportReport();
        log_.clear();
    }
    counter_ = ImportProgress();
    scanning_ = true;
    roundPaths_.insert(roundPaths_.end(), paths.begin(), paths.end());
    std::string err;
    if (!backend_.Start(paths, err)) {
        ShowNotice("Cannot check that: " + err, true);
        return false;
    }
    roundStarted_ = true;
    screen_ = Screen::Checking;
    return true;
}

void LauncherUi::PollImport() {
    if (screen_ != Screen::Checking) return;
    auto take = [this](const std::vector<ImportProgress>& events) {
        for (const ImportProgress& p : events) {
            if (p.kind == ImportProgress::Kind::Scanning || p.kind == ImportProgress::Kind::Hashing) {
                counter_ = p;
                scanning_ = p.kind == ImportProgress::Kind::Scanning;
            }
            LogRow row;
            if (DescribeProgress(p, row)) log_.push_back({row.path, row.status, ToneColour(row.tone)});
        }
        if (log_.size() > kLogLimit) log_.erase(log_.begin(), log_.begin() + (log_.size() - kLogLimit));
    };
    take(backend_.Drain());
    ImportProgress latest = backend_.Latest();
    if (latest.kind == ImportProgress::Kind::Hashing || latest.kind == ImportProgress::Kind::Scanning) {
        counter_ = latest;
        scanning_ = latest.kind == ImportProgress::Kind::Scanning;
    }
    if (backend_.Running()) return;
    ImportReport report = backend_.Wait();
    take(backend_.Drain());
    FinishImport(report);
}

void LauncherUi::FinishImport(const ImportReport& report) {
    Merge(round_, report);
    // Drops made while it ran, one after the other; the result covers them all.
    while (!queued_.empty() && !report.cancelled && !report.aborted) {
        std::vector<std::string> next = std::move(queued_.front());
        queued_.erase(queued_.begin());
        if (StartImport(next)) return;
    }
    queued_.clear();
    RefreshStatus();
    RefreshLanguages();
    for (const assets::LanguageStatus& language : languages_) {
        if (round_.cancelled || round_.aborted) break;
        if (std::find(languagesBefore_.begin(), languagesBefore_.end(), language.name) != languagesBefore_.end()) continue;
        bool usable = false;
        for (Edition edition : {assets::kEditionUs, assets::kEditionEur}) {
            const auto choices = LanguageChoices(edition, languages_);
            usable = usable || std::any_of(choices.begin() + 1, choices.end(),
                                           [&](const LanguageChoice& c) { return c.name == language.name; });
        }
        if (usable) languageOffers_.push_back(language);
    }
    for (int i = 0; i < 6; ++i) round_.status[i] = all_[i];
    result_ = DescribeResult(round_, before_);
    roundStarted_ = false;
    screen_ = Screen::Result;
}

void LauncherUi::RefreshStatus() {
    for (Edition e : {assets::kEditionUs, assets::kEditionEur, assets::kEditionGold, assets::kEditionLanguages,
                      assets::kEditionUsPc, assets::kEditionEurPc})
        all_[StatusIndex(e)] = backend_.Status(e);
    for (int i = 0; i < 3; ++i) status_[i] = SlotStatus(all_, i);
    if (modsReader_) SetMods(modsReader_());
}

void LauncherUi::RefreshLanguages() {
    languages_ = backend_.Languages();
}

std::vector<LanguageChoice> LauncherUi::LanguageChoicesFor(int index) const {
    return LanguageChoices(kEditions[index], languages_);
}

bool LauncherUi::AnyPlayable() const {
    return status_[0].unlocked || status_[1].unlocked;
}

bool LauncherUi::AllConfirmed() const {
    return status_[0].unlocked && status_[1].unlocked && status_[2].unlocked;
}

void LauncherUi::OpenPlay() {
    if (!status_[playIndex_].unlocked) playIndex_ = status_[1].unlocked ? 1 : 0;
    screen_ = Screen::Play;
}

void LauncherUi::StartPlay(int index, bool gold) {
    playIndex_ = index;
    choice_.edition = status_[index].edition;   // the tile's Mac edition, or its Windows one
    choice_.gold = gold;
    choice_.skipIntro = skipIntro_ || (status_[index].introFilms > 0 && status_[index].introFilmsPresent == 0);
    choice_.backToLauncher = backToLauncher_;
    choice_.language = PlayLanguage(kEditions[index], languages_, language_[index]);
    playChosen_ = true;
    std::string err;
    backend_.SetLastChoice(assets::EditionName(choice_.edition), err);
}

void LauncherUi::PollVerify() {
    if (!verify_.valid()) return;
    if (verify_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    VerifyResult r = verify_.get();
    const char* title = EditionTitle(status_[verifyIndex_].edition);
    if (r.removed < 0)
        settingsMessage_ = std::string("Checking the ") + title + " again failed: " + r.err;
    else if (r.removed == 0)
        settingsMessage_ = std::string("Checked again: every file of the ") + title + " is still right.";
    else
        settingsMessage_ = std::string("Checked again: ") + Files(static_cast<uint64_t>(r.removed)) +
                           " no longer matched and were removed. Drag the disc in again to replace them.";
    verifyIndex_ = -1;
    RefreshStatus();
    RefreshLanguages();
}

// ---- test hooks

void LauncherUi::ShowScreen(Screen screen) {
    screen_ = screen;
    if (screen == Screen::Play) OpenPlay();
}

void LauncherUi::ShowAbout(bool open) {
    aboutOpen_ = open;
    if (!open) licensesOpen_ = false;
    if (open) RefreshLanguages();
}

void LauncherUi::ShowLicenses(bool open) {
    licensesOpen_ = open;
    if (open) aboutOpen_ = true;
}

void LauncherUi::ShowEdited(int index) {
    editedOpen_ = index >= 0 && index < 3 ? index : -1;
    editedFiles_ = editedOpen_ >= 0 ? backend_.EditedFiles(kEditions[editedOpen_]) : std::vector<assets::EditedFile>{};
}

void LauncherUi::ShowSettings(bool open) {
    settingsOpen_ = open;
    if (!open) onlineServerEditing_ = false;
    armedRemove_ = -1;
    languageOpen_ = -1;
    gamePlayerOpen_ = false;
    if (open) RefreshLanguages();
}

void LauncherUi::ShowMods(bool open) {
    if (open && !modsOpen_) modsExpanded_.clear();   // the box opens with every row closed
    modAsked_ = -1;
    modsOpen_ = open && modsShown_;
}

void LauncherUi::ShowLanguageList(int index) {
    settingsOpen_ = settingsOpen_ || index >= 0;
    languageOpen_ = index;
}

void LauncherUi::ArmRemove(Edition edition) {
    settingsOpen_ = true;
    armedRemove_ = EditionIndex(edition);
}

void LauncherUi::ShowNotice(const std::string& message, bool problem) {
    notice_ = message;
    noticeProblem_ = problem;
    noticeLeft_ = kNoticeSeconds;
}

void LauncherUi::ChoosePlay(Edition edition, bool gold) {
    int i = EditionIndex(edition);
    if (i > 1) return;
    playIndex_ = i;
    SetGold(i, gold);
}

const ModRow* LauncherUi::StaleContent() const {
    for (const ModRow& m : mods_)
        if (m.stale) return &m;
    return nullptr;
}

bool LauncherUi::Ps1Stale() const { return StaleContent() != nullptr; }

void LauncherUi::SetMods(const std::vector<ModRow>& mods) {
    modsShown_ = true;
    mods_ = mods;
    modAsked_ = -1;
    modOn_.clear();
    for (const ModRow& mod : mods_) modOn_.push_back(mod.locked.empty() && backend_.Setting(ModKey(mod.id)) == "1");
    heldPark_ = launcher::ReadHeldPark(backend_.Setting(launcher::kHeldParkKey));
    ForgetAnsweredPark();
}

launcher::HeldParkOffer LauncherUi::HeldParkOfferNow() const {
    return launcher::OfferFor(heldPark_, [&](const std::string& id) {
        const auto row = std::find_if(mods_.begin(), mods_.end(), [&](const ModRow& mod) { return mod.id == id; });
        if (row == mods_.end()) return launcher::HeldMod::kNotHere;
        const size_t index = static_cast<size_t>(row - mods_.begin());
        std::string why;
        return modOn_[index] ? launcher::HeldMod::kOn
               : ModAllowed(index, why) ? launcher::HeldMod::kCanTurnOn : launcher::HeldMod::kCannotTurnOn;
    });
}

bool LauncherUi::HeldParkOpen() const {
    return !heldPark_.Empty() && screen_ == Screen::Home && !backend_.Running() && !aboutOpen_ && !settingsOpen_ &&
           !modsOpen_ && editedOpen_ < 0 && missingOpen_ < 0 && languageOffers_.empty() &&
           HeldParkOfferNow().kind != launcher::HeldParkOffer::Kind::kNothing;
}

void LauncherUi::ForgetHeldPark() {
    heldPark_ = {};
    std::string ignored;   // kept, it is only shown once more
    backend_.SaveSetting(launcher::kHeldParkKey, "", ignored);
}

// The note has done its work once every mod it names is on, also when the player turned them on in the Mods box.
void LauncherUi::ForgetAnsweredPark() {
    if (!heldPark_.Empty() && HeldParkOfferNow().kind == launcher::HeldParkOffer::Kind::kNothing) ForgetHeldPark();
}

void LauncherUi::SetModsReader(std::function<std::vector<ModRow>()> reader) {
    modsReader_ = std::move(reader);
    if (modsReader_) SetMods(modsReader_());
}

std::string LauncherUi::ModQuestion(size_t index, bool on) const {
    const ModRow& mod = mods_[index];
    if (on && mod.saves == ModSaves::kNeedsMod)
        return "Turn on " + mod.name + "? From now on, a saved park that uses anything from it will open only while it is on.";
    if (on && mod.saves == ModSaves::kPermanent)
        return "Turn on " + mod.name + "? What it changes in a saved park cannot be undone, even by turning it off again.";
    if (!on && mod.saves == ModSaves::kNeedsMod)
        return "Turn off " + mod.name + "? Saved parks that use anything from it will not open until it is on again. "
               "They are kept as they are.";
    return "";
}

void LauncherUi::SwitchMod(size_t index, bool on) {
    std::string err;
    if (backend_.SaveSetting(ModKey(mods_[index].id), on ? "1" : "0", err)) {
        modOn_[index] = on;
        modsMessage_.clear();
        ForgetAnsweredPark();
    } else {
        modsMessage_ = "Cannot keep the setting: " + err;
    }
}

int LauncherUi::ModsOn() const {
    return static_cast<int>(std::count(modOn_.begin(), modOn_.end(), true));
}

bool LauncherUi::ModAllowed(size_t index, std::string& why) const {
    why.clear();
    const ModRow& mod = mods_[index];
    if (!mod.locked.empty()) {
        why = mod.locked;
        return false;
    }
    bool edition = false;
    for (int i = 0; i < 3; ++i) edition = edition || (mod.editions[i] && status_[i].unlocked);
    if (!edition) {
        why = "None of the editions it is for is in the data folder yet.";
        return false;
    }
    for (size_t j = 0; j < mods_.size(); ++j) {
        if (j == index || !modOn_[j]) continue;
        const ModRow& other = mods_[j];
        const bool clash = std::find(mod.conflicts.begin(), mod.conflicts.end(), other.id) != mod.conflicts.end() ||
                           std::find(other.conflicts.begin(), other.conflicts.end(), mod.id) != other.conflicts.end();
        if (clash) {
            why = "It cannot be on with " + other.name + ", which is on.";
            return false;
        }
    }
    return true;
}

const std::vector<std::string>& LauncherUi::ModCategories() {
    static const std::vector<std::string> categories = {"Bonus Content", "Gameplay"};
    return categories;
}

std::string LauncherUi::ModCategory(size_t index) const {
    const std::vector<std::string>& categories = ModCategories();
    if (index < mods_.size() &&
        std::find(categories.begin(), categories.end(), mods_[index].category) != categories.end())
        return mods_[index].category;
    return "Gameplay";
}

std::string LauncherUi::ModSummary(size_t index) const {
    if (index >= mods_.size()) return "";
    const ModRow& mod = mods_[index];
    if (!mod.summary.empty()) return mod.summary;
    // A mod.json without a summary: its text's first sentence.
    const size_t end = mod.text.find(". ");
    return end == std::string::npos ? mod.text : mod.text.substr(0, end + 1);
}

bool LauncherUi::ModExpanded(size_t index) const {
    return index < mods_.size() &&
           std::find(modsExpanded_.begin(), modsExpanded_.end(), mods_[index].id) != modsExpanded_.end();
}

void LauncherUi::SetGold(int index, bool on) {
    gold_[index] = on;
    std::string err;
    if (!backend_.SaveSetting(GoldKey(kEditions[index]), on ? "1" : "0", err))
        ShowNotice("Cannot keep the Gold Edition switch: " + err, true);
}

bool LauncherUi::Animating() const {
    return ui_.Animating() || dragging_ || noticeLeft_ > 0 || screen_ == Screen::Checking || verify_.valid() ||
           (updater_ != nullptr && updater_->Moving()) || relaunchIdle_ > 0;
}

void LauncherUi::SetUpdater(Updater* updater) {
    // No line about the check on the first launch: Settings and the README say what it does (the maintainer, 2026-10-25: a popup
    // nobody asked for looks sketchy).
    updater_ = updater;
}

bool LauncherUi::TakeQuit() {
    return updater_ != nullptr && updater_->TakeQuit();
}

std::string LauncherUi::RelaunchWaitsFor() const {
    if (backend_.Running() || roundStarted_ || !queued_.empty() || screen_ == Screen::Checking)
        return "the discs are checked";
    if (verify_.valid()) return "the check of an edition is done";
    if (dragging_ || !dropped_.empty()) return "the drop is done";
    if (fileDialogs_ > 0) return "the file window is closed";
    if (screen_ != Screen::Home || gameDataReturn_ || playChosen_) return "you are back on the first screen";
    if (aboutOpen_ || settingsOpen_ || modsOpen_ || licensesOpen_ || editedOpen_ >= 0 || missingOpen_ >= 0 ||
        !languageOffers_.empty() || HeldParkOpen())
        return "the open box is closed";
    if (input_.down || input_.pressed || input_.released || noticeLeft_ > 0) return "you are done here";
    // A game of this data folder still playing (opened from a launcher before this one). On Windows the switch cannot
    // rename the folder a running program is in, on a Mac it would wait for it, and after "Back to the launcher after
    // playing" there would be two.
    if (gameSource_.userFolder)
        for (int edition : {0, 1})
            if (GameIsRunning(gameSource_.userFolder(edition))) return "the game has quit";
    return {};
}

// "Update and Relaunch" is one press: once the update is built the launcher closes and the new one opens, never under
// something the player is in the middle of. It has to be idle for a moment, so that closing one box to open another is
// not taken for it, and the banner is read.
void LauncherUi::PollRelaunch(float dt) {
    if (updater_ == nullptr || updater_->CurrentPhase() != Updater::Phase::Staged || updater_->Switching()) {
        relaunchIdle_ = 0;
        relaunchTold_ = false;
        return;
    }
    const std::string waits = RelaunchWaitsFor();
    if (waits.empty()) {
        relaunchIdle_ += dt;
        if (relaunchIdle_ < kRelaunchSeconds) return;
        relaunchIdle_ = 0;
        updater_->Restart();
        return;
    }
    relaunchIdle_ = 0;
    // The banner says what it waits for; where it is hidden (another screen, a box over the home) a notice does, once.
    const bool hidden = screen_ != Screen::Home || aboutOpen_ || settingsOpen_ || modsOpen_ || editedOpen_ >= 0 ||
                        missingOpen_ >= 0 || !languageOffers_.empty() || HeldParkOpen();
    if (relaunchTold_ || !hidden || noticeLeft_ > 0) return;
    relaunchTold_ = true;
    ShowNotice("Version " + updater_->StagedVersion() + " is ready. The launcher relaunches when " + waits, false);
}

bool LauncherUi::TakePlay(LaunchChoice& out) {
    if (!playChosen_) return false;
    playChosen_ = false;
    out = choice_;
    return true;
}

// ---- drawing

TileView LauncherUi::TileFor(int i) const {
    const EditionStatus& s = status_[i];
    TileText t = DescribeSlot(all_, i);
    TileView v;
    v.title = EditionTitle(s.edition);
    v.game = EditionGame(s.edition);
    v.state = t.state;
    v.detail = t.detail;
    v.badge = EditionCardState(s) == CardState::Green ? Badge::Check
              : EditionCardState(s) == CardState::Orange ? Badge::Warning : Badge::Missing;
    if (i == 2 && s.unlocked && !AnyPlayable()) v.badge = Badge::Warning;
    v.accent = v.badge == Badge::Check ? colour::kLime : v.badge == Badge::Warning ? colour::kOrange : colour::kRed;
    v.fraction = NeededShare(s);
    return v;
}

void LauncherUi::DrawBackdrop(const Rect& w) {
    canvas_.VerticalGradient(w, colour::kSkyTop, colour::kSkyBottom);
    auto sky = [&](float y) { return Mix(colour::kSkyTop, colour::kSkyBottom, y / std::max(1.0f, w.h)); };
    Cloud(canvas_, w.w * 0.5f, 48, 0.8f, Mix(sky(48), colour::kPaper, 0.6f));
    Cloud(canvas_, w.w * 0.06f, w.h * 0.6f, 1.3f, Mix(sky(w.h * 0.6f), colour::kPaper, 0.7f));
    Cloud(canvas_, w.w * 0.96f, w.h * 0.36f, 1.1f, Mix(sky(w.h * 0.36f), colour::kPaper, 0.7f));

    // Bunting: a string sagging between posts every ~190 points, with pennants hanging from it.
    static constexpr Rgba kPennants[4] = {colour::kOrange, colour::kYellow, colour::kLime, colour::kRed};
    int spans = std::max(2, static_cast<int>(std::round(w.w / 190)));
    float spanW = w.w / spans;
    int pennant = 0;
    for (int s = 0; s < spans; ++s) {
        float x0 = s * spanW;
        auto at = [&](float t) {
            return Point{x0 + spanW * t, 2 + 8 * 4 * t * (1 - t)};
        };
        std::vector<Point> rope;
        for (int i = 0; i <= 16; ++i) rope.push_back(at(i / 16.0f));
        int count = std::max(3, static_cast<int>(spanW / 30));
        for (int i = 0; i < count; ++i) {
            float t = (i + 0.5f) / count;
            Point a = at(t - 0.32f / count), b = at(t + 0.32f / count), m = at(t);
            Point tip{m.x, m.y + kBuntingBottom - 10};
            canvas_.FillTriangle({a.x - 2, a.y - 1}, {b.x + 2, b.y - 1}, {tip.x, tip.y + 3}, colour::kInk);
            canvas_.FillTriangle(a, b, tip, kPennants[pennant++ % 4]);
        }
        canvas_.Polyline(rope, 2, colour::kInk);
    }
}

// The title row: the product's name large, and the launcher's version just to its right in a much smaller face, on the
// same baseline, in the title's sticker look (white with a dark outline) so it reads on the sky. The header's buttons
// keep to the right of it (TitleRect, TitleVersionRect and HeaderButtonsRect are the test's view of the row).
float LauncherUi::DrawHeader(const Rect& w, bool buttons) {
    const float titleX = metric::kMargin + 2;
    const float titleW = text_.Width(style::kTitle, kProductName);
    text_.DrawOutlined(style::kTitle, titleX, kTitleTop, kProductName, colour::kPaper, colour::kInk, 3);
    titleRect_ = {titleX, kTitleTop, titleW, text_.LineHeight(style::kTitle)};
    const float versionW = text_.Width(kTitleVersionStyle, kVersionLabel);
    const float versionY = kTitleTop + text_.Ascent(style::kTitle) - text_.Ascent(kTitleVersionStyle);
    titleVersionRect_ = {titleRect_.Right() + kTitleVersionGap, versionY, versionW, text_.LineHeight(kTitleVersionStyle)};
    text_.DrawOutlined(kTitleVersionStyle, titleVersionRect_.x, titleVersionRect_.y, kVersionLabel, colour::kPaper,
                       colour::kInk, 2);
    headerButtonsRect_ = Rect{};
    if (buttons) {
        // All the launcher's buttons are here, from the right: About / Game Data, Settings and Mods (the maintainer, 2026-11-16).
        // The smallest window holds them clear of the title and its version (metric::kMinWidth). There is no Play here:
        // the tiles have their own (the maintainer, 2026-11-08). Each button is a whole number of points wide, so the buttons and
        // their 10-point gaps sit on whole points whatever their labels measure.
        float h = 36, y = kTitleTop + 8;
        float x = w.Right() - metric::kMargin;
        float aw = std::floor(ui_.ButtonWidth(kAboutLabel));
        x -= aw;
        aboutButtonRect_ = {x, y, aw, h};
        if (ui_.Button("about", aboutButtonRect_, kAboutLabel, ButtonKind::Quiet)) ShowAbout(true);
        float sw = std::floor(ui_.ButtonWidth("Settings"));
        x -= sw + 10;
        settingsButtonRect_ = {x, y, sw, h};
        if (ui_.Button("settings", settingsButtonRect_, "Settings", ButtonKind::Quiet)) {
            settingsOpen_ = true;
            armedRemove_ = -1;
            RefreshLanguages();
        }
        if (modsShown_) {
            // While a mod is on the button says how many ("1 mod on"), in the yellow of a choice made: the game is not
            // the original then. While none is, a diamond beside "Mods" invites a look (the maintainer, 2026-11-16).
            const int on = ModsOn();
            if (on == 0) {
                float mw = std::floor(ui_.ButtonWidth("Mods", kDiamondW));
                x -= mw + 10;
                modsButtonRect_ = {x, y, mw, h};
                if (ui_.IconButton("mods", modsButtonRect_, "Mods", ButtonKind::Quiet, kDiamondW, [&](const Rect& slot) {
                        modsDiamondRect_ = {slot.x, std::round(slot.CentreY() - kDiamondH * 0.5f), kDiamondW, kDiamondH};
                        Diamond(canvas_, modsDiamondRect_);
                    }))
                    ShowMods(true);
            } else {
                const std::string label = std::to_string(on) + (on == 1 ? " mod on" : " mods on");
                float mw = std::floor(ui_.ButtonWidth(label));
                x -= mw + 10;
                modsButtonRect_ = modsOnRect_ = {x, y, mw, h};
                if (ui_.Button("mods", modsButtonRect_, label, ButtonKind::Plain)) ShowMods(true);
            }
        }
        headerButtonsRect_ = {x, y, w.Right() - metric::kMargin - x, h};
    }
    return kContentTop;
}

// The update banner (updater.h) under the title on both homes, while there is something to say: the version the check
// found, with What's new and "Update and Relaunch" (Updater::ButtonText); the update's steps while it builds; once it is
// built, that the launcher relaunches or what that waits for; why it did not finish. Returns where the screen goes on
// below it.
float LauncherUi::DrawUpdateBanner(const Rect& w, float top) {
    updateBannerRect_ = Rect{};
    if (updater_ == nullptr || !updater_->Visible()) return top;
    using Phase = Updater::Phase;
    const Phase phase = updater_->CurrentPhase();
    const float m = metric::kMargin, bh = 30;
    const Rect r{m, top, w.w - 2 * m, kBannerHeight};
    updateBannerRect_ = r;
    const Rgba fill = phase == Phase::Failed ? Mix(colour::kRed, colour::kPaper, 0.55f) : colour::kYellowSoft;
    canvas_.Outlined(r, 12, 2.5f, fill, colour::kInk);
    const float by = r.CentreY() - bh * 0.5f;
    float x = r.Right() - 8;   // the right end of what is still free, buttons placed from the right
    auto button = [&](const char* id, const char* label, ButtonKind kind, bool enabled) {
        const float bw = ui_.ButtonWidth(label);
        x -= bw;
        const bool pressed = ui_.Button(id, {x, by, bw, bh}, label, kind, enabled);
        x -= 8;
        return pressed;
    };
    auto openPage = [&](const std::string& url) {
        if (!openUrl_(url.c_str())) ShowNotice(std::string("Could not open the page: ") + SDL_GetError(), true);
    };
    std::string line;
    switch (phase) {
        case Phase::Probing:
        case Phase::Staging:
            line = phase == Phase::Probing ? std::string("Looking for the update") : "Updating: " + updater_->StepText();
            x -= 140;
            ui_.ProgressBar({x, r.CentreY() - 9, 140, 18}, -1);
            x -= 12;
            break;
        case Phase::Staged: {
            const std::string waits = RelaunchWaitsFor();
            line = "Version " + updater_->StagedVersion() + " is ready. " +
                   (waits.empty() ? "Relaunching" : "The launcher relaunches when " + waits);
            break;
        }
        case Phase::Failed:
            line = "Not updated: " + updater_->FailReason();
            if (button("update-ok", "OK", ButtonKind::Quiet, true)) updater_->Dismiss();
            if (!logsFolder_.empty() && button("update-logs", "Show logs", ButtonKind::Quiet, true) &&
                !(showLogs_ != nullptr && showLogs_(logsFolder_)) && !SDL_OpenURL(FileUrl(logsFolder_).c_str()))
                ShowNotice(std::string("Could not open the logs folder: ") + SDL_GetError(), true);
            break;
        default: {
            line = "Version " + updater_->Found() + " is out";
            // A launcher installed by the install script, and an AppImage whose file can be replaced, updates itself and
            // relaunches; the Flatpak (Linux) is updated from outside its sandbox, by the themepark command where the
            // installer wrote it, else by installing the release page's new one, so it says which (update::FlatpakByHand);
            // an AppImage that cannot be replaced says to download the new one and opens the release page; any other opens
            // the release page.
            const bool go = button("update-go", updater_->ButtonText(), ButtonKind::Go,
                                   !updater_->Offline() && phase == Phase::Idle);
            updateButtonRect_ = {x + 8, by, r.Right() - 8 - (x + 8), bh};
            if (go) {
                if (updater_->UpdatesItself()) updater_->Update();
                else if (updater_->InFlatpak()) {
                    const update::ByHand hand = updater_->FlatpakByHand();
                    ShowNotice(hand.notice, false);
                    if (hand.page) openPage(updater_->WhatsNewUrl());
                }
                else if (updater_->AppImage()) {
                    openPage(updater_->WhatsNewUrl());
                    ShowNotice(updater_->DownloadNotice(), false);
                }
                else openPage(updater_->WhatsNewUrl());
            }
            if (button("update-whats-new", "What's new", ButtonKind::Quiet, true)) openPage(updater_->WhatsNewUrl());
            if (updater_->Offline()) {
                const char* offline = updater_->NoTool() ? "Install curl or wget to update" : "No internet connection";
                const float ow = text_.Width(style::kSmallBold, offline);
                x -= ow;
                text_.Draw(style::kSmallBold, x, r.CentreY() - text_.LineHeight(style::kSmallBold) * 0.5f, offline,
                           colour::kInkSoft);
                x -= 12;
            }
            break;
        }
    }
    const float tx = r.x + 14;
    updateBannerText_ = text_.Fit(style::kBodyBold, line, std::max(0.0f, x - tx), false);
    text_.Draw(style::kBodyBold, tx, r.CentreY() - text_.LineHeight(style::kBodyBold) * 0.5f, updateBannerText_,
               colour::kInk);
    return r.Bottom() + metric::kGap;
}

// A row under the text for each button a tile shows (What's missing, Customized settings); the tiles share the tallest.
int LauncherUi::TileButtonRows(int i) const {
    const EditionStatus& s = status_[i];
    return (s.edited > 0) + (s.present > 0 && !s.gaps.empty());
}

float LauncherUi::TileHeight(float width) const {
    int rows = 0;
    float extra = 0;
    for (int i = 0; i < 3; ++i) {
        rows = std::max(rows, TileButtonRows(i));
        extra = std::max(extra, ui_.TileStateExtra((width - 2 * metric::kGap) / 3, TileFor(i)));
    }
    return kTileHeight + rows * (kEditedBadgeH + 8) + extra;
}

// The edition keeps .sam settings files the player edited (tpw-port #94): a badge that says so and opens the list. It
// only explains: the game reads the files as they are and Play works as normal.
void LauncherUi::EditedBadge(int i, const Rect& r) {
    if (status_[i].edited <= 0) return;
    editedBadge_[i] = r;
    if (ui_.Button(std::string("edited-") + assets::EditionName(kEditions[i]), r, kEditedLabel, ButtonKind::Plain, true,
                   style::kSmallBold))
        ShowEdited(i);
}

void LauncherUi::DrawTiles(const Rect& row) {
    float tw = (row.w - 2 * metric::kGap) / 3;
    const float bw = text_.Width(style::kSmallBold, kEditedLabel) + 28;
    for (int i = 0; i < 3; ++i) {
        Rect r{row.x + i * (tw + metric::kGap), row.y, tw, row.h};
        tileRects_[i] = r;
        TileView v = TileFor(i);
        const int rows = TileButtonRows(i);
        v.footer = rows * (kEditedBadgeH + 8);
        tileDrawn_[i] = ui_.Tile(std::string("tile-") + assets::EditionName(kEditions[i]), r, v);
        StateLine(i);
        MissingButton(i, {r.x + 16, r.Bottom() - 16 - kEditedBadgeH, r.w - 32, kEditedBadgeH});
        const float editedY = r.Bottom() - 16 - kEditedBadgeH - (rows > 1 ? kEditedBadgeH + 8 : 0);
        EditedBadge(i, {r.x + 16, editedY, std::min(bw, r.w - 32), kEditedBadgeH});
    }
    tilesShown_ = true;
}

// A drag over the window is one state for all of it, on every screen and over any box: the window dimmed in a dashed
// frame, and a card that says what letting go does. Nothing under the pointer lights up, because nothing there is the
// target: the importer sorts every dropped file by its content into the game it belongs to (OfferPaths).
Rect LauncherUi::DrawDropOverlay(const Rect& w) {
    if (verify_.valid())   // OfferPaths turns the drop away until the check is done
        return ui_.DropOverlay("drop-overlay", w, dragging_, "Wait for the check of an edition to finish",
                               "Files dropped now are not taken", "", false);
    const char* note = backend_.Running() ? "They are checked as soon as the current check is done."
                                          : "Each file is checked by its content and added to the game it belongs to.";
    return ui_.DropOverlay("drop-overlay", w, dragging_, "Drop to add game data", DropKinds(true), note, true);
}

void LauncherUi::DrawHome(const Rect& w) {
    if (AllConfirmed()) {
        DrawReady(w);
        return;
    }
    float top = DrawUpdateBanner(w, DrawHeader(w, true));
    const float m = metric::kMargin;

    // The tiles at the bottom, a margin above the window's edge.
    const float tileH = TileHeight(w.w - 2 * m);
    Rect tiles{m, w.Bottom() - m - tileH, w.w - 2 * m, tileH};
    Rect field{m, top, w.w - 2 * m, tiles.y - metric::kGap - top - 4};
    fieldRect_ = field;

    // The field's content, centred: icon, heading, one line, the two Browse buttons.
    const float iconH = 44, buttonH = 38;
    float headH = text_.LineHeight(style::kHeading), subH = text_.LineHeight(style::kSmall);
    float block = iconH + 10 + headH + 4 + subH + 14 + buttonH;
    // Under the update banner the field can be short: the icon goes, the words and the buttons stay.
    const bool icon = field.h >= block + 28;
    if (!icon) block -= iconH + 10;
    float cy = field.y + std::max(14.0f, (field.h - block) * 0.5f);
    ui_.DropField(field, cy, icon);
    if (icon) cy += iconH + 10;
    const std::string heading = "Drop your " + DropKinds(false) + " here";
    text_.DrawCentred(style::kHeading, {field.x, cy, field.w, headH},
                      text_.Fit(style::kHeading, heading, field.w - 40, false), colour::kInk);
    cy += headH + 4;
    text_.DrawCentred(style::kSmall, {field.x, cy, field.w, subH},
                      text_.Fit(style::kSmall,
                                "Every file is checked by its content; only the ones the games use are copied.",
                                field.w - 40, false),
                      colour::kInkSoft);
    cy += subH + 14;
    float fw = ui_.ButtonWidth("Choose files..."), dw = ui_.ButtonWidth("Choose a folder...");
    float bx = field.CentreX() - (fw + dw + 12) * 0.5f;
    if (ui_.Button("browse-files", {bx, cy, fw, buttonH}, "Choose files...", ButtonKind::Plain))
        Browse(false, DialogPurpose::Import);
    if (ui_.Button("browse-folder", {bx + fw + 12, cy, dw, buttonH}, "Choose a folder...", ButtonKind::Plain))
        Browse(true, DialogPurpose::Import);
    DrawTiles(tiles);

    // A playable edition's own Play, in its tile's header band: there at every window size, where the header's gives way
    // to Mods, Settings and About, and without taking height from the drop field. This home has no Gold Edition switch, so
    // the Gold rides go by the edition's kept switch once their data is in, as on the Play screen.
    const float playW = text_.Width(style::kButton, "Play") + 24, playH = 30;
    for (int i = 0; i < 2; ++i) {
        if (!status_[i].unlocked) continue;
        const Rect& t = tileRects_[i];
        tilePlay_[i] = {t.Right() - metric::kOutline - 6 - playW, t.y + metric::kOutline + 4, playW, playH};
        if (ui_.Button(std::string("tile-play-") + assets::EditionName(kEditions[i]), tilePlay_[i], "Play", ButtonKind::Go))
            StartPlay(i, status_[2].unlocked && gold_[i]);
    }
}

// The home once every edition is confirmed: no drop field, two large tiles (the US edition, then the European one), each
// with its Gold Edition switch and its Play button. The whole window still takes a drop (DrawDropOverlay), and the
// header's About / Game Data opens the Game data box.
void LauncherUi::DrawReady(const Rect& w) {
    float top = DrawUpdateBanner(w, DrawHeader(w, true));
    const float m = metric::kMargin;

    // The two tiles: US on the left, European on the right (Sim Theme Park is always named first, the maintainer, 2026-10-25), down
    // to a margin above the window's edge: nothing below them (the maintainer, 2026-11-16). The play test clicks their Play buttons
    // (devtools/playtest.sh).
    Rect area{m, top, w.w - 2 * m, w.Bottom() - m - top};
    float tw = (area.w - metric::kGap) * 0.5f;
    static constexpr int kOrder[2] = {0, 1};   // status_ index of the left and the right tile
    static constexpr const char* kGames[2] = {"Sim Theme Park", "Theme Park World"};   // by status_ index
    const float pad = 16, playH = 52, pillH = 34;
    tileRects_[2] = tileDrawn_[2] = Rect{};
    for (int k = 0; k < 2; ++k) {
        int i = kOrder[k];
        Rect r{area.x + k * (tw + metric::kGap), area.y, tw, area.h};
        tileRects_[i] = r;
        TileView v;
        v.title = kGames[i];
        v.game = std::string(EditionTitle(status_[i].edition)) +
                 (assets::IsWindowsEdition(status_[i].edition) ? ", from the Windows disc" : "");
        v.state = DescribeTile(status_[i]).state;
        v.detail = Files(status_[i].filesPresent) + " confirmed" + GapsText(status_[i]);
        const std::string note = WindowsEditionNote(status_[i].edition);
        if (!note.empty()) v.detail += ". " + note + ".";
        if (!status_[i].gaps.empty()) v.detail += (note.empty() ? ". " : " ") + std::string(kDropMore);
        v.accent = EditionCardState(status_[i]) == CardState::Green ? colour::kLime : colour::kOrange;
        v.badge = EditionCardState(status_[i]) == CardState::Green ? Badge::Check : Badge::Warning;
        v.fraction = 1;
        tileDrawn_[i] = ui_.Tile(std::string("ready-") + assets::EditionName(kEditions[i]), r, v);
        StateLine(i);
        MissingButton(i, {r.x + pad, ui_.TileTextBottom() + 10, r.w - 2 * pad, 28});

        // Inside, at the bottom: the Gold Edition switch (this home shows only once the Gold bonus rides are confirmed
        // too; off plays the plain edition), then the Play button. The switch is the Play screen's card's: one state an
        // edition (gold_), kept in launcher.ini. The pill sits 12 points above the button, so the two never overlap.
        Rect play{r.x + pad, r.Bottom() - pad - playH, r.w - 2 * pad, playH};
        const char* goldText = "Gold Edition";
        const float toggleW = 44, toggleH = pillH - 6;
        float pw = std::min(play.w, text_.Width(style::kSmallBold, goldText) + 14 + 10 + toggleW + 3);
        Rect pill{r.CentreX() - pw * 0.5f, play.y - 12 - pillH, pw, pillH};
        bool& goldOn = gold_[i];
        canvas_.Outlined(pill, pillH * 0.5f, 2, goldOn ? colour::kYellowSoft : colour::kCream, colour::kInk);
        Rect toggle{pill.Right() - 3 - toggleW, pill.CentreY() - toggleH * 0.5f, toggleW, toggleH};
        float tx = pill.x + 14;
        text_.Draw(style::kSmallBold, tx, pill.y + (pillH - text_.LineHeight(style::kSmallBold)) * 0.5f,
                   text_.Fit(style::kSmallBold, goldText, toggle.x - 10 - tx, false), colour::kInk);
        readyGold_[i] = toggle;
        if (ui_.Toggle(std::string("gold-") + assets::EditionName(kEditions[i]), toggle, goldOn)) SetGold(i, goldOn);
        // Above the switch: the Customized settings badge, when the edition keeps edited .sam files.
        const float badgeH = 30, bw = std::min(play.w, text_.Width(style::kSmallBold, kEditedLabel) + 32);
        EditedBadge(i, {r.CentreX() - bw * 0.5f, pill.y - 12 - badgeH, bw, badgeH});
        readyPlay_[i] = play;
        if (ui_.Button(std::string("ready-play-") + assets::EditionName(kEditions[i]), play, "Play", ButtonKind::Go,
                       true, style::kHeadline))
            StartPlay(i, goldOn);
    }
    tilesShown_ = true;
    readyShown_ = true;
}

void LauncherUi::DrawChecking(const Rect& w) {
    float top = DrawHeader(w, false);
    const float m = metric::kMargin, pad = 20;
    Rect panel{m, top, w.w - 2 * m, w.Bottom() - m - top};
    ui_.Panel(panel, colour::kYellowSoft, colour::kYellow);
    Rect in = panel.Inset(pad);
    float y = in.y;
    std::string head = "Checking your files";
    if (!queued_.empty()) head += ", " + FormatCount(queued_.size()) + " more to go";
    text_.Draw(style::kHeadline, in.x, y, text_.Fit(style::kHeadline, head, in.w, false), colour::kInk);
    y += text_.LineHeight(style::kHeadline) + 6;

    std::string count, bytes;
    float fraction = -1;
    if (scanning_) {
        count = "Opening what you dropped: " + Files(counter_.total) + " found";
    } else if (counter_.total) {
        count = FormatCount(counter_.n) + " of " + Files(counter_.total);
        if (counter_.totalBytes) {
            bytes = FormatBytes(counter_.bytes) + " of " + FormatBytes(counter_.totalBytes);
            fraction = static_cast<float>(static_cast<double>(counter_.bytes) / counter_.totalBytes);
        } else {
            fraction = static_cast<float>(counter_.n) / counter_.total;
        }
    } else {
        count = "Starting";
    }
    text_.Draw(style::kBodyBold, in.x, y, count, colour::kInk);
    if (!bytes.empty())
        text_.Draw(style::kBody, in.Right() - text_.Width(style::kBody, bytes), y, bytes, colour::kInk);
    y += text_.LineHeight(style::kBody) + 2;
    text_.Draw(style::kSmall, in.x, y, text_.Fit(style::kSmall, counter_.path, in.w, true), colour::kInkSoft);
    y += text_.LineHeight(style::kSmall) + 8;
    ui_.ProgressBar({in.x, y, in.w, 26}, fraction);
    y += 26 + 12;

    const float buttonH = 38;
    Rect log{in.x, y, in.w, in.Bottom() - buttonH - 12 - y};
    ui_.LogList("log", log, log_);
    float cw = ui_.ButtonWidth("Cancel");
    float by = in.Bottom() - buttonH;
    text_.Draw(style::kSmall, in.x, by + (buttonH - text_.LineHeight(style::kSmall)) * 0.5f,
               text_.Fit(style::kSmall, "Files the games do not use are counted, not listed.", in.w - cw - 16, false),
               colour::kInk);
    if (ui_.Button("cancel", {in.Right() - cw, by, cw, buttonH}, "Cancel", ButtonKind::Danger)) {
        queued_.clear();
        backend_.Cancel();
    }
}

void LauncherUi::DrawWarningBadge(float x, float y, float radius) {
    canvas_.FillCircle(x, y, radius, colour::kInk);
    canvas_.FillCircle(x, y, radius - 2.5f, colour::kOrange);
    canvas_.Polyline({{x, y - radius * 0.45f}, {x, y + radius * 0.1f}}, 5, colour::kPaper);
    canvas_.FillCircle(x, y + radius * 0.42f, 3, colour::kPaper);
}

bool LauncherUi::LanguageAskShown() const {
#ifdef TPW_PORT_FIX
    if (languageOffers_.empty()) return false;
    const assets::LanguageStatus& language = languageOffers_.front();
    return language.unofficial && language.description == kUnofficialUnknown &&
           std::find(languageAsked_.begin(), languageAsked_.end(), language.name) == languageAsked_.end();
#else
    return false;
#endif
}

void LauncherUi::DrawLanguageAsk(const Rect& w) {
#ifdef TPW_PORT_FIX
    const std::string id = languageOffers_.front().name;
    if (languageAskFor_ != id) {
        languageAskFor_ = id;
        languageAskChoice_ = assets::SuggestedTranslationLanguage(roundPaths_);
        languageAskOpen_ = false;
    }
    // English names, with the language's own where the launcher's font draws it (Latin-1: not Cyrillic or Greek).
    std::vector<std::string> names;
    for (const assets::TranslationLanguage& l : assets::TranslationLanguages())
        names.push_back(*l.own ? std::string(l.name) + " (" + l.own + ")" : std::string(l.name));
    const bool interactive = !dragging_, open = languageAskOpen_;
    if (open) ui_.SetInteractive(false);
    const float badgeR = 24, pw = std::min(w.w - 2 * metric::kMargin, 640.0f), tw = pw - 40 - 2 * badgeR - 16;
    float textH = 2 + text_.LineHeight(style::kHeadline) * text_.Wrap(style::kHeadline, kLanguageAskTitle, tw).size() + 6;
    textH += text_.LineHeight(style::kHeading) * text_.Wrap(style::kHeading, kUnofficialWarning, tw).size() + 4;
    textH += text_.LineHeight(style::kBody) * text_.Wrap(style::kBody, kLanguageAskLine, tw).size() + 12 + 38;
    const float ph = 40 + std::max(textH, 2 * badgeR) + 18 + 38;
    const Rect panel{w.CentreX() - pw * 0.5f, w.CentreY() - ph * 0.5f, pw, ph};
    canvas_.FillRound(w, 0, colour::kDim);
    ui_.Panel(panel, colour::kYellowSoft, colour::kYellow);
    const Rect in = panel.Inset(20);
    DrawWarningBadge(in.x + badgeR, in.y + badgeR, badgeR);
    const float tx = in.x + 2 * badgeR + 16;
    float y = in.y + 2;
    y += text_.DrawWrapped(style::kHeadline, tx, y, tw, kLanguageAskTitle, colour::kInk) + 6;
    y += text_.DrawWrapped(style::kHeading, tx, y, tw, kUnofficialWarning, colour::kInk) + 4;
    y += text_.DrawWrapped(style::kBody, tx, y, tw, kLanguageAskLine, colour::kInk) + 12;
    languageAskField_ = {tx, y, std::min(tw, 320.0f), 38};
    const bool chosen = languageAskChoice_ >= 0 && languageAskChoice_ < static_cast<int>(names.size());
    if (ui_.Dropdown("language-ask", languageAskField_,
                     chosen ? names[static_cast<size_t>(languageAskChoice_)] : std::string(kLanguageAskChoose), open))
        languageAskOpen_ = true;
    y = std::max(y + 38, in.y + 2 * badgeR) + 18;
    const float nameW = ui_.ButtonWidth(kLanguageAskName), noW = ui_.ButtonWidth(kLanguageNotNow);
    languageAskNameRect_ = {in.Right() - nameW, y, nameW, 38};
    languageNotNowRect_ = {languageAskNameRect_.x - 12 - noW, y, noW, 38};
    if (ui_.Button("language-ask-not-now", languageNotNowRect_, kLanguageNotNow, ButtonKind::Quiet)) {
        languageAsked_.push_back(id);   // its name stays; the offer to switch to it follows
    } else if (ui_.Button("language-ask-name", languageAskNameRect_, kLanguageAskName, ButtonKind::Go, chosen)) {
        const std::string language = assets::TranslationLanguages()[static_cast<size_t>(languageAskChoice_)].name;
        std::string newId, err;
        if (!backend_.NameLanguage(id, language, newId, err)) {
            ShowNotice(std::string(kLanguageNameError) + err, true);
            languageAsked_.push_back(id);
        } else {
            // The result's line and a setting that named it follow the new name; the offer is the named translation's.
            for (int i = 0; i < 2; ++i) {
                std::string ignored;
                if (backend_.Setting(LanguageKey(kEditions[i])) == id && backend_.SaveSetting(LanguageKey(kEditions[i]), newId, ignored))
                    language_[i] = newId;
            }
            const std::string before = id.substr(11) + " (unofficial translation)",
                              after = (newId.compare(0, 11, "Unofficial-") == 0 ? newId.substr(11) : newId) +
                                      " (unofficial translation)";
            for (std::string& line : round_.translations)
                if (line.compare(0, before.size(), before) == 0) line.replace(0, before.size(), after);
            result_ = DescribeResult(round_, before_);
            RefreshLanguages();
            languageOffers_.erase(languageOffers_.begin());
            const auto named = std::find_if(languages_.begin(), languages_.end(),
                                            [&](const assets::LanguageStatus& l) { return l.name == newId; });
            if (named != languages_.end()) languageOffers_.insert(languageOffers_.begin(), *named);
        }
    }
    if (open) {
        ui_.SetInteractive(interactive);
        bool close = false;
        ui_.DropList("language-ask-list", languageAskField_, w.Inset(8), names, languageAskChoice_, close, &languageAskRows_);
        if (close) languageAskOpen_ = false;
    } else {
        languageAskRows_.clear();
    }
#else
    (void)w;
#endif
}

// The language offer's box for a park the game did not open: what it needs, one line a mod with the Mods box's question for
// it (ModQuestion), and one button that turns them all on; or, when that would not open the park, what stands in the way.
void LauncherUi::DrawHeldPark(const Rect& w) {
    const launcher::HeldParkOffer offer = HeldParkOfferNow();
    const bool turnOn = offer.kind == launcher::HeldParkOffer::Kind::kTurnOn;
    const auto index = [&](const std::string& id) {
        return static_cast<size_t>(std::find_if(mods_.begin(), mods_.end(), [&](const ModRow& m) { return m.id == id; }) - mods_.begin());
    };
    heldParkTitle_ = !turnOn ? kHeldParkCannot : offer.off.size() == 1 ? kHeldParkOne : kHeldParkMore;
    const size_t named = offer.absent.size() > 4 ? 3 : offer.absent.size();   // more would not fit the smallest window
    for (size_t i = 0; i < named; ++i)
        heldParkLines_.push_back("It needs " + offer.absent[i] + ", a mod this copy of the game does not have.");
    if (named < offer.absent.size())
        heldParkLines_.push_back("It needs " + std::to_string(offer.absent.size() - named) + " more mods this copy of the game does not have.");
    for (const std::string& id : offer.blocked) {
        std::string why;
        ModAllowed(index(id), why);
        heldParkLines_.push_back("It needs " + mods_[index(id)].name + ", which cannot be turned on yet. " + why);
    }
    for (const std::string& id : offer.off) {
        const std::string question = turnOn ? ModQuestion(index(id), true) : "";
        heldParkLines_.push_back(!turnOn             ? "It needs " + mods_[index(id)].name + ", which is off."
                                 : question.empty() ? "Turn on " + mods_[index(id)].name + "?"
                                                    : question);
    }
    if (heldPark_.goldRides > 0)
        heldParkLines_.push_back("It also needs " + std::to_string(heldPark_.goldRides) +
                                 (heldPark_.goldRides == 1 ? " ride" : " rides") + " of the Gold Edition.");
    if (heldPark_.others) heldParkLines_.push_back(kHeldParkOthers);

    const float badgeR = 24, pw = std::min(w.w - 2 * metric::kMargin, 640.0f), tw = pw - 40 - 2 * badgeR - 16;
    const float lh = text_.LineHeight(style::kBody);
    float textH = 2 + text_.LineHeight(style::kHeadline) * text_.Wrap(style::kHeadline, heldParkTitle_, tw).size() + 6 +
                  lh * text_.Wrap(style::kBody, kHeldParkKept, tw).size() + 6;
    for (const std::string& line : heldParkLines_) textH += lh * text_.Wrap(style::kBody, line, tw - 18).size() + 2;
    const float ph = 40 + std::max(textH, 2 * badgeR) + 18 + 38;
    const Rect panel{w.CentreX() - pw * 0.5f, w.CentreY() - ph * 0.5f, pw, ph};
    canvas_.FillRound(w, 0, colour::kDim);
    ui_.Panel(panel, colour::kYellowSoft, colour::kYellow);
    const Rect in = panel.Inset(20);
    DrawWarningBadge(in.x + badgeR, in.y + badgeR, badgeR);
    const float tx = in.x + 2 * badgeR + 16;
    float y = in.y + 2;
    y += text_.DrawWrapped(style::kHeadline, tx, y, tw, heldParkTitle_, colour::kInk) + 6;
    y += text_.DrawWrapped(style::kBody, tx, y, tw, kHeldParkKept, colour::kInk) + 6;
    for (const std::string& line : heldParkLines_) {
        canvas_.FillCircle(tx + 5, y + lh * 0.5f, 3.5f, colour::kOrangeDeep);
        y += text_.DrawWrapped(style::kBody, tx + 18, y, tw - 18, line, colour::kInk) + 2;
    }
    y = std::max(y, in.y + 2 * badgeR) + 18;
    const char* no = turnOn ? "Keep off" : "Close";
    const float yesW = ui_.ButtonWidth("Yes, turn on"), noW = ui_.ButtonWidth(no);
    if (turnOn) heldParkYesRect_ = {in.Right() - yesW, y, yesW, 38};
    heldParkNoRect_ = {(turnOn ? heldParkYesRect_.x - 12 : in.Right()) - noW, y, noW, 38};
    if (ui_.Button("held-park-no", heldParkNoRect_, no, ButtonKind::Quiet)) {
        ForgetHeldPark();
    } else if (turnOn && ui_.Button("held-park-yes", heldParkYesRect_, "Yes, turn on", ButtonKind::Go)) {
        for (const std::string& id : offer.off) {   // the last one on takes the note away (SwitchMod)
            std::string why;
            if (!ModAllowed(index(id), why)) return;   // two that cannot be on together: the box stays and says so
            SwitchMod(index(id), true);
            if (modsMessage_.empty()) continue;
            ShowNotice(modsMessage_, true);   // the box stays, with the mods that are still off
            modsMessage_.clear();
            return;
        }
    }
}

void LauncherUi::DrawLanguageOffer(const Rect& w) {
    if (LanguageAskShown()) {
        DrawLanguageAsk(w);
        return;
    }
    const assets::LanguageStatus language = languageOffers_.front();
    const std::string title = LanguageUnlockedText(language);
    // An unofficial pack in the result screen's amber style: the "!" badge, the notice, and what it is and changes as
    // the result's dotted lines.
    std::vector<std::string> lines;
    if (language.unofficial) {
        if (!language.description.empty()) lines.push_back(language.description);
        lines.push_back(LanguageChangesText(language));
    }
    const float badgeR = 24, pw = std::min(w.w - 2 * metric::kMargin, 640.0f), tw = pw - 40 - 2 * badgeR - 16;
    const float lh = text_.LineHeight(style::kBody);
    float textH = 2 + text_.LineHeight(style::kHeadline) * text_.Wrap(style::kHeadline, title, tw).size() + 6;
    if (language.unofficial)
        textH += text_.LineHeight(style::kHeading) * text_.Wrap(style::kHeading, kUnofficialWarning, tw).size() + 4;
    for (const std::string& line : lines) textH += lh * text_.Wrap(style::kBody, line, tw - 18).size() + 2;
    const float ph = 40 + std::max(textH, 2 * badgeR) + 18 + 38;
    const Rect panel{w.CentreX() - pw * 0.5f, w.CentreY() - ph * 0.5f, pw, ph};
    canvas_.FillRound(w, 0, colour::kDim);
    ui_.Panel(panel, colour::kYellowSoft, colour::kYellow);
    const Rect in = panel.Inset(20);
    if (language.unofficial)
        DrawWarningBadge(in.x + badgeR, in.y + badgeR, badgeR);
    else
        ui_.DrawBadge(Badge::Check, in.x + badgeR, in.y + badgeR, badgeR, 1);
    const float tx = in.x + 2 * badgeR + 16;
    float y = in.y + 2;
    y += text_.DrawWrapped(style::kHeadline, tx, y, tw, title, colour::kInk) + 6;
    if (language.unofficial) y += text_.DrawWrapped(style::kHeading, tx, y, tw, kUnofficialWarning, colour::kInk) + 4;
    for (const std::string& line : lines) {
        canvas_.FillCircle(tx + 5, y + lh * 0.5f, 3.5f, colour::kOrangeDeep);
        y += text_.DrawWrapped(style::kBody, tx + 18, y, tw - 18, line, colour::kInk) + 2;
    }
    y = std::max(y, in.y + 2 * badgeR) + 18;
    const float yesW = ui_.ButtonWidth(kLanguageSwitchNow), noW = ui_.ButtonWidth(kLanguageNotNow);
    languageSwitchRect_ = {in.Right() - yesW, y, yesW, 38};
    languageNotNowRect_ = {languageSwitchRect_.x - 12 - noW, y, noW, 38};
    if (ui_.Button("language-not-now", languageNotNowRect_, kLanguageNotNow, ButtonKind::Quiet)) {
        languageOffers_.erase(languageOffers_.begin());
    } else if (ui_.Button("language-switch-now", languageSwitchRect_, kLanguageSwitchNow, ButtonKind::Go)) {
        bool saved = true;
        for (int i = 0; i < 2; ++i) {
            const auto choices = LanguageChoicesFor(i);
            if (std::none_of(choices.begin(), choices.end(), [&](const LanguageChoice& c) { return c.name == language.name; })) continue;
            std::string err;
            if (backend_.SaveSetting(LanguageKey(kEditions[i]), language.name, err)) language_[i] = language.name;
            else {
                saved = false;
                ShowNotice(std::string(kLanguageSwitchError) + err, true);
            }
        }
        if (saved) languageOffers_.erase(languageOffers_.begin());
    }
}

void LauncherUi::DrawResult(const Rect& w) {
    float top = DrawHeader(w, true);
    const float m = metric::kMargin, pad = 20;
    const float tileH = TileHeight(w.w - 2 * m);
    Rect tiles{m, w.Bottom() - m - tileH, w.w - 2 * m, tileH};
    Rect panel{m, top, w.w - 2 * m, tiles.y - metric::kGap - 4 - top};
    ui_.Panel(panel, colour::kYellowSoft, colour::kYellow);
    Rect in = panel.Inset(pad);

    const float badgeR = 24;
    float bx = in.x + badgeR, by = in.y + badgeR;
    if (result_.good) {
        ui_.DrawBadge(Badge::Check, bx, by, badgeR, 1);
    } else {
        DrawWarningBadge(bx, by, badgeR);
    }
    float tx = in.x + 2 * badgeR + 16, tw = in.Right() - tx;
    float y = in.y + 2;
    y += text_.DrawWrapped(style::kHeadline, tx, y, tw, result_.headline, colour::kInk) + 6;

    const float buttonH = 38;
    float limit = in.Bottom() - buttonH - 8;
    float lh = text_.LineHeight(style::kBody);
    for (const std::string& line : result_.lines) {
        std::vector<std::string> wrapped = text_.Wrap(style::kBody, line, tw - 18);
        if (y + lh * wrapped.size() > limit) break;
        canvas_.FillCircle(tx + 5, y + lh * 0.5f, 3.5f, colour::kOrangeDeep);
        for (const std::string& part : wrapped) {
            text_.Draw(style::kBody, tx + 18, y, part, colour::kInk);
            y += lh;
        }
        y += 2;
    }

    float x = in.Right();
    float by2 = in.Bottom() - buttonH;
    if (AnyPlayable()) {
        float pw = ui_.ButtonWidth("Play") + 30;
        x -= pw;
        if (ui_.Button("result-play", {x, by2, pw, buttonH}, "Play", ButtonKind::Go)) OpenPlay();
        x -= 12;
    }
    float dw = ui_.ButtonWidth("Drop more discs");
    x -= dw;
    if (ui_.Button("result-more", {x, by2, dw, buttonH}, "Drop more discs", ButtonKind::Plain))
        screen_ = Screen::Home;

    DrawTiles(tiles);
}

void LauncherUi::DrawPlay(const Rect& w) {
    float top = DrawHeader(w, true);
    const float m = metric::kMargin;
    Rect panel{m, top, w.w - 2 * m, w.Bottom() - m - top};
    ui_.Panel(panel, colour::kYellowSoft, colour::kYellow);
    float colW = std::min(panel.w - 48, 520.0f);
    const float cardH = 66, playH = 56;
    // A Windows edition's line says what it lacks (WindowsEditionNote), wrapped under the edition's line.
    const std::string note = WindowsEditionNote(status_[playIndex_].edition);
    const std::vector<std::string> noteLines =
        note.empty() ? std::vector<std::string>() : text_.Wrap(style::kSmall, note + ".", std::min(panel.w - 48, 520.0f));
    float contentH = text_.LineHeight(style::kHeadline) + 12 + 46 + 8 + 2 * text_.LineHeight(style::kSmall) + 4 + 14 +
                     cardH + 18 + 6 + playH + noteLines.size() * text_.LineHeight(style::kSmall);
    Rect col{panel.CentreX() - colW * 0.5f, panel.y + 20, colW, panel.h - 40};
    float y = col.y + std::max(0.0f, (col.h - 46 - contentH) * 0.5f);   // 46: the Back button's row

    text_.DrawCentred(style::kHeadline, {col.x, y, col.w, text_.LineHeight(style::kHeadline)}, "Ready to play",
                      colour::kInk);
    y += text_.LineHeight(style::kHeadline) + 12;

    std::vector<std::string> options = {EditionTitle(assets::kEditionUs), EditionTitle(assets::kEditionEur)};
    std::vector<bool> enabled = {status_[0].unlocked, status_[1].unlocked};
    int selected = playIndex_;
    if (ui_.Segmented("edition", {col.x, y, col.w, 46}, options, enabled, selected)) playIndex_ = selected;
    y += 46 + 8;
    const EditionStatus& s = status_[playIndex_];
    std::string line = std::string(EditionGame(s.edition)) + ": " +
                       (s.unlocked ? Files(s.filesPresent) + " confirmed" : DescribeTile(s).detail);
    text_.DrawCentred(style::kSmall, {col.x, y, col.w, text_.LineHeight(style::kSmall)},
                      text_.Fit(style::kSmall, line, col.w, false), colour::kInk);
    y += text_.LineHeight(style::kSmall);
    for (const std::string& l : noteLines) {
        text_.DrawCentred(style::kSmall, {col.x, y, col.w, text_.LineHeight(style::kSmall)}, l, colour::kInkSoft);
        y += text_.LineHeight(style::kSmall);
    }
    y += 4;
    int other = 1 - playIndex_;
    if (!status_[other].unlocked) {
        std::string unlock = std::string("The ") + EditionTitle(kEditions[other]) + ": " + DescribeSlot(all_, other).detail;
        text_.DrawCentred(style::kSmall, {col.x, y, col.w, text_.LineHeight(style::kSmall)},
                          text_.Fit(style::kSmall, unlock, col.w, false), colour::kInkSoft);
    }
    y += text_.LineHeight(style::kSmall) + 14;

    // The Gold rides, a toggle per edition.
    const EditionStatus& gold = status_[2];
    Rect card{col.x, y, col.w, cardH};
    canvas_.Outlined(card, 14, 2.5f, colour::kCream, colour::kInk);
    ui_.DrawBadge(gold.unlocked ? Badge::Check : gold.present ? Badge::Partial : Badge::Lock, card.x + 30,
                  card.CentreY(), 15,
                  NeededShare(gold));
    float gx = card.x + 56, gw = card.w - 56 - 80;
    text_.Draw(style::kHeading, gx, card.y + 10, EditionTitle(assets::kEditionGold), colour::kInk);
    std::string goldLine = gold.unlocked ? std::string("Adds the rides of the PC Gold bonus CD to this edition")
                                         : DescribeTile(gold).detail;
    text_.Draw(style::kSmall, gx, card.y + 12 + text_.LineHeight(style::kHeading),
               text_.Fit(style::kSmall, goldLine, gw, false), colour::kInkSoft);
    // The switch is the all-confirmed home's tile's: gold_, kept in launcher.ini. Without the Gold data it shows off and
    // cannot be flipped; the kept state waits for the data.
    bool goldOn = gold.unlocked && gold_[playIndex_];
    if (ui_.Toggle(std::string("gold-") + assets::EditionName(kEditions[playIndex_]),
                   {card.Right() - 16 - 56, card.CentreY() - 16, 56, 32}, goldOn, gold.unlocked))
        SetGold(playIndex_, goldOn);
    y += cardH + 18;

    float playW = 220;
    float bottom = std::max(y + playH, col.Bottom());
    Rect play{col.CentreX() - playW * 0.5f, std::min(y + 6, bottom - playH), playW, playH};
    if (ui_.Button("play", play, "Play", ButtonKind::Go, s.unlocked, style::kHeadline)) StartPlay(playIndex_, goldOn);
    float backW = ui_.ButtonWidth("Back");
    if (ui_.Button("play-back", {panel.x + 20, panel.Bottom() - 20 - 38, backW, 38}, "Back", ButtonKind::Quiet))
        screen_ = Screen::Home;
}

// The Graphics section's options: the original's GraphicalOptions that change what the port shows, with the choices the
// options files' comments list. Texture quality's Min and Low look alike here (both half-size textures), as do Medium and
// High, so it offers Low and High; any visitor shadow but Off is High in the game (EngineStartup_SetOptions), so that one
// offers Off and On. Visitor looks is the files' GameOptions NUMKIDS, which the detail level sets like the others and
// which only picks how many of the visitors' sprites load: its choices are the files' 0 to 3, shown as the looks the
// game loads for each (COptions::GetNumKidSprites: 2, 4, 6 or all 8 of them; at 0 the mechanics get one look of their
// two), not as the files' comment's 4, 6, 8 and Max. From tpw-port PR #31 by samueleagle91.
const std::vector<SamOption>& SamOptions() {
    static const std::vector<SamOption> kOptions = {
        {"sam_view_distance", 17, "View distance", "How far first person sees", {"Short", "Med", "Long", "Max"},
         {0, 1, 2, 3}},
        {"sam_sky_quality", 6, "Sky layers", "Layers of cloud in the sky", {"1", "2", "4"}, {1, 2, 4}},
        {"sam_sky_shadow", 8, "Cloud shadows", "Clouds' shadows across the ground", {"Off", "On"}, {0, 1}},
        {"sam_procedural_texturing", 3, "Ground blending", "Detail in the ground", {"Off", "16", "32", "64"},
         {0, 1, 2, 3}},
        {"sam_texture_quality", 1, "Texture quality", "Low draws the textures at half size", {"Low", "High"}, {1, 3}},
        {"sam_lighting", 18, "Lighting", "Light and shade across the park", {"Off", "On"}, {0, 1}},
        {"sam_sprite_shadow", 10, "Visitor shadows", "The shadows the visitors cast", {"Off", "On"}, {0, 3}},
        {"sam_num_kids", 24, "Visitor looks", "How many kinds of visitor the park shows", {"2", "4", "6", "8"},
         {0, 1, 2, 3}},
    };
    return kOptions;
}

int SamChoice(const SamOption& option, const std::string& value) {
    for (size_t i = 0; i < option.values.size(); ++i)
        if (value == std::to_string(option.values[i])) return static_cast<int>(i);
    return -1;
}

int FrameRateSetting(const std::string& value) {
    if (value.empty() || value.size() > 4 || !std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return 0;
    const int rate = std::stoi(value);
    return rate >= kFrameRateLowest ? rate : 0;
}

std::string LanguageShownName(const std::string& name) {
    if (name.compare(0, 11, "Unofficial-") == 0) return LanguageShownName(name.substr(11));
    static const std::pair<const char*, const char*> kShown[] = {
        {"English", "English"}, {"American", "American English"}, {"French", "Fran\xC3\xA7" "ais"},
        {"German", "Deutsch"}, {"Danish", "Dansk"}, {"Swedish", "Svenska"}, {"Spanish", "Espa\xC3\xB1" "ol"},
        {"Italian", "Italiano"}, {"Dutch", "Nederlands"}, {"Polish", "Polski"},
        // The fonts hold Latin-1 and a little punctuation (text.cpp), no CJK or Hebrew: these five keep their English
        // names.
        {"Japanese", "Japanese"}, {"Korean", "Korean"}, {"TraditionalChinese", "Traditional Chinese"},
        {"SimplifiedChinese", "Simplified Chinese"}, {"Hebrew", "Hebrew"},
    };
    for (const auto& shown : kShown)
        if (name == shown.first) return shown.second;
    return name;
}

std::vector<LanguageChoice> LanguageChoices(Edition edition, const std::vector<assets::LanguageStatus>& languages) {
    const std::string own = OwnLanguage(edition);
    std::vector<LanguageChoice> out = {{own, LanguageShownName(own)}};
    for (const assets::LanguageStatus& l : languages) {
        if (l.name == own || l.state == assets::LanguageStatus::State::Absent) continue;
        // Its text, swear filter and meshes all there, and the base edition's date fonts when it takes those; its speech
        // may be short, the edition's own recordings then take the missing ones' places (platform/language_pack.h).
        bool usable = l.textPresent == l.text && l.filterPresent == l.filter && l.meshesPresent == l.meshes &&
                      (!l.baseDateFonts || l.baseDateFontsPresent);
        if (!usable) continue;
        std::string shown = LanguageShownName(l.name);
        if (l.unofficial) shown += kUnofficialSuffix;
        if (l.speechPresent == 0 && l.speech > 0) shown += " (speech in English)";
        else if (l.speechPresent < l.speech) shown += " (some speech in English)";
        out.push_back({l.name, shown});
    }
    return out;
}

int LanguageChoiceIndex(const std::vector<LanguageChoice>& choices, const std::string& value) {
    for (size_t i = 0; i < choices.size(); ++i)
        if (choices[i].name == value) return static_cast<int>(i);
    return 0;
}

std::vector<GameDataRow> GameDataRows(const EditionStatus all[6], const std::vector<assets::LanguageStatus>& languages,
                                      const std::vector<ModRow>& mods) {
    const auto join = [](const std::vector<std::string>& parts) {
        std::string out;
        for (size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
        return out;
    };
    // An edition's tile (DescribeSlot's words): unlocked from either release, the Mac one named first.
    const auto edition = [&](int slot, const char* name, const char* tag) {
        const EditionStatus& shown = SlotStatus(all, slot);
        const TileText t = DescribeSlot(all, slot);
        GameDataRow row{name, tag, shown.unlocked, 0, {}};
        row.fraction = NeededShare(shown);
        if (!shown.unlocked) {
            row.line = shown.present ? t.state + " confirmed. " + t.detail : t.detail;
        } else if (slot == 2) {
            row.line = "From the PC Gold bonus CD, " + Files(shown.filesPresent) + " confirmed";
        } else {
            const bool mac = all[StatusIndex(kEditions[slot])].unlocked;
            const bool windows = all[StatusIndex(WindowsEdition(slot))].unlocked;
            row.line = std::string(mac && windows ? "Mac and Windows releases" : mac ? "Mac release" : "Windows release") +
                       ", " + Files(shown.filesPresent) + " confirmed";
            if (!mac && !WindowsEditionNote(shown.edition).empty()) row.line += "; no Mac bonus rides";
        }
        return row;
    };
    std::vector<GameDataRow> rows;
    rows.push_back(edition(0, "Sim Theme Park", "US edition"));
    rows.push_back(edition(1, "Theme Park World", "European edition"));
    rows.push_back(edition(2, "Gold Edition", "bonus rides for both games"));

    // The PlayStation rides: the mod whose content folder the player's PlayStation disc is converted into, unlocked once
    // that folder holds its rides (launcher/main.cpp). The converter takes the games' own files as well.
    GameDataRow ps1{"PlayStation rides mod", "switched on in Mods", false, 0, {}};
    const ModRow* mod = nullptr;
    for (const ModRow& m : mods)
        if (m.content == "ps1") mod = &m;
    if (mod == nullptr) {
        ps1.line = mods.empty() ? "This build has no mods" : "This build does not have it";
    } else if (!mod->rides.empty() && mod->stale) {
        ps1.unlocked = true;
        ps1.fraction = 1;
        ps1.line = kPs1StaleLine;
    } else if (!mod->rides.empty()) {
        ps1.unlocked = true;
        ps1.fraction = 1;
        ps1.line = FormatCount(mod->rides.size()) + " from your PlayStation disc: " + join(mod->rides);
    } else if (!rows[0].unlocked && !rows[1].unlocked) {
        ps1.line = "Unlock a game above first, then drag in your PlayStation disc";
    } else {
        ps1.line = "Drag in your PlayStation disc (US, European or Japanese) to unlock";
    }
    rows.push_back(ps1);

    // The Theme Park Inc worlds: the same for the mod whose content folder the player's Theme Park Inc disc (or its
    // installed folder) is converted into, unlocked once that folder holds its three worlds (platform/tpi_content.h).
    GameDataRow tpi{kTpiModName, "switched on in Mods", false, 0, {}};
    mod = nullptr;
    for (const ModRow& m : mods)
        if (m.content == "tpi") mod = &m;
    if (mod == nullptr) {
        tpi.line = mods.empty() ? "This build has no mods" : "This build does not have it";
    } else if (!mod->rides.empty() && mod->stale) {
        tpi.unlocked = true;
        tpi.fraction = 1;
        tpi.line = kTpiStaleLine;
    } else if (!mod->rides.empty()) {
        tpi.unlocked = true;
        tpi.fraction = 1;
        tpi.line = FormatCount(mod->rides.size()) + (mod->rides.size() == 1 ? " world" : " worlds") +
                   " from your SimCoaster AKA Theme Park Inc disc: " + join(mod->rides);
    } else if (!rows[0].unlocked && !rows[1].unlocked) {
        tpi.line = "Unlock a game above first, then drag in your SimCoaster AKA Theme Park Inc disc";
    } else {
        tpi.line = "Drag in your SimCoaster AKA Theme Park Inc disc or its installed folder to unlock";
    }
    rows.push_back(tpi);

    // Languages: every one besides English and American (the editions' own) that the Settings box's Language rows offer
    // for either edition (LanguageChoices).
    GameDataRow lang{"Languages", "chosen in Settings", false, 0, {}};
    std::vector<std::string> usable, partial;
    const auto label = [&](const std::string& name) {
        const auto found = std::find_if(languages.begin(), languages.end(),
                                        [&](const assets::LanguageStatus& l) { return l.name == name; });
        return LanguageShownName(name) + (found != languages.end() && found->unofficial ? kUnofficialSuffix : "");
    };
    for (Edition e : {assets::kEditionUs, assets::kEditionEur})
        for (const LanguageChoice& c : LanguageChoices(e, languages))
            if (c.name != "English" && c.name != "American" &&
                std::find(usable.begin(), usable.end(), label(c.name)) == usable.end())
                usable.push_back(label(c.name));
    for (const assets::LanguageStatus& l : languages)
        if (l.name != "English" && l.name != "American" && l.state != assets::LanguageStatus::State::Absent &&
            std::find(usable.begin(), usable.end(), label(l.name)) == usable.end())
            partial.push_back(label(l.name));
    if (!usable.empty()) {
        lang.unlocked = true;
        lang.fraction = 1;
        lang.line = join(usable) + ", besides English";
    } else if (!partial.empty()) {
        lang.fraction = 0.5f;
        lang.line = "Partly there: " + join(partial) + ". Drag in the rest of its disc to unlock";
    } else {
        lang.line = "Drag in a disc in another language, such as French or German, to unlock";
    }
    rows.push_back(lang);
    return rows;
}

void LauncherUi::DrawSettings(const Rect& w) {
    canvas_.FillRound(w, 0, colour::kDim);
    const float rowH = 50;
    float pw = std::min(w.w - 2 * metric::kMargin, 640.0f);
    float titleH = text_.LineHeight(style::kHeadline) + 12;
    // Everything below the title, as drawn below: the Game section's 10 rows, Show Ride Badges (kRideBadgesRow) and Hide lightning flash (kLightningFlashRow), the Renderer and Fill Around Camera rows (counted last) when shown.
    // A row added below is counted here too; the Settings scroll test checks the sum against what is drawn.
    float bodyH = 2 * (text_.LineHeight(style::kBodyBold) + 4) + 40 + text_.LineHeight(style::kSmall) + 14 + 3 * rowH +
                  4 + 2 * text_.LineHeight(style::kSmallBold) + text_.LineHeight(style::kBodyBold) + 4 + (10 + (kRideBadgesRow ? 1 : 0) + (kLightningFlashRow ? 1 : 0)) * rowH +
                  (kFreeCameraRow ? (freeCamera_ ? 8 : 1) : 0) * rowH +
                  text_.LineHeight(style::kBodyBold) + 4 + 2 * rowH +
                  text_.LineHeight(style::kBodyBold) + 4 + static_cast<float>(SamOptions().size() + 1 + (kDrawDistanceRow ? 1 : 0)) * rowH +
                  text_.LineHeight(style::kBodyBold) + 4 + 2 * rowH + (rendererRow_ ? rowH : 0.0f) + (fillNotchRow_ ? rowH : 0.0f) +
                  (gameShown_ ? GameOptionsHeight(rowH) + text_.LineHeight(style::kSmall) + 6 : 0.0f);
    float ph = std::min(w.h - 2 * metric::kMargin, titleH + bodyH + 40);
    Rect panel{w.CentreX() - pw * 0.5f, w.CentreY() - ph * 0.5f, pw, ph};
    // An open Language list (drawn last, over the box) takes the pointer: the box below it draws but does not react,
    // and a press outside the list closes it. One opened in this frame shows from the next.
    const int listOpen = languageOpen_;
    const bool playerListOpen = gamePlayerOpen_;
    const bool interactive = ui_.Interactive();
    if (listOpen >= 0 || playerListOpen) ui_.SetInteractive(false);
    ui_.Panel(panel, colour::kPaper, colour::kCream);
    Rect in = panel.Inset(20);
    float y = in.y;
    text_.Draw(style::kHeadline, in.x, y, "Settings", colour::kInk);
    float cw = ui_.ButtonWidth("Close");
    if (ui_.Button("settings-close", {in.Right() - cw, y, cw, 36}, "Close", ButtonKind::Quiet)) {
        settingsOpen_ = false;
        armedRemove_ = -1;
    }
    y += titleH;

    // A window too short for the rest scrolls it under the title: the wheel anywhere over the box moves it a row a
    // line, and a bar in the right margin shows where it is and can be dragged. It is clipped below the Close button and
    // at the box's outline, so the row below the view shows its top. Whether it scrolls is whether the box was capped, an
    // exact comparison: `bodyH - shown` can come out a hair above 0 in a box that fits.
    const float bodyTop = y, shown = in.Bottom() - bodyTop;
    settingsScrolls_ = ph < titleH + bodyH + 40;
    const float maxOffset = settingsScrolls_ ? std::max(0.0f, bodyH - shown) : 0.0f;
    const float barW = 6, barMargin = panel.Right() - metric::kOutline - in.Right();
    const Rect bar{in.Right() + std::round((barMargin - barW) * 0.5f), bodyTop, barW, shown};
    float offset = 0;
    if (settingsScrolls_) {
        offset = ui_.Scroll("settings", panel, rowH, maxOffset, bar, shown);
        ui_.Clip({panel.x + metric::kOutline, bodyTop, panel.w - 2 * metric::kOutline,
                  panel.Bottom() - metric::kOutline - bodyTop});
        y -= offset;
    }
    bool busy = verify_.valid() || backend_.Running();

    // The game's language for each edition (LanguageKey): its own, or one of the data folder's (LanguageChoices).
    text_.Draw(style::kBodyBold, in.x, y, kLanguageHeading, colour::kInk);
    y += text_.LineHeight(style::kBodyBold) + 4;
    for (int i = 0; i < 2; ++i) {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, i % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
        const std::vector<LanguageChoice> choices = LanguageChoicesFor(i);
        int choice = LanguageChoiceIndex(choices, language_[i]);
        const float fieldW = 260;
        std::string line = i == 0 ? "The US edition's text and the advisor's voice"
                                  : "The European edition's text and the advisor's voice";
        if (choice == 0 && !language_[i].empty() && language_[i] != choices[0].name)
            line = LanguageShownName(language_[i]) + " is gone from the data folder";
        else if (choices.size() == 1)
            line = "Drag in a disc in another language to choose it here";
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, i == 0 ? "Sim Theme Park" : "Theme Park World", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, line, row.w - 12 - fieldW - 24, false), colour::kInkSoft);
        languageRects_[i] = {row.Right() - 12 - fieldW, row.CentreY() - 18, fieldW, 36};
        if (ui_.Dropdown(std::string("language-") + assets::EditionName(kEditions[i]), languageRects_[i],
                         choices[static_cast<size_t>(choice)].shown, listOpen == i))
            languageOpen_ = i;
        y += rowH;
    }

    text_.Draw(style::kBodyBold, in.x, y, "Data folder", colour::kInk);
    y += text_.LineHeight(style::kBodyBold) + 4;
    float chw = ui_.ButtonWidth("Change...");
    Rect box{in.x, y, in.w - chw - 12, 36};
    canvas_.Outlined(box, 10, 2.5f, colour::kPaper, colour::kInk);
    text_.Draw(style::kSmall, box.x + 12, box.y + (box.h - text_.LineHeight(style::kSmall)) * 0.5f,
               text_.Fit(style::kSmall, backend_.DataFolder(), box.w - 24, true), colour::kInk);
    if (ui_.Button("change-folder", {box.Right() + 12, y, chw, 36}, "Change...", ButtonKind::Plain, !busy))
        Browse(true, DialogPurpose::DataFolder);
    y += 36 + 4;
    text_.Draw(style::kSmall, in.x, y,
               text_.Fit(style::kSmall, "The checked files are kept here. Files in an old folder stay where they are.",
                         in.w, false),
               colour::kInkSoft);
    y += text_.LineHeight(style::kSmall) + 14;

    text_.Draw(style::kBodyBold, in.x, y, "Editions", colour::kInk);
    y += text_.LineHeight(style::kBodyBold) + 4;
    for (int i = 0; i < 3; ++i) {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, i % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
        const EditionStatus& s = status_[i];
        // A tile's Mac and Windows editions are removed and checked again together.
        const Edition both[2] = {kEditions[i], WindowsEdition(i)};
        const bool present = s.present > 0 || all_[StatusIndex(both[1])].present > 0;
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, EditionTitle(kEditions[i]), colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold), DescribeTile(s).state,
                   colour::kInkSoft);
        std::string id = assets::EditionName(kEditions[i]);
        float bh = 32, by = row.CentreY() - bh * 0.5f;
        float x = row.Right() - 8;
        if (armedRemove_ == i) {
            float kw = ui_.ButtonWidth("Keep"), yw = ui_.ButtonWidth("Yes, remove");
            x -= kw;
            if (ui_.Button("keep-" + id, {x, by, kw, bh}, "Keep", ButtonKind::Quiet)) armedRemove_ = -1;
            x -= yw + 8;
            if (ui_.Button("confirm-remove-" + id, {x, by, yw, bh}, "Yes, remove", ButtonKind::Danger, !busy)) {
                std::string err;
                bool removed = backend_.RemoveEdition(both[0], err);
                if (removed && both[1] != both[0]) removed = backend_.RemoveEdition(both[1], err);
                if (removed)
                    settingsMessage_ = std::string("The ") + EditionTitle(kEditions[i]) + " was removed.";
                else
                    settingsMessage_ = "Cannot remove it: " + err;
                armedRemove_ = -1;
                RefreshStatus();
                RefreshLanguages();
            }
            const char* ask = "Remove its files?";
            text_.Draw(style::kSmallBold, x - 12 - text_.Width(style::kSmallBold, ask),
                       row.CentreY() - text_.LineHeight(style::kSmallBold) * 0.5f, ask, colour::kRed);
        } else {
            float rw = ui_.ButtonWidth("Remove"), vw = ui_.ButtonWidth("Check again");
            x -= rw;
            if (ui_.Button("remove-" + id, {x, by, rw, bh}, "Remove", ButtonKind::Danger, !busy && present))
                armedRemove_ = i;
            x -= vw + 8;
            verifyRects_[i] = {x, by, vw, bh};
            if (ui_.Button("verify-" + id, verifyRects_[i], "Check again", ButtonKind::Plain, !busy && present)) {
                verifyIndex_ = i;
                settingsMessage_.clear();
                ImportBackend* backend = &backend_;
                const Edition mac = both[0], windows = both[1];
                verify_ = std::async(std::launch::async, [backend, mac, windows] {
                    VerifyResult r;
                    r.removed = backend->VerifyEdition(mac, r.err);
                    if (r.removed >= 0 && windows != mac) {
                        const long more = backend->VerifyEdition(windows, r.err);
                        r.removed = more < 0 ? more : r.removed + more;
                    }
                    return r;
                });
            }
        }
        y += rowH;
    }

    text_.Draw(style::kBodyBold, in.x, y, "Game", colour::kInk);
    y += text_.LineHeight(style::kBodyBold) + 4;
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Skip the intro films", colour::kInk);
        const bool noFilms = IntroUnavailable();
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, noFilms ? "On: all intro films are missing or damaged. Drop a disc to add them."
                                                  : "Play goes straight to the lobby, without the logos and the opening film",
                             row.w - 12 - 56 - 24, false),
                   colour::kInkSoft);
        bool skip = noFilms || skipIntro_;
        if (ui_.Toggle("skip-intro", {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32}, skip, !noFilms)) {
            skipIntro_ = skip;
            std::string err;
            if (!backend_.SaveSetting(kSkipIntroKey, skipIntro_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Back to the launcher after playing", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "When the game quits, this window opens again", row.w - 12 - 56 - 24, false),
                   colour::kInkSoft);
        if (ui_.Toggle("back-to-launcher", {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32}, backToLauncher_)) {
            std::string err;
            if (!backend_.SaveSetting(kBackToLauncherKey, backToLauncher_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Full screen", colour::kInk);
#if defined(__APPLE__)
        const char* fullScreenLine = fullScreen_ ? "On, the game fills the screen. Cmd+Ctrl+F switches while playing"
                                                : "Off, the game plays in a window. Cmd+Ctrl+F switches while playing";
#else
        const char* fullScreenLine = fullScreen_ ? "On, the game fills the screen. Alt+Enter switches while playing"
                                                : "Off, the game plays in a window. Alt+Enter switches while playing";
#endif
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, fullScreenLine, row.w - 12 - 56 - 24, false), colour::kInkSoft);
        if (ui_.Toggle("full-screen", {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32}, fullScreen_)) {
            std::string err;
            if (!backend_.SaveSetting(kFullScreenKey, fullScreen_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    fillNotchRect_ = {};
    if (fillNotchRow_) {   // Mac: full screen below a MacBook's camera notch (the default) or around it too
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Fill Around Camera", colour::kInk);
        const char* fillNotchLine = fillNotch_
                                        ? "On, the game fills the whole screen; the notch hides a strip at the top centre"
                                        : "Off, full screen stays below the notch";
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, fillNotchLine, row.w - 12 - 56 - 24, false), colour::kInkSoft);
        fillNotchRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("fill-notch", fillNotchRect_, fillNotch_)) {
            std::string err;
            if (!backend_.SaveSetting(kFillNotchKey, fillNotch_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    rendererRect_ = {};
    if (rendererRow_) {   // Linux: the system's OpenGL (the default) or the port's own Vulkan renderer (platform/gfx.h)
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        const float segW = 210;
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Renderer", colour::kInk);
        const char* rendererLine = renderer_ == 0 ? "The system's OpenGL draws the game"
                                                  : "The port's own Vulkan renderer draws the game";
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, rendererLine, row.w - 12 - segW - 24, false), colour::kInkSoft);
        static const std::vector<std::string> kRenderers = {"OpenGL", "Vulkan"};
        static const char* const kValues[] = {"opengl", "vulkan"};
        rendererRect_ = {row.Right() - 12 - segW, row.CentreY() - 18, segW, 36};
        if (ui_.Segmented("renderer", rendererRect_, kRenderers, std::vector<bool>(kRenderers.size(), true), renderer_)) {
            std::string err;
            if (!backend_.SaveSetting(kRendererKey, kValues[renderer_], err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Smooth wheel zoom", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "The mouse wheel eases the zoom toward the pointer", row.w - 12 - 56 - 24, false),
                   colour::kInkSoft);
        if (ui_.Toggle("smooth-zoom", {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32}, smoothZoom_)) {
            std::string err;
            if (!backend_.SaveSetting(kSmoothZoomKey, smoothZoom_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Zoom out further", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "The wheel and the zoom keys can take the camera further out", row.w - 12 - 56 - 24,
                             false),
                   colour::kInkSoft);
        if (ui_.Toggle("far-zoom", {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32}, farZoom_)) {
            std::string err;
            if (!backend_.SaveSetting(kFarZoomKey, farZoom_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    freeCameraRect_ = freeSwipeRect_ = freeGamepadRect_ = {};
    if (kFreeCameraRow) {   // Free camera and, while it is on, its settings, a step in (launcher_ui.h kFreeCameraKey)
        auto keep = [this](const char* key, const std::string& value) {
            std::string err;
            if (!backend_.SaveSetting(key, value, err)) settingsMessage_ = "Cannot keep the setting: " + err;
        };
        auto rowText = [this](const Rect& row, const char* title, const std::string& line, float controlW) {
            float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
            text_.Draw(style::kBodyBold, row.x + 12, ty, title, colour::kInk);
            text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                       text_.Fit(style::kSmall, line, row.w - 12 - controlW - 24, false), colour::kInkSoft);
        };
        auto toggleRow = [&](float indent, const char* id, const char* title, const char* line, bool& value,
                             const char* key, Rect* rect) {
            Rect row{in.x + indent, y, in.w - indent, rowH - 6};
            canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
            rowText(row, title, line, 56);
            const Rect toggle{row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
            if (rect != nullptr) *rect = toggle;
            const bool changed = ui_.Toggle(id, toggle, value);
            if (changed) keep(key, value ? "1" : "0");
            y += rowH;
            return changed;
        };
        auto sliderRow = [&](float indent, const char* id, const char* title, const char* line, int& quarters,
                             const char* key) {
            Rect row{in.x + indent, y, in.w - indent, rowH - 6};
            canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
            const float sliderW = 200, valueW = 64;
            rowText(row, title, line, sliderW + valueW);
            const Rect slider{row.Right() - 12 - sliderW, row.CentreY() - 18, sliderW, 36};
            const bool kept = ui_.Slider(id, slider, quarters, 1, 16);
            const std::string shown = FreeQuartersText(quarters) + "x";
            text_.Draw(style::kButton, slider.x - 12 - text_.Width(style::kButton, shown),
                       row.CentreY() - text_.LineHeight(style::kButton) * 0.5f, shown, colour::kInk);
            if (kept) keep(key, FreeQuartersText(quarters));
            y += rowH;
        };
        toggleRow(0, "free-camera", "Free camera",
                  "Tilt, zoom and fly anywhere: Q E turn, Z X tilt, Tab flies, Home resets; trackpad swipes zoom", freeCamera_,
                  kFreeCameraKey, &freeCameraRect_);
        if (freeCamera_) {
            const float indent = 28;
            {
                Rect row{in.x + indent, y, in.w - indent, rowH - 6};
                canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
                const float segW = 300;
                rowText(row, "Two-finger swipe",
                        freeSwipe_ == 0 ? "Swipes move the park, a pinch zooms" : "Swipes up and down zoom, sideways rotate",
                        segW);
                static const std::vector<std::string> kSwipes = {"Moves the camera", "Zooms and rotates"};
                freeSwipeRect_ = {row.Right() - 12 - segW, row.CentreY() - 18, segW, 36};
                if (ui_.Segmented("free-swipe", freeSwipeRect_, kSwipes, std::vector<bool>(kSwipes.size(), true), freeSwipe_))
                    keep(kFreeSwipeKey, freeSwipe_ == 1 ? "zoom" : "move");
                y += rowH;
            }
            toggleRow(indent, "free-invert", "Invert vertical look", "Moving the mouse up looks down", freeInvert_,
                      kFreeInvertKey, nullptr);
            sliderRow(indent, "free-sensitivity", "Look sensitivity", "How far a drag or a swipe turns the view",
                      freeSensitivity_, kFreeSensitivityKey);
            sliderRow(indent, "free-fly-speed", "Fly speed", "Right button and the wheel change it while flying",
                      freeFlySpeed_, kFreeFlySpeedKey);
            toggleRow(indent, "free-smoothing", "Smoothing", "The camera eases into each turn, tilt and flight", freeSmoothing_,
                      kFreeSmoothingKey, nullptr);
            toggleRow(indent, "free-through-ground", "Fly through the ground", "Flying can go below the ground and the water",
                      freeThroughGround_, kFreeThroughGroundKey, nullptr);
            toggleRow(indent, "free-gamepad", "Gamepad",
                      "Sticks move and look, triggers zoom, Y flies, View resets, bumpers turn", freeGamepad_,
                      kFreeGamepadKey, &freeGamepadRect_);
        }
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Several keys at once", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "Hold two arrow keys to walk and turn at once, as on the PC", row.w - 12 - 56 - 24,
                             false),
                   colour::kInkSoft);
        severalKeysRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("several-keys", severalKeysRect_, severalKeys_)) {
            std::string err;
            if (!backend_.SaveSetting(kSeveralKeysKey, severalKeys_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "W A S D move the camera", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "Scroll and walk with them, two at once for diagonals; A and S no longer open All items",
                             row.w - 12 - 56 - 24, false),
                   colour::kInkSoft);
        wasdCameraRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("wasd-camera", wasdCameraRect_, wasdCamera_)) {
            std::string err;
            if (!backend_.SaveSetting(kWasdCameraKey, wasdCamera_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Varied sounds", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "Sounds change between their recordings, as on the PC", row.w - 12 - 56 - 24,
                             false),
                   colour::kInkSoft);
        if (ui_.Toggle("pc-sound-picks", {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32}, pcSoundPicks_)) {
            std::string err;
            if (!backend_.SaveSetting(kPcSoundPicksKey, pcSoundPicks_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Stereo panning", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "Park sounds are placed left and right with the camera", row.w - 12 - 56 - 24,
                             false),
                   colour::kInkSoft);
        soundPanRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("sound-pan", soundPanRect_, soundPan_)) {
            std::string err;
            if (!backend_.SaveSetting(kSoundPanKey, soundPan_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    if (kRideBadgesRow) {   // Show Ride Badges: only with the port's fixes (launcher_ui.h kRideBadgesKey)
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Show Ride Badges", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, kRideBadgesLine, row.w - 12 - 56 - 24, false), colour::kInkSoft);
        rideBadgesRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("ride-badges", rideBadgesRect_, rideBadges_)) {
            std::string err;
            if (!backend_.SaveSetting(kRideBadgesKey, rideBadges_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    lightningFlashRect_ = {};
    if (kLightningFlashRow) {   // Hide lightning flash: only with the port's fixes (launcher_ui.h kHideLightningFlashKey)
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Hide lightning flash", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "Bolts strike without flashing the whole screen; the thunder stays",
                             row.w - 12 - 56 - 24, false),
                   colour::kInkSoft);
        lightningFlashRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("lightning-flash", lightningFlashRect_, hideLightningFlash_)) {
            std::string err;
            if (!backend_.SaveSetting(kHideLightningFlashKey, hideLightningFlash_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    {
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        const float segW = 210;
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Interface size", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, "Smaller panels show more of the park", row.w - 12 - segW - 24, false),
                   colour::kInkSoft);
        static const std::vector<std::string> kSizes = {"100%", "85%", "70%"};
        static const char* const kValues[] = {"100", "85", "70"};
        interfaceSizeRect_ = {row.Right() - 12 - segW, row.CentreY() - 18, segW, 36};
        if (ui_.Segmented("interface-size", interfaceSizeRect_, kSizes, std::vector<bool>(kSizes.size(), true),
                          interfaceSize_)) {
            std::string err;
            if (!backend_.SaveSetting(kInterfaceSizeKey, kValues[interfaceSize_], err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }

    if (gameShown_) DrawGameOptions(in, y, rowH);

    // The original's options files' graphics options (SamOptions), each Default (the detail level's own) or a choice.
    text_.Draw(style::kBodyBold, in.x, y, "Graphics", colour::kInk);
    y += text_.LineHeight(style::kBodyBold) + 4;
    if (gameShown_) {
        text_.Draw(style::kSmall, in.x, y,
                   text_.Fit(style::kSmall, "Default keeps what each edition's Graphics quality gives; a choice here replaces it",
                             in.w, false),
                   colour::kInkSoft);
        y += text_.LineHeight(style::kSmall) + 6;
    }
    drawDistanceRect_ = {};
    size_t stripe = 0;   // the rows' alternating colours, the Draw distance row counted
    for (size_t i = 0; i < SamOptions().size(); ++i) {
        const SamOption& option = SamOptions()[i];
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, stripe++ % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
        std::vector<std::string> labels = {"Default"};
        labels.insert(labels.end(), option.shown.begin(), option.shown.end());
        const float segW = 80.0f * static_cast<float>(labels.size());
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, text_.Fit(style::kBodyBold, option.title, row.w - 12 - segW - 24, false),
                   colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, option.line, row.w - 12 - segW - 24, false), colour::kInkSoft);
        int& choice = samChoices_[i];
        samRects_[i] = {row.Right() - 12 - segW, row.CentreY() - 18, segW, 36};
        if (ui_.Segmented(option.key, samRects_[i], labels, std::vector<bool>(labels.size(), true), choice)) {
            std::string err;
            const std::string value = choice == 0 ? "default" : std::to_string(option.values[static_cast<size_t>(choice - 1)]);
            if (!backend_.SaveSetting(option.key, value, err)) settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
        if (kDrawDistanceRow && i == 0) {   // Draw distance, right below View distance (launcher_ui.h kDrawDistanceKey)
            Rect drawRow{in.x, y, in.w, rowH - 6};
            canvas_.FillRound(drawRow, 10, stripe++ % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
            const std::vector<std::string> drawLabels = {"Original", "Farther", "Whole world"};
            const float drawW = 3 * 120.0f;
            float dy = drawRow.y + (drawRow.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
            text_.Draw(style::kBodyBold, drawRow.x + 12, dy,
                       text_.Fit(style::kBodyBold, "Draw distance", drawRow.w - 12 - drawW - 24, false), colour::kInk);
            text_.Draw(style::kSmall, drawRow.x + 12, dy + text_.LineHeight(style::kBodyBold),
                       text_.Fit(style::kSmall, "How far rides and walks see", drawRow.w - 12 - drawW - 24,
                                 false),
                       colour::kInkSoft);
            drawDistanceRect_ = {drawRow.Right() - 12 - drawW, drawRow.CentreY() - 18, drawW, 36};
            if (ui_.Segmented("draw-distance", drawDistanceRect_, drawLabels, std::vector<bool>(3, true), drawDistance_)) {
                std::string err;
                if (!backend_.SaveSetting(kDrawDistanceKey, kDrawDistanceValues[drawDistance_], err))
                    settingsMessage_ = "Cannot keep the setting: " + err;
            }
            y += rowH;
        }
    }
    {   // the Frame rate limit (kFrameRateKey): kFrameRateLowest up to the monitor's refresh, which is Monitor (no limit)
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, stripe % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
        if (frameRateTopStale_) {   // the monitor's refresh rate, read again only when the window or the mode changed
            frameRateTopStale_ = false;
            frameRateHighest_ = 60;
            const SDL_DisplayID display = window_ != nullptr ? SDL_GetDisplayForWindow(window_) : 0;
            const SDL_DisplayMode* mode = display != 0 ? SDL_GetCurrentDisplayMode(display) : nullptr;
            if (mode != nullptr && mode->refresh_rate > 0)
                frameRateHighest_ = std::max(kFrameRateLowest, static_cast<int>(std::lround(mode->refresh_rate)));
        }
        const float sliderW = 220, valueW = 84;
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Frame rate limit", colour::kInk);
        const char* frameRateLine = frameRate_ == 0 ? "A frame for every refresh of the monitor"
                                                    : "The most frames a second the game draws";
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, frameRateLine, row.w - 12 - sliderW - valueW - 24, false), colour::kInkSoft);
        // The slider's right end, the monitor's refresh rate, is Monitor (0).
        const int before = frameRate_ == 0 ? frameRateHighest_ : std::min(frameRate_, frameRateHighest_);
        int position = before;
        frameRateRect_ = {row.Right() - 12 - sliderW, row.CentreY() - 18, sliderW, 36};
        const bool kept = ui_.Slider("frame-rate", frameRateRect_, position, kFrameRateLowest, frameRateHighest_);
        if (position != before) frameRate_ = position >= frameRateHighest_ ? 0 : position;
        const std::string shown = frameRate_ == 0 ? "Monitor" : std::to_string(frameRate_) + " fps";
        text_.Draw(style::kButton, frameRateRect_.x - 12 - text_.Width(style::kButton, shown),
                   row.CentreY() - text_.LineHeight(style::kButton) * 0.5f, shown, colour::kInk);
        if (kept) {
            std::string err;
            if (!backend_.SaveSetting(kFrameRateKey, std::to_string(frameRate_), err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }

    text_.Draw(style::kBodyBold, in.x, y, "Launcher", colour::kInk);
    y += text_.LineHeight(style::kBodyBold) + 4;
    {   // on by default, unlike the others: updater.h's kCheckUpdatesKey says why
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Check for updates", colour::kInk);
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall,
                             updater_ != nullptr && updater_->NoTool()
                                 ? "Not possible on this computer yet: install curl or wget, then open the launcher again"
                                 : "At each start, asks GitHub for a new version and the online server's address",
                             row.w - 12 - 56 - 24, false),
                   colour::kInkSoft);
        checkUpdatesRect_ = {row.Right() - 12 - 56, row.CentreY() - 16, 56, 32};
        if (ui_.Toggle("check-updates", checkUpdatesRect_, checkUpdates_)) {
            std::string err;
            if (!backend_.SaveSetting(kCheckUpdatesKey, checkUpdates_ ? "1" : "0", err))
                settingsMessage_ = "Cannot keep the setting: " + err;
            if (updater_ != nullptr) updater_->SetEnabled(checkUpdates_);
        }
        y += rowH;
    }
    {   // empty by default: the automatic server, the one tpw-port's online.txt names (updater.h ChooseOnlineServer)
        Rect row{in.x, y, in.w, rowH - 6};
        canvas_.FillRound(row, 10, colour::kCream);
        const float fieldW = std::min(260.0f, row.w * 0.45f);
        onlineServerRect_ = {row.Right() - 6 - fieldW, row.y + 4, fieldW, row.h - 8};
        float ty = row.y + (row.h - text_.LineHeight(style::kBodyBold) - text_.LineHeight(style::kSmall)) * 0.5f;
        text_.Draw(style::kBodyBold, row.x + 12, ty, "Online server", colour::kInk);
        std::string why;
        const bool bad = !onlineServer_.empty() && !net::ValidHost(onlineServer_, &why);
        const std::string line = bad ? "Not used: " + why : "Empty for automatic, or a server's address";
        text_.Draw(style::kSmall, row.x + 12, ty + text_.LineHeight(style::kBodyBold),
                   text_.Fit(style::kSmall, line, onlineServerRect_.x - row.x - 12 - 12, false),
                   bad ? colour::kRed : colour::kInkSoft);
        onlineServerHint_ = AutomaticOnlineServer(backend_);
        if (ui_.TextField("online-server", onlineServerRect_, onlineServer_, kOnlineServerMax,
                          "Automatic: " + onlineServerHint_, onlineServerEditing_)) {
            std::string err;
            if (!backend_.SaveSetting(kOnlineServerKey, onlineServer_, err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        y += rowH;
    }
    y += 4;
    // The body as drawn, with the two lines bodyH keeps for the message below (SettingsBodyDrawn).
    settingsBodyCounted_ = bodyH;
    settingsBodyDrawn_ = y + offset - bodyTop + 2 * text_.LineHeight(style::kSmallBold);
    if (verify_.valid() && verifyIndex_ >= 0) {
        std::string msg = std::string("Checking every file of the ") + EditionTitle(kEditions[verifyIndex_]) + " again";
        text_.Draw(style::kSmallBold, in.x, y, msg, colour::kInk);
        ui_.ProgressBar({in.x + text_.Width(style::kSmallBold, msg) + 14, y, 160, 18}, -1);
    } else if (!settingsMessage_.empty()) {
        text_.DrawWrapped(style::kSmallBold, in.x, y, in.w, settingsMessage_, colour::kInk);
    }
    if (settingsScrolls_) {
        ui_.Unclip();
        ui_.ScrollBar(bar, shown, bodyH, offset, colour::kYellowSoft);
    }

    if (listOpen >= 0 && languageOpen_ == listOpen) {
        ui_.SetInteractive(interactive);
        const std::vector<LanguageChoice> choices = LanguageChoicesFor(listOpen);
        std::vector<std::string> shownNames;
        for (const LanguageChoice& c : choices) shownNames.push_back(c.shown);
        int choice = LanguageChoiceIndex(choices, language_[listOpen]);
        bool close = false;
        if (ui_.DropList(std::string("language-list-") + assets::EditionName(kEditions[listOpen]), languageRects_[listOpen],
                         w.Inset(8), shownNames, choice, close, &languageRows_)) {
            // The own language is kept by its name too: the key says what the player chose.
            language_[listOpen] = choices[static_cast<size_t>(choice)].name;
            std::string err;
            if (!backend_.SaveSetting(LanguageKey(kEditions[listOpen]), language_[listOpen], err))
                settingsMessage_ = "Cannot keep the setting: " + err;
        }
        if (close) languageOpen_ = -1;
    } else {
        languageRows_.clear();
    }
    if (gameShown_ && playerListOpen && gamePlayerOpen_) {
        ui_.SetInteractive(interactive);
        DrawGamePlayerList(w);
    } else {
        gamePlayerRows_.clear();
    }
}

// The editions of a mod's row, as the player reads them: "For the US edition and the European edition", and those it
// is not for.
static std::string ModEditionsLine(const ModRow& mod) {
    std::vector<std::string> on, off;
    for (int i = 0; i < 3; ++i) (mod.editions[i] ? on : off).push_back(std::string("the ") + EditionTitle(kEditions[i]));
    auto join = [](const std::vector<std::string>& names, const char* last) {
        std::string s;
        for (size_t i = 0; i < names.size(); ++i) s += (i == 0 ? "" : i + 1 == names.size() ? last : ", ") + names[i];
        return s;
    };
    std::string line = "For " + join(on, " and ");
    if (!off.empty()) line += ". Not for " + join(off, " or ");
    return line;
}

// What an opened row says of saved games.
static const char* ModSavesLine(ModSaves saves) {
    switch (saves) {
        case ModSaves::kNone: return "Saved games: unchanged";
        case ModSaves::kValues: return "Saved games: a park saved with it on opens and plays with it off; some values in it differ";
        case ModSaves::kNeedsMod: return "Saved games: a park that uses anything from it opens only while it is on";
        case ModSaves::kPermanent: return "Saved games: what it changes in a park cannot be undone";
    }
    return "";
}

void LauncherUi::DrawMods(const Rect& w) {
    canvas_.FillRound(w, 0, colour::kDim);
    float pw = std::min(w.w - 2 * metric::kMargin, 640.0f);
    float titleH = text_.LineHeight(style::kHeadline) + 12;
    // The mods in their groups (ModCategories), each group under its heading. A row shows the mod's name, who made it
    // ("By X", the maintainer, 2026-12-31) and one short line beside its switch, and why the switch is off when it is; a click on
    // it opens the rest (the maintainer, 2026-11-18): the whole text, the version and author, the editions, saved games and
    // conflicts, wrapped onto as many lines as they need, never cut (the maintainer, 2026-11-16).
    const float inW = pw - 40, indent = 36, switchW = 56;
    const float lineW = inW - indent - 12 - switchW - 12, detailW = inW - indent - 16;
    const float small = text_.LineHeight(style::kSmall), smallBold = text_.LineHeight(style::kSmallBold);
    const float headH = 10 + text_.LineHeight(style::kBodyBold) + small + 10;
    const float headingH = text_.LineHeight(style::kHeading) + 8, groupGap = 10;
    std::vector<size_t> order;
    std::vector<bool> firstOfGroup;
    for (const std::string& category : ModCategories())
        for (size_t i = 0; i < mods_.size(); ++i)
            if (ModCategory(i) == category) {
                firstOfGroup.push_back(order.empty() || ModCategory(order.back()) != category);
                order.push_back(i);
            }
    std::vector<std::vector<std::string>> texts(mods_.size()), whys(mods_.size());
    std::vector<std::string> asks;   // the open question's lines, under its row's two
    const float askButtonH = 32;
    std::vector<std::vector<std::pair<std::string, bool>>> facts(mods_.size());   // a line, and whether it is in red
    std::vector<float> rowHs(mods_.size()), openHs(mods_.size());
    for (size_t i = 0; i < mods_.size(); ++i) {
        const ModRow& mod = mods_[i];
        std::string why;
        if (modOn_[i] || ModAllowed(i, why)) why.clear();
        if (!why.empty()) whys[i] = text_.Wrap(style::kSmallBold, why, lineW);
        openHs[i] = headH + (whys[i].empty() ? 0.0f : 2 + static_cast<float>(whys[i].size()) * smallBold);
        rowHs[i] = openHs[i];
        if (modAsked_ == static_cast<int>(i)) {
            asks = text_.Wrap(style::kSmallBold, ModQuestion(i, !modOn_[i]), detailW);
            rowHs[i] += static_cast<float>(asks.size()) * smallBold + 8 + askButtonH + 12;
        }
        if (!ModExpanded(i)) continue;
        // Open: the text, then the facts in the softer ink (saved games in red where parks will need the mod
        // or stay changed).
        texts[i] = text_.Wrap(style::kSmall, mod.text, detailW);
        std::string conflict = "Conflicts: none";
        if (!mod.conflicts.empty()) {
            conflict = "Cannot be on with ";
            for (size_t c = 0; c < mod.conflicts.size(); ++c) {
                std::string name = mod.conflicts[c];
                for (const ModRow& other : mods_)
                    if (other.id == name) name = other.name;
                conflict += (c == 0 ? "" : ", ") + name;
            }
        }
        const std::pair<std::string, bool> lines[] = {
            {"Version " + mod.version + ", by " + mod.author, false},
            {ModEditionsLine(mod), false},
            {ModSavesLine(mod.saves), mod.saves == ModSaves::kNeedsMod || mod.saves == ModSaves::kPermanent},
            {conflict, false}};
        for (const auto& [fact, red] : lines)
            for (const std::string& line : text_.Wrap(red ? style::kSmallBold : style::kSmall, fact, detailW))
                facts[i].push_back({line, red});
        rowHs[i] += static_cast<float>(texts[i].size() + facts[i].size()) * small + 6 + 10;
    }
    float bodyH = 0;
    for (size_t k = 0; k < order.size(); ++k)
        bodyH += (firstOfGroup[k] ? (k == 0 ? 0.0f : groupGap) + headingH : 0.0f) + rowHs[order[k]] + 6;
    if (mods_.empty()) bodyH += 50;
    bodyH += 4 + small + (modsMessage_.empty() ? 0.0f : 4 + smallBold);
    float ph = std::min(w.h - 2 * metric::kMargin, titleH + bodyH + 40);
    Rect panel{w.CentreX() - pw * 0.5f, w.CentreY() - ph * 0.5f, pw, ph};
    modsBoxRect_ = panel;
    ui_.Panel(panel, colour::kPaper, colour::kCream);
    Rect in = panel.Inset(20);
    float y = in.y;
    text_.Draw(style::kHeadline, in.x, y, "Mods", colour::kInk);
    float cw = ui_.ButtonWidth("Close");
    if (ui_.Button("mods-close", {in.Right() - cw, y, cw, 36}, "Close", ButtonKind::Quiet)) modsOpen_ = false;
    y += titleH;

    // Scrolls as Settings does, in a window too short for the list.
    const float bodyTop = y, shown = in.Bottom() - bodyTop;
    modsScrolls_ = ph < titleH + bodyH + 40;
    const float maxOffset = modsScrolls_ ? std::max(0.0f, bodyH - shown) : 0.0f;
    const float barW = 6, barMargin = panel.Right() - metric::kOutline - in.Right();
    const Rect bar{in.Right() + std::round((barMargin - barW) * 0.5f), bodyTop, barW, shown};
    float offset = 0;
    if (modsScrolls_) {
        offset = ui_.Scroll("mods", panel, 50, maxOffset, bar, shown);
        ui_.Clip({panel.x + metric::kOutline, bodyTop, panel.w - 2 * metric::kOutline,
                  panel.Bottom() - metric::kOutline - bodyTop});
        y -= offset;
    }
    const bool busy = backend_.Running();

    modSwitchRects_.assign(mods_.size(), Rect{});
    modRowRects_.assign(mods_.size(), Rect{});
    modOpenRects_.assign(mods_.size(), Rect{});
    modCreditRects_.assign(mods_.size(), Rect{});
    for (std::vector<std::string>& lines : modFactsShown_) lines.assign(mods_.size(), "");
    modHeadings_.clear();
    modHeadingRects_.clear();
    if (mods_.empty()) {
        Rect row{in.x, y, in.w, 44};
        canvas_.FillRound(row, 10, colour::kYellowSoft.WithAlpha(120));
        text_.Draw(style::kBodyBold, row.x + 12, row.CentreY() - text_.LineHeight(style::kBodyBold) * 0.5f,
                   "This build has no mods.", colour::kInk);
        y += 50;
    }
    std::string toggled;   // the id of a row opened or closed this frame
    int answered = -1;     // the open question's answer this frame: 1 yes, 0 no
    int ask = modAsked_;   // the row whose question the next frame shows
    size_t shade = 0;
    for (size_t k = 0; k < order.size(); ++k) {
        const size_t i = order[k];
        const ModRow& mod = mods_[i];
        if (firstOfGroup[k]) {
            if (k > 0) y += groupGap;
            modHeadings_.push_back(ModCategory(i));
            modHeadingRects_.push_back({in.x, y, text_.Width(style::kHeading, ModCategory(i)),
                                        text_.LineHeight(style::kHeading)});
            text_.Draw(style::kHeading, in.x, y, ModCategory(i), colour::kInk);
            y += headingH;
            shade = 0;
        }
        Rect row{in.x, y, in.w, rowHs[i]};
        modRowRects_[i] = row;
        canvas_.FillRound(row, 10, shade++ % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
        const bool expanded = ModExpanded(i);
        modOpenRects_[i] = {row.x, row.y, row.w - 12 - switchW - 6, openHs[i]};
        if (ui_.Disclosure("mod-open-" + mod.id, modOpenRects_[i], row.x + indent * 0.5f + 2, row.y + headH * 0.5f, 10,
                           expanded))
            toggled = mod.id;
        float ty = row.y + 10;
        // The name gives way to the credit where both do not fit: a mod's maker is always named.
        const std::string credit = text_.Fit(style::kSmall, ModCredit(i), lineW * 0.5f, false);
        const float creditW = text_.Width(style::kSmall, credit), creditGap = 8;
        const std::string name = text_.Fit(style::kBodyBold, mod.name, lineW - creditGap - creditW, false);
        text_.Draw(style::kBodyBold, row.x + indent, ty, name, colour::kInk);
        modCreditRects_[i] = {row.x + indent + text_.Width(style::kBodyBold, name) + creditGap,
                              ty + text_.Ascent(style::kBodyBold) - text_.Ascent(style::kSmall), creditW, small};
        text_.Draw(style::kSmall, modCreditRects_[i].x, modCreditRects_[i].y, credit, colour::kInkSoft);
        ty += text_.LineHeight(style::kBodyBold);
        text_.Draw(style::kSmall, row.x + indent, ty, text_.Fit(style::kSmall, ModSummary(i), lineW, false),
                   colour::kInkSoft);
        ty += small + (whys[i].empty() ? 0.0f : 2);
        for (const std::string& line : whys[i]) {
            text_.Draw(style::kSmallBold, row.x + indent, ty, line, colour::kRed);
            ty += smallBold;
        }
        ty += 10;
        const bool asked = modAsked_ == static_cast<int>(i);
        if (asked) {
            for (const std::string& line : asks) {
                text_.Draw(style::kSmallBold, row.x + indent, ty, line, colour::kRed);
                ty += smallBold;
            }
            ty += 8;
            const bool turnOn = !modOn_[i];
            const char* yes = turnOn ? "Yes, turn on" : "Yes, turn off";
            const char* no = turnOn ? "Keep off" : "Keep on";
            modAskYesRect_ = {row.x + indent, ty, ui_.ButtonWidth(yes), askButtonH};
            modAskNoRect_ = {modAskYesRect_.Right() + 8, ty, ui_.ButtonWidth(no), askButtonH};
            if (ui_.Button("mod-ask-yes-" + mod.id, modAskYesRect_, yes, ButtonKind::Danger, !busy)) answered = 1;
            if (ui_.Button("mod-ask-no-" + mod.id, modAskNoRect_, no, ButtonKind::Quiet)) answered = 0;
            ty += askButtonH + 12;
            const float below = ty - (bodyTop + shown);
            if (modAskReveal_ && below > 0) ui_.ScrollBy("mods", below);
            modAskReveal_ = false;
        }
        for (const std::string& line : texts[i]) {
            text_.Draw(style::kSmall, row.x + indent, ty, line, colour::kInk);
            ty += small;
        }
        if (expanded) ty += 6;
        for (const auto& [line, red] : facts[i]) {
            text_.Draw(red ? style::kSmallBold : style::kSmall, row.x + indent, ty, line,
                       red ? colour::kRed : colour::kInkSoft);
            ty += small;
            for (int only = 0; only <= (red ? 1 : 0); ++only)
                modFactsShown_[only][i] += (modFactsShown_[only][i].empty() ? "" : " ") + line;
        }

        // A mod that is on can always be switched off; one that is off, only where it can be on.
        bool on = modOn_[i];
        modSwitchRects_[i] = {row.Right() - 12 - switchW, row.y + headH * 0.5f - 16, switchW, 32};
        if (ui_.Toggle("mod-" + mod.id, modSwitchRects_[i], on, !busy && (on || whys[i].empty()))) {
            // One that parks need, or that changes them for good, asks first and moves on yes; the switch pressed again
            // while its question is open closes it.
            if (ask == static_cast<int>(i)) {
                ask = -1;
            } else if (!ModQuestion(i, on).empty()) {
                ask = static_cast<int>(i);
                modAskReveal_ = true;
            } else {
                SwitchMod(i, on);
                ask = -1;
            }
        }
        y += rowHs[i] + 6;
    }
    if (answered >= 0) {
        if (answered == 1) SwitchMod(static_cast<size_t>(modAsked_), !modOn_[static_cast<size_t>(modAsked_)]);
        ask = -1;
    }
    modAsked_ = ask;
    if (!toggled.empty()) {
        auto at = std::find(modsExpanded_.begin(), modsExpanded_.end(), toggled);
        if (at == modsExpanded_.end())
            modsExpanded_.push_back(toggled);
        else
            modsExpanded_.erase(at);
    }
    y += 4;
    text_.Draw(style::kSmall, in.x, y,
               text_.Fit(style::kSmall, "Mods change how the game plays. Off is the original.", in.w, false),
               colour::kInkSoft);
    y += small;
    if (!modsMessage_.empty()) text_.DrawWrapped(style::kSmallBold, in.x, y + 4, in.w, modsMessage_, colour::kInk);
    if (modsScrolls_) {
        ui_.Unclip();
        ui_.ScrollBar(bar, shown, bodyH, offset, colour::kYellowSoft);
    }
}

// The About / Game Data box (the header's third button; the maintainer, 2026-11-16: the About and Game data boxes as one): the
// launcher's name and version, what it is and that it is not EA's in two short lines, the logs (Show logs, Export logs)
// and Licenses, then the six things the player's discs unlock (DrawGameData), with how to add more and Open Settings at
// the bottom. In a window too short for it all only the Game data rows scroll: the logs and the footer stay in reach. A
// drop on it is checked as anywhere (OfferPaths), and the box opens again after.
void LauncherUi::DrawAbout(const Rect& w) {
    const float kRowH = 32;   // the logs row
    const float kFooterH = 34;
    canvas_.FillRound(w, 0, colour::kDim);
    const float pw = std::min(w.w - 2 * metric::kMargin, kAboutWidth), inW = pw - 40;
    const float titleH = text_.LineHeight(style::kHeadline) + 8;
    const float small = text_.LineHeight(style::kSmall), smallBold = text_.LineHeight(style::kSmallBold);
    const float linesH = small * text_.Wrap(style::kSmall, kTagline, inW).size() +
                         smallBold * text_.Wrap(style::kSmallBold, kDisclaimer, inW).size() + 12;
    const float logsH = kRowH + 14 + (!logsFolder_.empty() && exported_.ok ? kRowH + 10 : 0.0f);
    const float headingH = text_.LineHeight(style::kHeading) + 6;
    float rowsH = 0;
    for (const GameDataRow& r : GameData()) rowsH += LayOutGameDataRow(text_, r, inW).height + 6;
    const float contentH = titleH + linesH + logsH + headingH + rowsH + 4 + kFooterH;
    const float ph = std::min(w.h - 2 * metric::kMargin, contentH + 40);
    Rect panel{std::round(w.CentreX() - pw * 0.5f), std::round(w.CentreY() - ph * 0.5f), pw, ph};
    aboutBoxRect_ = panel;
    ui_.Panel(panel, colour::kPaper, colour::kCream);
    Rect in = panel.Inset(20);
    float y = in.y;
    // The version in the title, as --version and the log file's first line give it.
    std::string title = std::string("About ") + kProductNameWithVersion;
    float cw = ui_.ButtonWidth("Close");
    text_.Draw(style::kHeadline, in.x, y, text_.Fit(style::kHeadline, title, in.w - cw - 12, false), colour::kInk);
    if (ui_.Button("about-close", {in.Right() - cw, y, cw, 36}, "Close", ButtonKind::Quiet)) ShowAbout(false);
    y += titleH;
    y += text_.DrawWrapped(style::kSmall, in.x, y, in.w, kTagline, colour::kInkSoft);
    y += text_.DrawWrapped(style::kSmallBold, in.x, y, in.w, kDisclaimer, colour::kInk) + 12;

    // The logs row: the log file (platform/log_file.h, logs/launcher.log), and at its right end the libraries' licenses.
    const float lw = ui_.ButtonWidth("Licenses");
    licensesButtonRect_ = {in.Right() - lw, y, lw, kRowH};
    if (ui_.Button("about-licenses", licensesButtonRect_, "Licenses", ButtonKind::Quiet)) ShowLicenses(true);
    if (!logsFolder_.empty()) {
        const char* label = "Show logs";
        float sw = ui_.ButtonWidth(label);
        showLogsRect_ = {in.x, y, sw, kRowH};
        // The log file selected in the file manager when it can; else its folder.
        if (ui_.Button("about-logs", showLogsRect_, label, ButtonKind::Quiet) &&
            !(showLogs_ != nullptr && showLogs_(logsFolder_)) && !SDL_OpenURL(FileUrl(logsFolder_).c_str()))
            ShowNotice(std::string("Could not open the logs folder: ") + SDL_GetError(), true);
        float tx = in.x + sw + 12;
        if (exportLogs_ != nullptr) {
            // Export logs: the log file's recent runs as one file in the Downloads folder, to attach to a bug report without
            // a hunt for hidden folders.
            const char* exportLabel = "Export logs";
            float ew = ui_.ButtonWidth(exportLabel);
            exportLogsRect_ = {tx, y, ew, kRowH};
            if (ui_.Button("about-export-logs", exportLogsRect_, exportLabel, ButtonKind::Quiet)) {
                exported_ = exportLogs_(logsFolder_);
                ShowNotice(exported_.message, !exported_.ok);
                if (!exported_.ok) exported_ = LogsExport{};
            }
            tx += ew + 12;
        }
        text_.Draw(style::kSmall, tx, y + (kRowH - small) * 0.5f,
                   text_.Fit(style::kSmall,
                             exportLogs_ != nullptr ? "Attach the exported file to a bug report."
                                                    : "One file holds the logs of the recent runs.",
                             licensesButtonRect_.x - 12 - tx, false),
                   colour::kInkSoft);
        if (exported_.ok) {   // where the copy went, and a button to show that folder
            y += kRowH + 10;
            const char* openLabel = "Open Downloads";
            float ow = ui_.ButtonWidth(openLabel);
            openDownloadsRect_ = {in.x, y, ow, kRowH};
            if (ui_.Button("about-open-downloads", openDownloadsRect_, openLabel, ButtonKind::Quiet) &&
                !SDL_OpenURL(FileUrl(exported_.folder).c_str()))
                ShowNotice(std::string("Could not open the Downloads folder: ") + SDL_GetError(), true);
            float sx = in.x + ow + 12;
            text_.Draw(style::kSmallBold, sx, y + (kRowH - smallBold) * 0.5f,
                       text_.Fit(style::kSmallBold, exported_.message, in.Right() - sx, false), colour::kInk);
        }
    }
    y += kRowH + 14;

    // The Game data part, under a heading and a rule.
    canvas_.FillRound({in.x, y - 7, in.w, 2}, 1, colour::kInk.WithAlpha(40));
    text_.Draw(style::kHeading, in.x, y, "Game Data", colour::kInk);
    y += headingH;
    const bool scrolls = ph < contentH + 40;
    DrawGameData(panel, in, y, scrolls ? in.Bottom() - kFooterH : y + rowsH + 4);
}

// The About / Game Data box's Game data part: the six things the player's discs unlock, each locked or unlocked with
// one line, from the editions' statuses (every frame) and the data folder's languages (read when the box opens and after
// an import), from `top`, scrolled when they do not fit above `footerTop`; then how to add more, and Settings, where an
// edition is removed or checked again.
void LauncherUi::DrawGameData(const Rect& panel, const Rect& in, float top, float footerTop) {
    const std::vector<GameDataRow> rows = GameData();
    const float bold = text_.LineHeight(style::kBodyBold), small = text_.LineHeight(style::kSmall);
    const float buttonH = 34;
    std::vector<GameDataRowLayout> layouts;
    float rowsH = 0;
    for (const GameDataRow& r : rows) {
        layouts.push_back(LayOutGameDataRow(text_, r, in.w));
        rowsH += layouts.back().height + 6;
    }
    const float shown = footerTop - 4 - top;
    const bool scrolls = rowsH > shown + 0.5f;
    const float barW = 6, barMargin = panel.Right() - metric::kOutline - in.Right();
    const Rect bar{in.Right() + std::round((barMargin - barW) * 0.5f), top, barW, shown};
    float y = top, offset = 0;
    if (scrolls) {
        offset = ui_.Scroll("gamedata", panel, 50, std::max(0.0f, rowsH - shown), bar, shown);
        ui_.Clip({panel.x + metric::kOutline, top, panel.w - 2 * metric::kOutline, shown});
        y -= offset;
    }

    // Each row: the badge (a check, the share there, or a lock), the name and what it is, the line, and the state's word.
    const float badgeR = kGameDataBadgeR;
    for (size_t i = 0; i < rows.size(); ++i) {
        const GameDataRow& r = rows[i];
        const GameDataRowLayout& l = layouts[i];
        Rect row{in.x, y, in.w, l.height};
        canvas_.FillRound(row, 10, i % 2 ? colour::kCream : colour::kYellowSoft.WithAlpha(120));
        const Badge badge = r.unlocked ? Badge::Check : r.fraction > 0 ? Badge::Partial : Badge::Lock;
        ui_.DrawBadge(badge, row.x + 12 + badgeR, row.CentreY(), badgeR, r.unlocked ? 1.0f : r.fraction);
        const float tx = row.x + 12 + 2 * badgeR + 12;
        float ty = row.y + 10;
        const float nameW = text_.Draw(style::kBodyBold, tx, ty, text_.Fit(style::kBodyBold, r.name, l.textW, false),
                                       colour::kInk);
        if (l.tagBelow) {
            ty += bold;
            text_.Draw(style::kSmall, tx, ty, text_.Fit(style::kSmall, r.tag, l.textW, false), colour::kInkSoft);
            ty += small + 3;
        } else {
            text_.Draw(style::kSmall, tx + nameW + 10,
                       ty + text_.Ascent(style::kBodyBold) - text_.Ascent(style::kSmall), r.tag, colour::kInkSoft);
            ty += bold + 3;
        }
        for (const std::string& line : l.lines) {
            text_.Draw(style::kSmall, tx, ty, line, colour::kInk);
            ty += small;
        }
        const char* word = r.unlocked ? "Unlocked" : "Locked";
        text_.Draw(style::kBodyBold, row.Right() - 12 - text_.Width(style::kBodyBold, word),
                   row.CentreY() - bold * 0.5f, word, r.unlocked ? colour::kLimeDeep : colour::kInkSoft);
        y += l.height + 6;
    }
    if (scrolls) {
        ui_.Unclip();
        ui_.ScrollBar(bar, shown, rowsH, offset, colour::kYellowSoft);
    }

    y = footerTop;
    const float sw = ui_.ButtonWidth("Open Settings");
    text_.Draw(style::kSmall, in.x, y + (buttonH - small) * 0.5f,
               text_.Fit(style::kSmall, "Drop a disc, image, zip or folder on this window to add it.",
                         in.w - sw - 16, false),
               colour::kInkSoft);
    gameDataSettingsRect_ = {in.Right() - sw, y, sw, buttonH};
    if (ui_.Button("gamedata-settings", gameDataSettingsRect_, "Open Settings", ButtonKind::Quiet)) {
        ShowAbout(false);
        ShowSettings(true);
    }
}

// The Licenses box, over the About / Game Data box: the port's own license first (PortLicense), then each library the
// launcher and the game are built with (versions.h), its version and license, and the notice its license asks to go with
// the program (the license's own text, compiled in), scrolled. The text is wrapped once a width, and only the lines in view are drawn.
void LauncherUi::DrawLicenses(const Rect& w) {
    canvas_.FillRound(w, 0, colour::kDim);
    const float pw = std::min(w.w - 2 * metric::kMargin, kAboutWidth), ph = w.h - 2 * metric::kMargin;
    Rect panel{std::round(w.CentreX() - pw * 0.5f), metric::kMargin, pw, ph};
    licensesBoxRect_ = panel;
    ui_.Panel(panel, colour::kPaper, colour::kCream);
    Rect in = panel.Inset(20);
    float y = in.y;
    text_.Draw(style::kHeadline, in.x, y, "Licenses", colour::kInk);
    float cw = ui_.ButtonWidth("Close");
    if (ui_.Button("licenses-close", {in.Right() - cw, y, cw, 36}, "Close", ButtonKind::Quiet)) licensesOpen_ = false;
    y += text_.LineHeight(style::kHeadline) + 8;
    y += text_.DrawWrapped(style::kSmall, in.x, y, in.w,
                           "The port's own license, then the libraries and fonts the launcher and the game are built "
                           "with, whose licenses ask for these notices to go with every copy.",
                           colour::kInkSoft) +
         10;

    const float textW = in.w - 12;   // room for the bar
    if (licenseLines_.empty() || licenseWidth_ != textW) {
        licenseLines_.clear();
        licenseHeads_.clear();
        std::vector<MadeWith> rows = MadeWithRows(text_);
        rows.insert(rows.begin(), PortLicense());
        for (const MadeWith& m : rows) {
            for (const std::string& line : text_.Wrap(style::kSmallBold, m.name + " " + m.version + ": " + m.license, textW)) {
                licenseLines_.push_back(line);
                licenseHeads_.push_back(true);
            }
            for (const std::string& line : text_.Wrap(style::kSmall, m.notice, textW)) {
                licenseLines_.push_back(line);
                licenseHeads_.push_back(false);
            }
            licenseLines_.emplace_back();
            licenseHeads_.push_back(false);
        }
        licenseWidth_ = textW;
    }
    const float lh = std::max(text_.LineHeight(style::kSmall), text_.LineHeight(style::kSmallBold));
    const float total = licenseLines_.size() * lh, shown = in.Bottom() - y;
    const float barW = 6, barMargin = panel.Right() - metric::kOutline - in.Right();
    const Rect bar{in.Right() + std::round((barMargin - barW) * 0.5f), y, barW, shown};
    const float offset = ui_.Scroll("licenses", panel, 50, std::max(0.0f, total - shown), bar, shown);
    ui_.Clip({panel.x + metric::kOutline, y, panel.w - 2 * metric::kOutline, shown});
    const size_t first = static_cast<size_t>(std::max(0.0f, std::floor(offset / lh)));
    for (size_t i = first; i < licenseLines_.size(); ++i) {
        const float ly = y - offset + i * lh;
        if (ly > in.Bottom()) break;
        const bool head = licenseHeads_[i];
        text_.Draw(head ? style::kSmallBold : style::kSmall, in.x, ly, licenseLines_[i],
                   head ? colour::kInk : colour::kInkSoft);
    }
    ui_.Unclip();
    ui_.ScrollBar(bar, shown, total, offset, colour::kYellowSoft);
}

// The Customized settings box (tpw-port #94): the edition's .sam settings files the player changed after its disc was
// checked. The game reads them as they are, any value its parser takes, and Play works as normal; the box says which
// they are, warns of a line the game's parser stops at (assets/sam_check.h), and Restore original puts back the copy the
// launcher kept of the disc's file when it checked it (assets/<edition>/originals in the data folder).
void LauncherUi::DrawEdited(const Rect& w) {
    restoreRects_.clear();
    canvas_.FillRound(w, 0, colour::kDim);
    const int index = editedOpen_;
    const char* about = "These settings files were changed after the disc was checked. The game reads them as they "
                        "are, so Play works as normal. Restore original puts back the file from the disc.";
    const char* restoreLabel = "Restore original";
    const float rowButtonH = 32, rw = ui_.ButtonWidth(restoreLabel);
    float pw = std::min(w.w - 2 * metric::kMargin, 640.0f), inW = pw - 40, textW = inW - rw - 16;
    const float boldH = text_.LineHeight(style::kSmallBold), smallH = text_.LineHeight(style::kSmall);
    // Each row: the file, then what the check found, beside its Restore original button.
    std::vector<std::vector<std::string>> notes;
    std::vector<float> rowH;
    for (const assets::EditedFile& f : editedFiles_) {
        std::string note = f.unreadableLine > 0
                               ? "Line " + std::to_string(f.unreadableLine) +
                                     " can't be read; the game may crash or ignore later settings."
                               : f.repaired ? "Repaired: the lines the game could not read were put back from the "
                                              "original. The game reads all of it."
                                            : "The game reads all of it.";
        if (!f.original) note += " No copy of the original is kept yet: drag the disc in again to make one.";
        notes.push_back(text_.Wrap(style::kSmall, note, textW));
        rowH.push_back(std::max(rowButtonH, boldH + 2 + smallH * notes.back().size()) + 12);
    }
    std::vector<std::string> aboutLines = text_.Wrap(style::kBody, about, inW);
    float contentH = text_.LineHeight(style::kHeadline) + 10 + text_.LineHeight(style::kBody) * aboutLines.size() + 12;
    for (float h : rowH) contentH += h;
    if (editedFiles_.empty()) contentH += smallH;
    float ph = std::min(w.h - 2 * metric::kMargin, contentH + 44);
    Rect panel{w.CentreX() - pw * 0.5f, w.CentreY() - ph * 0.5f, pw, ph};
    ui_.Panel(panel, colour::kPaper, colour::kCream);
    Rect in = panel.Inset(20);
    float y = in.y;
    float cw = ui_.ButtonWidth("Close");
    const std::string title = std::string(kEditedLabel) + ": " + EditionTitle(kEditions[index]);
    text_.Draw(style::kHeadline, in.x, y, text_.Fit(style::kHeadline, title, in.w - cw - 12, false), colour::kInk);
    if (ui_.Button("edited-close", {in.Right() - cw, y, cw, 36}, "Close", ButtonKind::Quiet)) editedOpen_ = -1;
    y += text_.LineHeight(style::kHeadline) + 10;
    for (const std::string& line : aboutLines) {
        text_.Draw(style::kBody, in.x, y, line, colour::kInk);
        y += text_.LineHeight(style::kBody);
    }
    y += 12;
    if (editedFiles_.empty()) text_.Draw(style::kSmall, in.x, y, "No edited settings files are left.", colour::kInkSoft);

    // A restore changes the list: it is read again after the rows are drawn.
    int restore = -1;
    const bool canRestore = !backend_.Running() && !verify_.valid();
    for (size_t k = 0; k < editedFiles_.size(); ++k) {
        const assets::EditedFile& f = editedFiles_[k];
        if (y + rowH[k] > in.Bottom() + 12) {   // no room for the rest: say how many, the log names them all
            text_.Draw(style::kSmallBold, in.x, y,
                       "And " + std::to_string(editedFiles_.size() - k) + " more: the launcher's log names them all.",
                       colour::kInkSoft);
            break;
        }
        if (k % 2 == 0) canvas_.FillRound({in.x - 8, y - 2, in.w + 16, rowH[k] - 4}, 8, colour::kYellowSoft.WithAlpha(140));
        float ty = y + 4;
        text_.Draw(style::kSmallBold, in.x, ty, text_.Fit(style::kSmallBold, f.dest, textW, false), colour::kInk);
        ty += boldH + 2;
        const Rgba noteColour = f.unreadableLine > 0 ? Mix(colour::kRed, colour::kInk, 0.35f) : colour::kInkSoft;
        for (const std::string& line : notes[k]) {
            text_.Draw(style::kSmall, in.x, ty, line, noteColour);
            ty += smallH;
        }
        Rect button{in.Right() - rw, y + (rowH[k] - 12 - rowButtonH) * 0.5f, rw, rowButtonH};
        restoreRects_.push_back(button);
        if (ui_.Button("edited-restore-" + f.dest, button, restoreLabel, ButtonKind::Plain, f.original && canRestore))
            restore = static_cast<int>(k);
        y += rowH[k];
    }
    if (restore >= 0) {
        const std::string dest = editedFiles_[static_cast<size_t>(restore)].dest;
        const std::string name = dest.substr(dest.find_last_of('/') + 1);
        std::string err;
        if (backend_.RestoreOriginal(kEditions[index], dest, err))
            ShowNotice("Restored the original " + name, false);
        else
            ShowNotice("Could not restore " + name + ": " + err, true);
        editedFiles_ = backend_.EditedFiles(kEditions[index]);
        if (editedFiles_.empty()) editedOpen_ = -1;
    }
}

void LauncherUi::Frame(float dt, float width, float height, float scale) {
    PollDialogs();
    PollVerify();
    PollImport();
    RefreshStatus();
    if (updater_ != nullptr) {
        updater_->Poll();
        const std::string notice = updater_->TakeNotice();
        if (!notice.empty()) ShowNotice(notice, false);
    }
    if (noticeLeft_ > 0) noticeLeft_ = std::max(0.0f, noticeLeft_ - dt);

    canvas_.Begin(scale);
    Rect window{0, 0, width, height};
    ui_.Begin(dt, input_);
    input_.pressed = input_.released = false;
    input_.wheel = 0;
    input_.typed.clear();
    input_.erased = 0;
    input_.entered = false;
    const bool wasEditing = onlineServerEditing_;

    // A drop made in the About / Game Data box: the box opens again once the result is left for the home (not for Play).
    if (gameDataReturn_ && screen_ == Screen::Home && !backend_.Running()) {
        gameDataReturn_ = false;
        ShowGameData(true);
    } else if (gameDataReturn_ && (screen_ == Screen::Play || screen_ == Screen::Starting)) {
        gameDataReturn_ = false;
    }
    const bool languageOffer = !languageOffers_.empty();
    const bool heldPark = HeldParkOpen();
    bool overlay = aboutOpen_ || settingsOpen_ || modsOpen_ || editedOpen_ >= 0 || missingOpen_ >= 0 || languageOffer || heldPark;
    if (!settingsOpen_) languageOpen_ = -1;
    if (!settingsOpen_) gamePlayerOpen_ = false;
    if (settingsOpen_ && !settingsWereOpen_) {   // opened: the edition chosen to play and its last player, as they are now
        gameEdition_ = -1;
        gamePlayer_.clear();
    }
    if (settingsOpen_ && (!settingsWereOpen_ || gameSettingsStale_)) RefreshGameSettings();
    settingsWereOpen_ = settingsOpen_;
    gameSettingsStale_ = false;
    ui_.SetInteractive(!overlay && !dragging_);
    tilesShown_ = false;
    readyShown_ = false;
    showLogsRect_ = titleRect_ = titleVersionRect_ = headerButtonsRect_ = updateBannerRect_ = updateButtonRect_ = Rect{};
    updateBannerText_.clear();
    exportLogsRect_ = openDownloadsRect_ = modsButtonRect_ = modsOnRect_ = modsDiamondRect_ = Rect{};
    aboutButtonRect_ = settingsButtonRect_ = Rect{};
    if (!aboutOpen_) licensesOpen_ = false;
    for (Rect& r : editedBadge_) r = Rect{};
    for (Rect& r : missingButtons_) r = Rect{};
    for (Rect& r : stateLines_) r = Rect{};
    gapHint_ = -1;
    for (Rect& r : tilePlay_) r = Rect{};
    if (editedOpen_ < 0) restoreRects_.clear();
    if (!aboutOpen_) exported_ = LogsExport{};
    DrawBackdrop(window);
    // Stale content's notice stays until a drop converts it again, so the screens keep a band for it at the window's
    // bottom and lay out above it: it covers no button or tile, however many lines it wraps onto.
    const ModRow* stale = StaleContent();
    Rect screen = window;
    if (stale != nullptr) screen.h -= ui_.NoticeRect(window, ContentStaleNotice(stale->content)).h + metric::kMargin;
    switch (screen_) {
        case Screen::Home: DrawHome(screen); break;
        case Screen::Checking: DrawChecking(screen); break;
        case Screen::Result: DrawResult(screen); break;
        case Screen::Play: DrawPlay(screen); break;
        case Screen::Starting: DrawStarting(screen); break;
    }
    if (overlay && !languageOffer && !heldPark) {
        tilesShown_ = false;   // under the box
        readyShown_ = false;
        ui_.SetInteractive(!dragging_);
        if (settingsOpen_) DrawSettings(window);
        if (modsOpen_) DrawMods(window);
        if (aboutOpen_) {
            ui_.SetInteractive(!dragging_ && !licensesOpen_);   // under the Licenses box, while it is open
            DrawAbout(window);
            ui_.SetInteractive(!dragging_);
        }
        if (licensesOpen_) DrawLicenses(window);
        if (editedOpen_ >= 0) DrawEdited(window);
        if (missingOpen_ >= 0) DrawMissing(window);
    }
    if (gapHint_ >= 0 && missingOpen_ < 0) DrawGapHint(window);   // over the cards, under a language offer
    languageSwitchRect_ = languageNotNowRect_ = languageAskField_ = languageAskNameRect_ = Rect{};
    if (languageOffer) {
        ui_.SetInteractive(!dragging_);
        DrawLanguageOffer(window);
    }
    heldParkYesRect_ = heldParkNoRect_ = Rect{};
    heldParkTitle_.clear();
    heldParkLines_.clear();
    if (heldPark) {
        ui_.SetInteractive(!dragging_);
        DrawHeldPark(window);
    }
    dropOverlay_ = DrawDropOverlay(window);
    if (!settingsOpen_) onlineServerEditing_ = false;
    if (onlineServerEditing_ != wasEditing && window_ != nullptr) {   // the system sends typed text only while it is on
        if (onlineServerEditing_) SDL_StartTextInput(window_);
        else SDL_StopTextInput(window_);
    }
    // The stale content's notice is kept until a drop converts the content again (RefreshStatus reads the mods' rows
    // after one); while a box is open it is not shown over the box (the Game data box's row says so itself).
    noticeRect_ = Rect{};
    if (noticeLeft_ > 0 && !notice_.empty())
        noticeRect_ = ui_.Notice(window, notice_, noticeProblem_ ? Mix(colour::kRed, colour::kPaper, 0.55f)
                                                                 : colour::kYellowSoft);
    else if (stale != nullptr && !overlay)
        noticeRect_ = ui_.Notice(window, ContentStaleNotice(stale->content), colour::kYellowSoft);
    ui_.End();
    PollRelaunch(dt);   // last: what this frame's clicks started counts
}

}  // namespace tpw::ui
