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

#include "hardware/X52Protocol.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <ctime>

namespace x52::ui {

namespace {

constexpr std::array<std::string_view, kLedCount> kLedDisplayLabels = {
    "Fire (Cover)",
    "Fire A",
    "Fire B",
    "POV 2",
    "Fire D",
    "Fire E",
    "Clutch (i)",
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
                             catalog::SimulatorCatalog& catalog,
                             xp::IXPlaneApi& xplane,
                             aircraft::GlobalSettings& globalSettings)
    : m_device(device),
      m_repository(repository),
      m_engine(engine),
      m_presenter(presenter),
      m_catalog(catalog),
      m_xplane(xplane),
      m_globalSettings(globalSettings) {}

std::string BrowserBridge::HandleGetInitialState() const {
    const auto& cfg = m_engine.ActiveAircraftConfig();
    nlohmann::json payload = {
        {"connected", m_device.IsConnected()},
        {"mode", m_device.CurrentMode()},
        {"shifted", m_device.IsPinkyShifted()},
        {"version", "0.3.0"},
        {"aircraftConfig", cfg.ToJson()},
        {"globalSettings", m_globalSettings.ToJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
        {"buttons", BuildButtonMetadataJson()},
        {"leds", BuildLedMetadataJson()},
        {"catalogStats", {
            {"commands", m_catalog.CommandCount()},
            {"dataRefs", m_catalog.DataRefCount()},
        }},
    };
    return payload.dump();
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
    if (req.contains("leds") && req["leds"].is_object()) {
        const auto& ledsObj = req["leds"];
        for (std::size_t i = 0; i < kLedCount; ++i) {
            const auto ledId = static_cast<X52LedId>(i);
            const std::string key(LedKeyName(ledId));
            if (ledsObj.contains(key) && ledsObj[key].is_string()) {
                X52LedColor color{};
                if (ParseLedColorName(ledsObj[key].get<std::string>(), color)) {
                    previewCfg.leds[i] = color;
                }
            }
        }
    }

    m_presenter.ApplyAircraftLighting(previewCfg);

    if (req.contains("globalSettings") && req["globalSettings"].is_object()) {
        const aircraft::GlobalSettings previewGlobal =
            aircraft::GlobalSettings::FromJson(req["globalSettings"]);
        m_presenter.SyncClockAndDate(previewGlobal, m_xplane, std::time(nullptr), true);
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

    if (req.contains("globalSettings") && req["globalSettings"].is_object()) {
        aircraft::GlobalSettings nextGlobal =
            aircraft::GlobalSettings::FromJson(req["globalSettings"]);
        if (!m_repository.SaveGlobalSettings(nextGlobal)) {
            return nlohmann::json{{"ok", false}, {"error", "Failed to write settings.json"}}.dump();
        }
        m_globalSettings = nextGlobal;
        m_engine.SetGlobalSettings(m_globalSettings);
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
        m_engine.SetAircraftConfig(std::move(nextCfg));
    }

    const auto& savedCfg = m_engine.ActiveAircraftConfig();
    m_presenter.ApplyAircraftLighting(savedCfg);
    m_presenter.SyncClockAndDate(m_globalSettings, m_xplane, std::time(nullptr), true);
    m_presenter.UpdateDisplay(m_device.CurrentMode(),
                              m_device.IsPinkyShifted(),
                              m_engine.IsClutchEngaged(),
                              savedCfg.aircraftName,
                              "Config Saved");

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
    m_presenter.ApplyAircraftLighting(m_engine.ActiveAircraftConfig());
    m_presenter.SyncClockAndDate(m_globalSettings, m_xplane, std::time(nullptr), true);
}

std::string BrowserBridge::BuildStatusEventJson() const {
    const auto& cfg = m_engine.ActiveAircraftConfig();
    nlohmann::json payload = {
        {"type", "status"},
        {"connected", m_device.IsConnected()},
        {"mode", m_device.CurrentMode()},
        {"shifted", m_device.IsPinkyShifted()},
        {"aircraftName", cfg.aircraftName},
        {"aircraftRelativePath", cfg.aircraftRelativePath},
    };
    return payload.dump();
}

std::string BrowserBridge::BuildAircraftChangedEventJson() const {
    nlohmann::json payload = {
        {"type", "aircraftChanged"},
        {"aircraftConfig", m_engine.ActiveAircraftConfig().ToJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
    };
    return payload.dump();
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

nlohmann::json BrowserBridge::BuildButtonMetadataJson() {
    nlohmann::json arr = nlohmann::json::array();
    for (int i = 0; i < kButtonCount; ++i) {
        arr.push_back({
            {"id", i},
            {"name", ButtonName(i)},
            {"modifier", IsModifierButton(i)},
        });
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
