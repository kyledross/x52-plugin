/*
 * Copyright 2026 Kyle D. Ross
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "ui/BrowserBridge.h"

#include "engine/DataRefUtils.h"
#include "hardware/X52Protocol.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace x52::ui {

namespace {

constexpr std::array<std::string_view, kLedCount> kLedDisplayLabels = {
    "Fire (Cover)",
    "Fire A",
    "Fire B",
    "POV 2",
    "Fire D",
    "Fire E",
    "Button Info (i)",
    "Throttle",
    "T1 / T2",
    "T3 / T4",
    "T5 / T6",
};

nlohmann::json ParseJsonObject(std::string_view raw) {
    if (raw.empty()) {
        return nlohmann::json::object();
    }
    nlohmann::json parsed = nlohmann::json::parse(raw.begin(), raw.end(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return nlohmann::json::object();
    }
    return parsed;
}

} // namespace

BrowserBridge::BrowserBridge(IX52Device& device,
                             aircraft::ConfigRepository& repository,
                             engine::MappingEngine& engine,
                             engine::MfdPresenter& presenter,
                             engine::LedController& ledController,
                             catalog::SimulatorCatalog& catalog,
                             xp::IXPlaneApi& xplane,
                             aircraft::GlobalSettings& globalSettings,
                             engine::MouseController* mouseController)
    : m_device(device),
      m_repository(repository),
      m_engine(engine),
      m_presenter(presenter),
      m_ledController(ledController),
      m_catalog(catalog),
      m_xplane(xplane),
      m_globalSettings(globalSettings),
      m_mouseController(mouseController) {}

nlohmann::json BrowserBridge::BuildInitialStatePayloadJson() const {
    const auto& cfg = m_engine.ActiveAircraftConfig();
    return nlohmann::json{
        {"connected", m_device.IsConnected()},
        {"connectionError", m_device.ConnectionError()},
        {"mode", m_device.CurrentMode()},
        {"shifted", m_device.IsPinkyShifted()},
        {"version", "0.3.0"},
        {"aircraftConfig", cfg.ToJson()},
        {"globalSettings", m_globalSettings.ToJson()},
        {"mouseStatus", BuildMouseStatusJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
        {"buttons", BuildButtonMetadataJson()},
        {"leds", BuildLedMetadataJson()},
        {"catalogStats", {
            {"commands", m_catalog.CommandCount()},
            {"dataRefs", m_catalog.DataRefCount()},
        }},
    };
}

std::string BrowserBridge::HandleGetInitialState() const {
    return BuildInitialStatePayloadJson().dump();
}

std::string BrowserBridge::HandleSearchCommands(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const std::string query = req.value("query", std::string{});
    const std::size_t limit = static_cast<std::size_t>(
        std::clamp(req.value("limit", 40), 1, 100));

    const auto matches = m_catalog.SearchCommands(query, limit);
    nlohmann::json items = nlohmann::json::array();
    for (const auto& entry : matches) {
        items.push_back({
            {"path", entry.path},
            {"description", entry.description},
        });
    }
    return nlohmann::json{{"items", items}}.dump();
}

std::string BrowserBridge::HandleSearchDataRefs(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const std::string query = req.value("query", std::string{});
    const std::size_t limit = static_cast<std::size_t>(
        std::clamp(req.value("limit", 40), 1, 100));
    const bool writableOnly = req.value("writableOnly", true);

    const auto matches = m_catalog.SearchDataRefs(query, limit, writableOnly);
    nlohmann::json items = nlohmann::json::array();
    for (const auto& entry : matches) {
        items.push_back({
            {"path", entry.path},
            {"type", entry.type},
            {"writable", entry.writable},
            {"description", entry.description},
        });
    }
    return nlohmann::json{{"items", items}}.dump();
}

std::string BrowserBridge::HandleReadDataRefs(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    nlohmann::json values = nlohmann::json::object();

    if (req.contains("datarefs") && req["datarefs"].is_array()) {
        constexpr std::size_t kMaxBatchSize = 64;
        std::unordered_set<std::string> seen;
        for (const auto& item : req["datarefs"]) {
            if (!item.is_string()) {
                continue;
            }
            const std::string raw = item.get<std::string>();
            if (raw.empty() || !seen.insert(raw).second) {
                continue;
            }
            if (seen.size() > kMaxBatchSize) {
                break;
            }

            const engine::ParsedDataRef parsed = engine::ParseDataRef(raw);
            void* handle = nullptr;
            int types = 0;
            const auto cacheIt = m_readDataRefCache.find(parsed.name);
            if (cacheIt != m_readDataRefCache.end() && cacheIt->second.handle != nullptr) {
                handle = cacheIt->second.handle;
                types = cacheIt->second.types;
            } else {
                handle = m_xplane.FindDataRef(parsed.name);
                if (handle != nullptr) {
                    types = m_xplane.GetDataRefTypes(handle);
                    m_readDataRefCache[parsed.name] = CachedDataRef{handle, types};
                }
            }

            if (!handle) {
                values[raw] = {{"found", false}};
                continue;
            }

            const auto readRes = engine::ReadNumericDataRef(m_xplane, handle, types, parsed.index);
            if (!readRes.has_value()) {
                values[raw] = {{"found", true}, {"unsupported", true}};
                continue;
            }

            values[raw] = {
                {"found", true},
                {"value", readRes->value},
                {"isInteger", readRes->isInteger},
            };
        }
    }

    return nlohmann::json{{"values", std::move(values)}}.dump();
}

std::string BrowserBridge::HandleIdentifyLed(std::string_view jsonStr) {
    const nlohmann::json req = ParseJsonObject(jsonStr);

    if (!req.contains("led") || !req["led"].is_string()) {
        m_ledController.ClearIdentifyLed();
        return nlohmann::json{{"ok", true}}.dump();
    }

    const std::string ledKey = req["led"].get<std::string>();
    X52LedId ledId{};
    if (ledKey.empty() || !ParseLedKeyName(ledKey, ledId)) {
        m_ledController.ClearIdentifyLed();
        return nlohmann::json{{"ok", true}}.dump();
    }

    const int mode = std::clamp(req.value("mode", m_device.CurrentMode()), 1, kModeCount);
    const auto& activeCfg = m_engine.ActiveAircraftConfig();
    X52LedColor color = activeCfg.LedMode(mode).states[static_cast<std::size_t>(ledId)];
    if (req.contains("color") && req["color"].is_string()) {
        X52LedColor parsedColor{};
        if (ParseLedColorName(req["color"].get<std::string>(), parsedColor)) {
            color = parsedColor;
        }
    }

    uint8_t brightness = activeCfg.ledBrightness;
    if (req.contains("ledBrightness") && req["ledBrightness"].is_number_integer()) {
        brightness = static_cast<uint8_t>(
            std::clamp(req["ledBrightness"].get<int>(), 0, static_cast<int>(kMaxBrightness)));
    }

    m_ledController.SetIdentifyLed(ledId, color, brightness);
    return nlohmann::json{{"ok", true}}.dump();
}

std::string BrowserBridge::HandlePreviewHardware(std::string_view jsonStr) {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    aircraft::AircraftConfig previewCfg = m_engine.ActiveAircraftConfig();

    if (req.contains("mfdBrightness") && req["mfdBrightness"].is_number_integer()) {
        previewCfg.mfdBrightness = static_cast<uint8_t>(
            std::clamp(req["mfdBrightness"].get<int>(), 0, static_cast<int>(kMaxBrightness)));
    }
    if (req.contains("ledBrightness") && req["ledBrightness"].is_number_integer()) {
        previewCfg.ledBrightness = static_cast<uint8_t>(
            std::clamp(req["ledBrightness"].get<int>(), 0, static_cast<int>(kMaxBrightness)));
    }
    const int previewMode = std::clamp(req.value("mode", m_device.CurrentMode()), 1, kModeCount);
    if (req.contains("leds") && req["leds"].is_object()) {
        const auto& ledsObj = req["leds"];
        auto& modeStates = previewCfg.LedMode(previewMode).states;
        for (std::size_t i = 0; i < kLedCount; ++i) {
            const auto ledId = static_cast<X52LedId>(i);
            const std::string key(LedKeyName(ledId));
            if (ledsObj.contains(key) && ledsObj[key].is_string()) {
                X52LedColor color{};
                if (ParseLedColorName(ledsObj[key].get<std::string>(), color)) {
                    modeStates[i] = color;
                }
            }
        }
    }

    m_presenter.ApplyAircraftLighting(previewCfg, previewMode);

    if (const auto idLed = m_ledController.IdentifiedLed(); idLed.has_value()) {
        if (previewCfg.ledBrightness == 0) {
            m_ledController.ClearIdentifyLed();
        } else {
            m_ledController.SetIdentifyLed(
                *idLed,
                previewCfg.LedMode(previewMode).states[static_cast<std::size_t>(*idLed)],
                previewCfg.ledBrightness);
        }
    }

    if (req.contains("globalSettings") && req["globalSettings"].is_object()) {
        const aircraft::GlobalSettings previewGlobal =
            aircraft::GlobalSettings::FromJson(req["globalSettings"]);
        m_presenter.SyncClockAndDate(previewGlobal, m_xplane, std::time(nullptr), true);
        if (m_mouseController) {
            m_mouseController->SetSettings(previewGlobal.mouse);
        }
    }

    return nlohmann::json{{"ok", true}}.dump();
}

std::string BrowserBridge::HandleCopyFromAircraft(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const std::string sourceRelPath = req.value("sourceRelativePath", std::string{});
    const bool includeLighting = req.value("includeLighting", false);

    if (sourceRelPath.empty()) {
        return nlohmann::json{{"ok", false}, {"error", "No source aircraft specified"}}.dump();
    }

    aircraft::AircraftConfig draft = m_engine.ActiveAircraftConfig();
    if (!m_repository.CopyMappingsFrom(sourceRelPath, draft, includeLighting)) {
        return nlohmann::json{{"ok", false}, {"error", "Failed to load source aircraft mappings"}}.dump();
    }

    return nlohmann::json{
        {"ok", true},
        {"aircraftConfig", draft.ToJson()},
    }.dump();
}

std::string BrowserBridge::HandleSaveConfig(std::string_view jsonStr) {
    const nlohmann::json req = ParseJsonObject(jsonStr);

    if (req.contains("aircraftConfig") && req["aircraftConfig"].is_object()) {
        const auto& active = m_engine.ActiveAircraftConfig();
        const std::string incomingRelPath =
            req["aircraftConfig"].value("aircraft_relative_path", std::string{});
        if (!active.aircraftRelativePath.empty() &&
            incomingRelPath != active.aircraftRelativePath) {
            return nlohmann::json{
                {"ok", false},
                {"error", "Active aircraft changed; reload configuration before saving"},
                {"aircraftConfig", active.ToJson()},
                {"globalSettings", m_globalSettings.ToJson()},
                {"savedAircraft", BuildSavedAircraftJson()},
            }.dump();
        }
    }

    if (req.contains("globalSettings") && req["globalSettings"].is_object()) {
        aircraft::GlobalSettings nextGlobal =
            aircraft::GlobalSettings::FromJson(req["globalSettings"]);
        if (!m_repository.SaveGlobalSettings(nextGlobal)) {
            return nlohmann::json{{"ok", false}, {"error", "Failed to write settings.json"}}.dump();
        }
        m_globalSettings = nextGlobal;
        m_engine.SetGlobalSettings(m_globalSettings);
        if (m_mouseController) {
            m_mouseController->SetSettings(m_globalSettings.mouse);
        }
    }

    if (req.contains("aircraftConfig") && req["aircraftConfig"].is_object()) {
        aircraft::AircraftConfig nextCfg =
            aircraft::AircraftConfig::FromJson(req["aircraftConfig"]);
        // Always keep canonical active aircraft identity owned by the simulator.
        const auto& active = m_engine.ActiveAircraftConfig();
        nextCfg.aircraftRelativePath = active.aircraftRelativePath;
        nextCfg.aircraftName = active.aircraftName;

        if (!nextCfg.aircraftRelativePath.empty() && !m_repository.SaveAircraft(nextCfg)) {
            return nlohmann::json{{"ok", false}, {"error", "Failed to save aircraft mapping file"}}.dump();
        }
        m_engine.SetAircraftConfig(std::move(nextCfg), /*resetModeState=*/false);
    }

    const auto& savedCfg = m_engine.ActiveAircraftConfig();
    m_ledController.ClearIdentifyLed();
    m_ledController.SetConfig(savedCfg);
    m_ledController.Update(0.0f, m_device.CurrentMode(), true);
    m_presenter.SyncClockAndDate(m_globalSettings, m_xplane, std::time(nullptr), true);
    m_presenter.ShowAction("Config Saved");
    const int mode = m_device.CurrentMode();
    const bool aircraftActive =
        !savedCfg.aircraftRelativePath.empty() || !savedCfg.aircraftName.empty();
    m_presenter.UpdateDisplay(
        m_device.IsPinkyShifted(),
        m_engine.IsButtonInfoEngaged(),
        aircraftActive,
        aircraftActive ? savedCfg.ModeAction(mode).description : std::string_view{});

    return nlohmann::json{
        {"ok", true},
        {"aircraftConfig", savedCfg.ToJson()},
        {"globalSettings", m_globalSettings.ToJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
    }.dump();
}

std::string BrowserBridge::HandleDiscardConfig() {
    RestoreSavedHardware();
    return nlohmann::json{
        {"ok", true},
        {"aircraftConfig", m_engine.ActiveAircraftConfig().ToJson()},
        {"globalSettings", m_globalSettings.ToJson()},
    }.dump();
}

void BrowserBridge::RestoreSavedHardware() {
    m_ledController.ClearIdentifyLed();
    m_ledController.SetConfig(m_engine.ActiveAircraftConfig());
    m_ledController.Update(0.0f, m_device.CurrentMode(), true);
    m_presenter.SyncClockAndDate(m_globalSettings, m_xplane, std::time(nullptr), true);
    if (m_mouseController) {
        m_mouseController->SetSettings(m_globalSettings.mouse);
    }
}

std::string BrowserBridge::BuildStatusEventJson() const {
    const auto& cfg = m_engine.ActiveAircraftConfig();
    nlohmann::json payload = {
        {"type", "status"},
        {"connected", m_device.IsConnected()},
        {"connectionError", m_device.ConnectionError()},
        {"mode", m_device.CurrentMode()},
        {"shifted", m_device.IsPinkyShifted()},
        {"mouseStatus", BuildMouseStatusJson()},
        {"aircraftName", cfg.aircraftName},
        {"aircraftRelativePath", cfg.aircraftRelativePath},
    };
    return payload.dump();
}

std::string BrowserBridge::BuildInitialStateEventJson() const {
    nlohmann::json payload = BuildInitialStatePayloadJson();
    payload["type"] = "initialState";
    return payload.dump();
}

std::string BrowserBridge::BuildAircraftChangedEventJson() const {
    m_readDataRefCache.clear();
    nlohmann::json payload = {
        {"type", "aircraftChanged"},
        {"aircraftConfig", m_engine.ActiveAircraftConfig().ToJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
    };
    return payload.dump();
}

std::string BrowserBridge::BuildWindowVisibilityEventJson(bool visible) const {
    nlohmann::json payload = {
        {"type", "windowVisibility"},
        {"visible", visible},
        {"aircraftConfig", m_engine.ActiveAircraftConfig().ToJson()},
        {"globalSettings", m_globalSettings.ToJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
    };
    return payload.dump();
}

std::string BrowserBridge::HandleGetLegalText() const {
    constexpr std::array<std::string_view, 3> kLegalFiles = {
        "LICENSE",
        "LICENSES",
        "NOTICE",
    };

    const std::filesystem::path& root = m_repository.PluginRoot();
    std::ostringstream combined;
    bool anyLoaded = false;

    for (const std::string_view name : kLegalFiles) {
        const std::filesystem::path filePath = root / name;
        std::ifstream in(filePath, std::ios::in | std::ios::binary);
        if (!in.is_open()) {
            continue;
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        std::string content = buf.str();
        // Normalize CRLF to LF for consistent display
        content.erase(std::remove(content.begin(), content.end(), '\r'), content.end());
        while (!content.empty() && (content.back() == '\n' || content.back() == ' ' || content.back() == '\t')) {
            content.pop_back();
        }
        if (content.empty()) {
            continue;
        }

        if (anyLoaded) {
            combined << "\n\n\n";
        }
        combined << "================================================================================\n"
                 << name << "\n"
                 << "================================================================================\n\n"
                 << content;
        anyLoaded = true;
    }

    if (!anyLoaded) {
        return nlohmann::json{
            {"ok", false},
            {"text", ""},
            {"error", "License and notice files could not be loaded."},
        }.dump();
    }

    return nlohmann::json{
        {"ok", true},
        {"text", combined.str()},
    }.dump();
}

std::string BrowserBridge::PathToFileUrl(std::string_view path) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string url = "file://";
    url.reserve(url.size() + path.size() + 16);
    for (unsigned char ch : path) {
        const bool unreserved =
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '.' || ch == '_' || ch == '~' || ch == '/';
        if (unreserved) {
            url.push_back(static_cast<char>(ch));
        } else {
            url.push_back('%');
            url.push_back(kHex[(ch >> 4) & 0x0Fu]);
            url.push_back(kHex[ch & 0x0Fu]);
        }
    }
    return url;
}

bool BrowserBridge::IsAllowedExternalUrl(std::string_view url) {
    if (!url.starts_with("https://") || url.size() <= 8 || url.size() > 2048) {
        return false;
    }
    for (unsigned char ch : url) {
        if (ch <= 0x20 || ch >= 0x7F) {
            return false;
        }
    }
    return true;
}

nlohmann::json BrowserBridge::BuildSavedAircraftJson() const {
    const auto list = m_repository.ListSavedAircraft();
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& item : list) {
        arr.push_back({
            {"aircraftRelativePath", item.aircraftRelativePath},
            {"aircraftName", item.aircraftName},
            {"filename", item.filename},
        });
    }
    return arr;
}

nlohmann::json BrowserBridge::BuildMouseStatusJson() const {
    if (!m_mouseController) {
        return nlohmann::json{
            {"available", false},
            {"error", ""},
        };
    }
    return nlohmann::json{
        {"available", m_mouseController->IsAvailable()},
        {"error", m_mouseController->StatusError()},
    };
}

nlohmann::json BrowserBridge::BuildButtonMetadataJson() {
    nlohmann::json arr = nlohmann::json::array();
    for (int i = 0; i < kButtonCount; ++i) {
        nlohmann::json entry = {
            {"id", i},
            {"name", ButtonName(i)},
            {"modifier", IsModifierButton(i)},
            {"firmwareReserved", IsFirmwareReservedButton(i)},
        };
        if (const auto led = LedForButton(i); led.has_value()) {
            entry["led"] = LedKeyName(*led);
        }
        arr.push_back(std::move(entry));
    }
    return arr;
}

nlohmann::json BrowserBridge::BuildLedMetadataJson() {
    nlohmann::json arr = nlohmann::json::array();
    for (std::size_t i = 0; i < kLedCount; ++i) {
        const auto ledId = static_cast<X52LedId>(i);
        arr.push_back({
            {"key", LedKeyName(ledId)},
            {"label", kLedDisplayLabels[i]},
            {"singleColor", IsSingleColorLed(ledId)},
        });
    }
    return arr;
}

} // namespace x52::ui
