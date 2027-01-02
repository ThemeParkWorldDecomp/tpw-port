#include <jni.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "asset_packs.h"
#include "importer.h"
#include "content_overlay.h"
#include "mods.h"
#include "log_export.h"
#include "net/net.h"
#include "ps1_refresh.h"
#include "ps2_convert.h"
#include "tpi_content.h"
#include "tpi_refresh.h"
#include "ui/held_park.h"
#include "ui/launcher_ui.h"
#include "ui/unofficial_language.h"
#include "ui/texts.h"
#include "ui/updater.h"

#ifdef TPW_PORT_FIX
#include "game_size_rules.h"
#endif

void InitAndroidSamTables();

namespace {
jobjectArray StringArray(JNIEnv* env, const std::vector<std::string>& strings);

auto FindOption(tpw::assets::LauncherIni& ini, const std::string& key) {
    return std::find_if(ini.extra.begin(), ini.extra.end(), [&](const auto& pair) { return pair.first == key; });
}

std::string Path(JNIEnv* env, jstring string) {
    const jchar* chars = env->GetStringChars(string, nullptr);
    if (chars == nullptr) return {};
    std::u16string path;
    const jsize length = env->GetStringLength(string);
    for (jsize i = 0; i < length; ++i) path.push_back(static_cast<char16_t>(chars[i]));
    env->ReleaseStringChars(string, chars);
    return std::filesystem::path(path).u8string();
}

// The mod's content, if it has any, is there: it can be turned on.
bool ModReady(const std::filesystem::path& root, const tpw::mods::Mod& mod) {
    const auto content = root / "assets" / mod.content;
    return mod.content.empty() || (mod.content == "ps1" && !tpw::FindContentRides(content).empty()) ||
           (mod.content == "tpi" && tpw::TpiContentReady(content)) ||
           (mod.content == "ps2" && tpw::assets::ReadPs2ConverterStamp(root) == tpw::assets::kPs2ConverterVersion);
}

// What a mod does to saved parks (mod.json's "saves"), which SetupActivity puts in words.
const char* SavesText(const tpw::mods::Mod& mod) {
    return mod.saves == tpw::mods::SaveLevel::kNone ? "none"
        : mod.saves == tpw::mods::SaveLevel::kValues ? "values"
        : mod.saves == tpw::mods::SaveLevel::kNeedsMod ? "needs-mod" : "permanent";
}
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeOptions(
    JNIEnv* env, jclass, jstring dataFolder, jboolean mods, jstring changedKey, jboolean enabled) {
    using namespace tpw;
    try {
        const auto root = std::filesystem::u8path(Path(env, dataFolder));
        const std::string key = Path(env, changedKey);
        if (env->ExceptionCheck()) return nullptr;
        assets::LauncherIni ini;
        std::string error;
        const auto iniPath = (root / "launcher.ini").u8string();
        if (!assets::LoadLauncherIni(iniPath, ini, error)) return nullptr;
        std::vector<std::string> rows;
        bool changed = false;
        auto row = [&](const std::string& id, const std::string& title, bool defaultOn, bool available,
                       const std::string& note, const std::string& refresh = "", const std::string& author = "",
                       const std::string& saves = "") {
            auto found = FindOption(ini, id);
            bool on = found == ini.extra.end() ? defaultOn : found->second == "1";
            if (id == key && available) {
                on = enabled;
                if (found == ini.extra.end()) ini.extra.emplace_back(id, on ? "1" : "0");
                else found->second = on ? "1" : "0";
                changed = true;
            }
            rows.insert(rows.end(), {id, title, on ? "1" : "0", available ? "1" : "0", note, refresh, author, saves});
        };
        if (mods) {
            for (const tpw::mods::Mod& mod : tpw::mods::Catalog()) {
                const auto content = root / "assets" / mod.content;
                const bool ready = ModReady(root, mod);
                const bool refresh = (mod.content == "ps1" && launcher::Ps1RidesStale(content, root)) ||
                    (mod.content == "tpi" && (launcher::TpiWorldsStale(content, root) ||
                        (!ready && !FindTpiWorlds(content).empty())));
                const std::string details = ready ? mod.text : mod.content;
                row(tpw::mods::Key(mod), mod.name, false, ready, details, refresh ? mod.content : "", mod.author, SavesText(mod));
            }
        } else if (key == ui::kGoldUsKey || key == ui::kGoldEurKey) {
            row(key, "", true, true, "");
        } else {
            row(ui::kSmoothZoomKey, "", false, true, "");
            row(ui::kFarZoomKey, "", false, true, "");
            row(ui::kPcSoundPicksKey, "", true, true, "");
            row(ui::kSoundPanKey, "", false, true, "");
            row(ui::kRideBadgesKey, "", true, true, "");
            row(ui::kWasdCameraKey, "", false, true, "");
            row(ui::kSeveralKeysKey, "", false, true, "");
#ifdef TPW_ANDROID_MOVIES
            row(ui::kSkipIntroKey, "", false, true, "");
#endif
        }
        if (!key.empty() && (!changed || !assets::SaveLauncherIni(iniPath, ini, error))) return nullptr;
        return StringArray(env, rows);
    } catch (...) {
        return nullptr;
    }
}

// The note of the last park the game did not open for a mod (ui/held_park.h). Operation 0 reads it: "on" (turning its mods on
// opens the park) or "tell", the number of Gold Edition rides, "1" for other rides, then three strings a mod: "off",
// "blocked" or "absent", its name, and its save level (off) or its content (blocked); no strings when there is nothing to
// say. 1 turns its mods on and ends the note, 2 ends it. Null when launcher.ini could not be read or written.
extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeHeldPark(
    JNIEnv* env, jclass, jstring dataFolder, jint operation) {
    using namespace tpw;
    try {
        const auto root = std::filesystem::u8path(Path(env, dataFolder));
        if (env->ExceptionCheck()) return nullptr;
        assets::LauncherIni ini;
        std::string error;
        const auto iniPath = (root / "launcher.ini").u8string();
        if (!assets::LoadLauncherIni(iniPath, ini, error)) return nullptr;
        const auto note = FindOption(ini, launcher::kHeldParkKey);
        if (note == ini.extra.end() || note->second.empty()) return StringArray(env, {});
        const launcher::HeldPark park = launcher::ReadHeldPark(note->second);
        const auto& catalog = tpw::mods::Catalog();
        const auto find = [&](const std::string& id) {
            return std::find_if(catalog.begin(), catalog.end(), [&](const tpw::mods::Mod& mod) { return mod.id == id; });
        };
        const launcher::HeldParkOffer offer = launcher::OfferFor(park, [&](const std::string& id) {
            const auto mod = find(id);
            if (mod == catalog.end()) return launcher::HeldMod::kNotHere;
            if (!ModReady(root, *mod)) return launcher::HeldMod::kCannotTurnOn;
            const auto kept = FindOption(ini, tpw::mods::Key(*mod));
            return kept != ini.extra.end() && kept->second == "1" ? launcher::HeldMod::kOn : launcher::HeldMod::kCanTurnOn;
        });
        if (operation != 0) {
            note->second.clear();
            if (operation == 1 && offer.kind == launcher::HeldParkOffer::Kind::kTurnOn) {
                for (const std::string& id : offer.off) {
                    const std::string key = tpw::mods::Key(*find(id));
                    const auto kept = FindOption(ini, key);
                    if (kept == ini.extra.end()) ini.extra.emplace_back(key, "1");
                    else kept->second = "1";
                }
            }
            if (!assets::SaveLauncherIni(iniPath, ini, error)) return nullptr;
            return StringArray(env, {});
        }
        if (offer.kind == launcher::HeldParkOffer::Kind::kNothing) return StringArray(env, {});
        std::vector<std::string> rows = {offer.kind == launcher::HeldParkOffer::Kind::kTurnOn ? "on" : "tell",
                                         std::to_string(park.goldRides), park.others ? "1" : "0"};
        for (const std::string& name : offer.absent) rows.insert(rows.end(), {"absent", name, ""});
        for (const std::string& id : offer.blocked) rows.insert(rows.end(), {"blocked", find(id)->name, find(id)->content});
        for (const std::string& id : offer.off) rows.insert(rows.end(), {"off", find(id)->name, SavesText(*find(id))});
        return StringArray(env, rows);
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeChoiceOptions(
    JNIEnv* env, jclass, jstring dataFolder, jboolean camera, jstring changedKey, jint selection, jint maxFrameRate) {
    using namespace tpw;
    try {
        const auto root = std::filesystem::u8path(Path(env, dataFolder));
        const std::string key = Path(env, changedKey);
        if (env->ExceptionCheck()) return nullptr;
        assets::LauncherIni ini;
        std::string error;
        const auto iniPath = (root / "launcher.ini").u8string();
        if (!assets::LoadLauncherIni(iniPath, ini, error)) return nullptr;

        auto value = [&](const std::string& id) {
            const auto found = FindOption(ini, id);
            return found == ini.extra.end() ? std::string() : found->second;
        };
        std::vector<std::string> rows;
        bool changed = false;
        auto row = [&](const std::string& id, const std::vector<std::string>& labels,
                       const std::vector<std::string>& values, std::string current) {
            if (id == key && selection >= 0 && static_cast<size_t>(selection) < values.size()) {
                const auto found = FindOption(ini, id);
                if (found == ini.extra.end()) ini.extra.emplace_back(id, values[selection]);
                else found->second = values[selection];
                current = labels[selection];
                changed = true;
            }
            std::string choices;
            for (const auto& label : labels) {
                if (!choices.empty()) choices += '\n';
                choices += label;
            }
            // Each row has a setting ID, its current label and a newline-delimited list of choices.
            rows.insert(rows.end(), {id, current, choices});
        };
        if (camera) {
            std::vector<std::string> multipliers, labels;
            for (int quarter = 1; quarter <= 16; ++quarter) {
                multipliers.push_back(ui::FreeQuartersText(quarter));
                labels.push_back(multipliers.back() + "x");
            }
            for (const auto* id : {ui::kFreeSensitivityKey, ui::kFreeFlySpeedKey}) {
                row(id, labels, multipliers, labels[ui::FreeQuarters(value(id)) - 1]);
            }
            auto toggle = [&](const char* id, bool on) {
                row(id, {"Off", "On"}, {"0", "1"}, on ? "On" : "Off");
            };
            toggle(ui::kFreeInvertKey, value(ui::kFreeInvertKey) == "1");
            toggle(ui::kFreeSmoothingKey, value(ui::kFreeSmoothingKey) != "0");
            toggle(ui::kFreeThroughGroundKey, value(ui::kFreeThroughGroundKey) == "1");
            row(ui::kFreeSwipeKey, {"Moves the camera", "Zooms and rotates"}, {"move", "zoom"},
                ui::FreeSwipeZooms(value(ui::kFreeSwipeKey)) ? "Zooms and rotates" : "Moves the camera");
        } else {
            const int fps = ui::FrameRateSetting(value(ui::kFrameRateKey));
            std::vector<std::string> fpsLabels{"Auto"}, fpsValues{"0"};
            const int top = std::clamp(maxFrameRate, 60, 1000);
            for (int limit = ui::kFrameRateLowest; limit <= top; ++limit) {
                fpsValues.push_back(std::to_string(limit));
                fpsLabels.push_back(fpsValues.back() + " FPS");
            }
            if (fps > top) {
                fpsValues.push_back(std::to_string(fps));
                fpsLabels.push_back(fpsValues.back() + " FPS");
            }
            row(ui::kFrameRateKey, fpsLabels, fpsValues, fps == 0 ? "Auto" : std::to_string(fps) + " FPS");

            const std::vector<std::string> distanceLabels{"Original", "Farther", "Whole world"};
            const int distance = ui::DrawDistanceSetting(value(ui::kDrawDistanceKey));
            row(ui::kDrawDistanceKey, distanceLabels,
                {std::begin(ui::kDrawDistanceValues), std::end(ui::kDrawDistanceValues)}, distanceLabels[distance]);
            for (const auto& option : ui::SamOptions()) {
                std::vector<std::string> labels{"Default"}, values{"default"};
                labels.insert(labels.end(), option.shown.begin(), option.shown.end());
                for (const int entry : option.values) values.push_back(std::to_string(entry));
                row(option.key, labels, values, labels[ui::SamChoice(option, value(option.key)) + 1]);
            }
        }

        if (!key.empty() && (!changed || !assets::SaveLauncherIni(iniPath, ini, error))) return nullptr;
        return StringArray(env, rows);
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeOnlineServer(
    JNIEnv* env, jclass, jstring dataFolder, jstring host, jstring cachedHost) {
    using namespace tpw;
    try {
        const auto root = std::filesystem::u8path(Path(env, dataFolder));
        const std::string wanted = host == nullptr ? std::string() : Path(env, host);
        const std::string discovered = Path(env, cachedHost);
        if (env->ExceptionCheck()) return nullptr;
        assets::LauncherIni ini;
        std::string error;
        const auto iniPath = (root / "launcher.ini").u8string();
        if (!assets::LoadLauncherIni(iniPath, ini, error)) return nullptr;

        const auto found = FindOption(ini, ui::kOnlineServerFoundKey);
        const std::string last = found == ini.extra.end() ? "" : found->second;
        const auto automatic = ui::ChooseOnlineServer("", "", net::ValidHost(discovered) ? discovered : last);
        const auto setting = FindOption(ini, ui::kOnlineServerKey);
        std::string saved = setting == ini.extra.end() ? "" : setting->second;
        if (host != nullptr && !wanted.empty() && !net::ValidHost(wanted)) {
            return StringArray(env, {"invalid", saved, automatic.host});
        }
        if (host != nullptr && wanted != saved) {
            if (setting != ini.extra.end()) setting->second = wanted;
            else ini.extra.emplace_back(ui::kOnlineServerKey, wanted);
            if (!assets::SaveLauncherIni(iniPath, ini, error)) return nullptr;
            saved = wanted;
        }
        return StringArray(env, {"ok", saved, automatic.host});
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jstring JNICALL Java_org_tpwport_android_SetupActivity_nativeParseOnlinePointer(
    JNIEnv* env, jclass, jbyteArray body) {
    if (body == nullptr) return nullptr;
    try {
        const jsize length = env->GetArrayLength(body);
        if (length > static_cast<jsize>(tpw::net::kOnlinePointerMax)) return nullptr;
        std::string text(static_cast<size_t>(length), '\0');
        env->GetByteArrayRegion(body, 0, length, reinterpret_cast<jbyte*>(text.data()));
        if (env->ExceptionCheck()) return nullptr;
        const auto pointer = tpw::net::ParseOnlinePointer(text);
        return pointer.ok ? env->NewStringUTF(pointer.server.c_str()) : nullptr;
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeGameOptions(
    JNIEnv* env, jclass, jstring dataFolder, jstring editionCode, jstring profile, jint option, jint selected,
    jint screenWidth, jint screenHeight) {
#ifdef TPW_PORT_FIX
    using namespace tpw;
    using ui::GameOption;
    try {
        const auto root = std::filesystem::u8path(Path(env, dataFolder));
        const std::string code = Path(env, editionCode);
        const std::string name = Path(env, profile);
        assets::Edition edition;
        if (env->ExceptionCheck() || !assets::EditionFromName(code.c_str(), edition) ||
            edition == assets::kEditionGold || edition == assets::kEditionLanguages) return nullptr;
        assets::ImporterConfig config;
        config.dataRoot = root.u8string();
        assets::Importer importer(config);
        const auto user = root / "saves" / (assets::IsUsGame(edition) ? "us" : "eur");
        auto sam = user / "data" / "sound.sam";
        if (!std::filesystem::is_regular_file(sam))
            sam = std::filesystem::u8path(importer.GameFolder(edition)) / "data" / "sound.sam";
        ui::GameSettingsView view = ui::ReadGameSettings(user, sam, name);
        if (option >= 0) {
            if (option >= static_cast<int>(GameOption::Count) || view.running) return nullptr;
            auto setting = static_cast<GameOption>(option);
            if (!name.empty() && ui::OptionInPlayer(setting) &&
                (view.player < 0 || view.players[view.player].name != name)) return nullptr;
            std::string error;
            if (!ui::WriteGameOption(user, sam, name, setting, selected, error)) return nullptr;
            view = ui::ReadGameSettings(user, sam, name);
        }

        const bool configOk = !view.running && (view.configState == ui::GameFileState::Ok ||
            (view.configState == ui::GameFileState::Missing && view.defaultsKnown));
        const bool playerOk = !view.running && view.playerState == ui::GameFileState::Ok;
        const bool hasPlayer = view.player >= 0;
        std::vector<std::string> rows{std::to_string(view.players.size()), std::to_string(view.player),
                                     view.running ? "running" : !configOk ? "unavailable" : ""};
        for (const auto& player : view.players) rows.push_back(player.name);
        auto row = [&](GameOption id, const char* label, int value, bool enabled, const char* control = "toggle") {
            rows.insert(rows.end(), {std::to_string(static_cast<int>(id)), label, std::to_string(value), enabled ? "1" : "0",
                                     control});
        };

        const ui::GameSize screen{std::max(screenWidth, screenHeight), std::min(screenWidth, screenHeight)};
        const auto sizeRules = PortGameSizeRules(5, [screen] { return UI_NearestShape(screen.width, screen.height); },
                                                [screen] { return screen; });
        int shape = 0;
        const auto& cf = view.config;
        int32_t exactWidth = 0, exactHeight = 0;
        const bool hasSavedSize = PortResolutionPreset(cf.resolution, 0) != 0 ||
            PortResolutionSize(cf.resolution, exactWidth, exactHeight);
        const ui::GameSize chosen = hasSavedSize ? sizeRules.chosen(cf.resolution, shape) : ui::GameSize{1920, 1080};
        std::string sizes;
        std::vector<ui::GameSize> seen;
        for (size_t i = 0; i < sizeRules.shapes.size(); ++i) {
            for (const auto& size : sizeRules.stops(static_cast<int>(i), chosen)) {
                if (std::find(seen.begin(), seen.end(), size) != seen.end()) continue;
                seen.push_back(size);
                if (!sizes.empty()) sizes += '\n';
                sizes += std::to_string(sizeRules.setting(size)) + ":" + std::to_string(size.width) + " × " +
                    std::to_string(size.height);
            }
        }
        row(GameOption::Resolution, "resolution", sizeRules.setting(chosen), configOk);
        rows.back() = std::move(sizes);
        row(GameOption::GraphicsQuality, "detail", cf.detail, configOk, cf.renderer == 0 ? "software_detail" : "detail");
        row(GameOption::Rendering, "rendering", cf.renderer, configOk, "rendering");
        row(GameOption::AudioQuality, "audio_quality", cf.soundQuality, configOk, "percent");

        auto volume = [&](GameOption on, GameOption level, const char* name, const char* volumeLabel,
                          const ui::GameVolume& choice, bool enabled) {
            row(on, name, choice.on, enabled);
            row(level, volumeLabel, choice.volume, enabled, "percent");
        };
        const auto& options = view.options;
        volume(GameOption::MovieOn, GameOption::MovieVolume, "movies", "movie_volume", hasPlayer ? options.movie : cf.movie,
               configOk && (!hasPlayer || playerOk));
        volume(GameOption::SfxOn, GameOption::SfxVolume, "sfx", "sfx_volume", options.sfx, playerOk);
        volume(GameOption::MusicOn, GameOption::MusicVolume, "music", "music_volume", options.music, playerOk);
        volume(GameOption::SpeechOn, GameOption::SpeechVolume, "speech", "speech_volume", options.speech, playerOk);
        row(GameOption::Advisor, "advisor", options.advisor, playerOk);
        row(GameOption::Tutorial, "tutorial", options.tutorial, playerOk);
        row(GameOption::PopupHelp, "popup_help", options.tooltips, playerOk);
        row(GameOption::Confirmations, "confirmations", options.confirmDelete, playerOk);
        row(GameOption::RmbCancel, "rmb_cancel", options.rmbCancel, playerOk);
        row(GameOption::Rotation, "rotation", options.isometric, playerOk, "rotation");
        row(GameOption::Scroll, "scroll", options.rmbScroll, playerOk, "scroll");
        return StringArray(env, rows);
    } catch (...) {
        return nullptr;
    }
#else
    return nullptr;
#endif
}

namespace {
jobjectArray StringArray(JNIEnv* env, const std::vector<std::string>& strings) {
    jclass type = env->FindClass("java/lang/String");
    if (type == nullptr) return nullptr;
    jobjectArray array = env->NewObjectArray(static_cast<jsize>(strings.size()), type, nullptr);
    if (array == nullptr) return nullptr;
    for (size_t i = 0; i < strings.size(); ++i) {
        const std::u16string utf16 = std::filesystem::u8path(strings[i]).u16string();
        jstring value = env->NewString(reinterpret_cast<const jchar*>(utf16.data()), static_cast<jsize>(utf16.size()));
        if (value == nullptr) return nullptr;
        env->SetObjectArrayElement(array, static_cast<jsize>(i), value);
        env->DeleteLocalRef(value);
    }
    return array;
}
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeImport(
    JNIEnv* env, jclass, jstring dataFolder, jobjectArray inputs, jint operation, jstring editionCode) {
    using namespace tpw::assets;
    try {
        InitAndroidSamTables();
        ImporterConfig config;
        config.dataRoot = Path(env, dataFolder);
        const std::string code = Path(env, editionCode);
        if (env->ExceptionCheck()) return nullptr;
#ifdef TPW_PORT_FIX
        ConfigureUnofficialLanguages(config);
#endif
        Importer importer(config);
        std::string error;
        if (!importer.Open(error)) return nullptr;

        long affected = 0;
        if (operation != 0) {
            Edition edition;
            if (!EditionFromName(code.c_str(), edition) || edition == kEditionLanguages) return nullptr;
            if (operation == 1) affected = importer.VerifyEdition(edition, error);
            else if (operation == 2) affected = importer.RemoveEdition(edition, error) ? 0 : -1;
            else return nullptr;
        }

        std::vector<std::string> paths;
        for (jsize i = 0; i < env->GetArrayLength(inputs); ++i) {
            auto input = static_cast<jstring>(env->GetObjectArrayElement(inputs, i));
            paths.push_back(Path(env, input));
            env->DeleteLocalRef(input);
            if (env->ExceptionCheck()) return nullptr;
        }
        const ImportReport report = paths.empty() ? ImportReport{} : importer.Import(paths);

        std::string editions;
        std::string installed;
        for (const Edition edition : {kEditionUs, kEditionUsPc, kEditionEur, kEditionEurPc, kEditionGold}) {
            const EditionStatus status = importer.Status(edition);
            if (status.present > 0) {
                if (!installed.empty()) installed += '\n';
                installed += std::string(EditionName(edition)) + ":" + std::to_string(status.requiredPresent) + ":" +
                             std::to_string(status.required);
            }
            if (status.unlocked && edition != kEditionGold) {
                if (!editions.empty()) editions += ',';
                editions += EditionName(edition);
            }
        }
        const auto languages = importer.Languages();
        auto languageRows = [&](Edition edition, std::string& names, std::string& labels) {
            for (const auto& choice : tpw::ui::LanguageChoices(edition, languages)) {
                if (!names.empty()) {
                    names += '\n';
                    labels += '\n';
                }
                names += choice.name;
                labels += choice.shown;
            }
        };
        std::string europeanNames, europeanLabels, americanNames, americanLabels;
        languageRows(kEditionEur, europeanNames, europeanLabels);
        languageRows(kEditionUs, americanNames, americanLabels);
        const auto ini = importer.Ini();
        const bool goldReady = importer.Status(kEditionGold).unlocked;
        auto gold = [&](const char* key) {
            if (!goldReady) return "";
            for (const auto& [name, value] : ini.extra) {
                if (name == key && value == "0") return "0";
            }
            return "1";
        };
        std::string unnamed;
        if (!report.translations.empty()) {
            for (const auto& item : languages) {
                if (item.state == LanguageStatus::State::Available && item.unofficial &&
                    item.description == tpw::ui::kUnofficialUnknown) {
                    if (!unnamed.empty()) unnamed += '\n';
                    unnamed += item.name;
                }
            }
        }
        const bool recognized = report.matched != 0 || report.playStationConverted || report.themeParkIncConverted ||
                                report.playStation2Converted ||
                                !report.translations.empty() || report.themeParkIncAddOnAdded || report.themeParkIncAddOnAlready;
        const char* result = affected < 0 || report.aborted || !report.errors.empty() ? "import_error" :
                             report.playStation2Converted ? "ps2_ready" :
                             !report.playStation2.empty() ? "ps2_import_error" :
                             !recognized && (!report.playStation.empty() || !report.themeParkInc.empty()) ?
                                 "mod_source_incomplete" :
                             !paths.empty() && !recognized ? "unrecognized" : "ok";
        return StringArray(env, {result, editions, europeanNames, std::to_string(operation == 0 ? report.written : affected),
                                 americanNames, europeanLabels, americanLabels,
                                 gold(tpw::ui::kGoldUsKey), gold(tpw::ui::kGoldEurKey), installed, unnamed,
                                 report.playStationConverted ? "1" : "0", report.themeParkIncConverted ? "1" : "0",
                                 std::to_string(importer.LastOpenCheck().Removed())});
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeEditionDetails(
    JNIEnv* env, jclass, jstring dataFolder, jstring editionCode, jstring restore) {
    using namespace tpw::assets;
    try {
        InitAndroidSamTables();
        ImporterConfig config;
        config.dataRoot = Path(env, dataFolder);
        const std::string code = Path(env, editionCode);
        const std::string dest = restore == nullptr ? "" : Path(env, restore);
        Edition edition;
        if (env->ExceptionCheck() || !EditionFromName(code.c_str(), edition) || edition == kEditionLanguages) return nullptr;
        Importer importer(config);
        std::string error;
        if (!importer.Open(error) || (!dest.empty() && !importer.RestoreOriginal(edition, dest, error))) return nullptr;
        std::vector<std::string> rows;
        for (const FileGap& gap : importer.Status(edition).gaps) {
            rows.insert(rows.end(), {"gap", gap.dest, gap.effect, gap.essential ? "1" : "0"});
        }
        for (const EditedFile& file : importer.EditedFiles(edition)) {
            const std::string state = file.repaired ? "repaired" : std::to_string(file.unreadableLine);
            rows.insert(rows.end(), {"edit", file.dest, state, file.original ? "1" : "0"});
        }
        return StringArray(env, rows);
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_tpwport_android_SetupActivity_nativeTranslationLanguages(
    JNIEnv* env, jclass) {
    try {
        std::vector<std::string> names;
#ifdef TPW_PORT_FIX
        for (const auto& language : tpw::assets::TranslationLanguages()) names.emplace_back(language.name);
#endif
        return StringArray(env, names);
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jboolean JNICALL Java_org_tpwport_android_SetupActivity_nativeNameTranslation(
    JNIEnv* env, jclass, jstring dataFolder, jstring id, jstring language) {
    try {
#ifdef TPW_PORT_FIX
        const std::string assets = Path(env, dataFolder) + "/assets";
        const std::string oldId = Path(env, id), name = Path(env, language);
        std::string newId, error;
        return !env->ExceptionCheck() && tpw::assets::NameUnofficialLanguage(assets, oldId, name, newId, error);
#else
        return false;
#endif
    } catch (...) {
        return false;
    }
}

extern "C" JNIEXPORT jstring JNICALL Java_org_tpwport_android_AndroidFiles_nativeExportLog(
    JNIEnv* env, jclass, jstring dataFolder, jstring tempFolder) {
    try {
        const auto root = std::filesystem::u8path(Path(env, dataFolder));
        const auto temp = std::filesystem::u8path(Path(env, tempFolder));
        if (env->ExceptionCheck()) return nullptr;
        const tpw::ExportProgram program{TPW_LAUNCHER_VERSION,
            std::string(tpw::ui::kProductNameWithVersion) + " (build: " + TPW_LAUNCHER_BUILD + ")"};
        const auto exported = tpw::ExportLogs(root / "logs" / "launcher.log", temp, std::time(nullptr), program);
        return exported.ok ? env->NewStringUTF(exported.file.filename().u8string().c_str()) : nullptr;
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jboolean JNICALL Java_org_tpwport_android_AndroidFiles_nativeValidateAssetPack(
    JNIEnv* env, jclass, jstring archive, jstring tempFolder) {
    try {
        const auto zip = std::filesystem::u8path(Path(env, archive));
        const auto temp = std::filesystem::u8path(Path(env, tempFolder));
        std::string error;
        return !env->ExceptionCheck() && tpw::launcher::ValidateAssetPack(zip, temp, error);
    } catch (...) {
        return false;
    }
}
