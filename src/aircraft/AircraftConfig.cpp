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

#include "aircraft/AircraftConfig.h"

#include <algorithm>

namespace x52::aircraft {

namespace {

std::optional<double> ReadOptionalDouble(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j[key].is_null()) {
        return std::nullopt;
    }
    if (j[key].is_number()) {
        return j[key].get<double>();
    }
    return std::nullopt;
}

X52LedColor SanitizeLedColor(X52LedId led, X52LedColor color) {
    if (IsSingleColorLed(led)) {
        return (color == X52LedColor::Off) ? X52LedColor::Off : X52LedColor::On;
    }
    if (color == X52LedColor::On) {
        return X52LedColor::Green;
    }
    return color;
}

} // namespace

std::string_view MappingBehaviorName(MappingBehavior behavior) {
    switch (behavior) {
    case MappingBehavior::CommandOnce:       return "command_once";
    case MappingBehavior::CommandHold:       return "command_hold";
    case MappingBehavior::SetDataRef:        return "set_dataref";
    case MappingBehavior::AdjustDataRef:     return "adjust_dataref";
    case MappingBehavior::AdjustDataRefWrap: return "adjust_dataref_with_wrap";
    }
    return "command_once";
}

bool ParseMappingBehavior(std::string_view name, MappingBehavior& outBehavior) {
    if (name == "command_once" || name == "command") {
        outBehavior = MappingBehavior::CommandOnce;
        return true;
    }
    if (name == "command_hold") {
        outBehavior = MappingBehavior::CommandHold;
        return true;
    }
    if (name == "set_dataref") {
        outBehavior = MappingBehavior::SetDataRef;
        return true;
    }
    if (name == "adjust_dataref") {
        outBehavior = MappingBehavior::AdjustDataRef;
        return true;
    }
    if (name == "adjust_dataref_with_wrap") {
        outBehavior = MappingBehavior::AdjustDataRefWrap;
        return true;
    }
    return false;
}

nlohmann::json ButtonMapping::ToJson() const {
    return nlohmann::json{
        {"button", button},
        {"mode", mode},
        {"shifted", shifted},
        {"description", description},
        {"type", MappingBehaviorName(type)},
        {"target", target},
        {"value", value.has_value() ? nlohmann::json(*value) : nlohmann::json(nullptr)},
        {"min", min.has_value() ? nlohmann::json(*min) : nlohmann::json(nullptr)},
        {"max", max.has_value() ? nlohmann::json(*max) : nlohmann::json(nullptr)},
    };
}

ButtonMapping ButtonMapping::FromJson(const nlohmann::json& j) {
    ButtonMapping m;
    m.button = std::clamp(j.value("button", 0), 0, kButtonCount - 1);
    m.mode = std::clamp(j.value("mode", 1), 1, kModeCount);
    m.shifted = j.value("shifted", false);
    m.description = j.value("description", std::string{});
    MappingBehavior parsedType = MappingBehavior::CommandOnce;
    if (j.contains("type") && j["type"].is_string()) {
        ParseMappingBehavior(j["type"].get<std::string>(), parsedType);
    }
    m.type = parsedType;
    m.target = j.value("target", std::string{});
    m.value = ReadOptionalDouble(j, "value");
    m.min = ReadOptionalDouble(j, "min");
    m.max = ReadOptionalDouble(j, "max");
    return m;
}

std::string_view LedCompareOpName(LedCompareOp op) {
    switch (op) {
    case LedCompareOp::Eq: return "==";
    case LedCompareOp::Ne: return "!=";
    case LedCompareOp::Gt: return ">";
    case LedCompareOp::Ge: return ">=";
    case LedCompareOp::Lt: return "<";
    case LedCompareOp::Le: return "<=";
    }
    return "==";
}

bool ParseLedCompareOp(std::string_view name, LedCompareOp& outOp) {
    if (name == "==" || name == "=") {
        outOp = LedCompareOp::Eq;
        return true;
    }
    if (name == "!=") {
        outOp = LedCompareOp::Ne;
        return true;
    }
    if (name == ">") {
        outOp = LedCompareOp::Gt;
        return true;
    }
    if (name == ">=") {
        outOp = LedCompareOp::Ge;
        return true;
    }
    if (name == "<") {
        outOp = LedCompareOp::Lt;
        return true;
    }
    if (name == "<=") {
        outOp = LedCompareOp::Le;
        return true;
    }
    return false;
}

nlohmann::json LedRule::ToJson(X52LedId ledId) const {
    return nlohmann::json{
        {"dataref", dataref},
        {"op", LedCompareOpName(op)},
        {"value", value},
        {"color", LedColorName(SanitizeLedColor(ledId, color))},
        {"blink", blink},
    };
}

LedRule LedRule::FromJson(const nlohmann::json& j, X52LedId ledId) {
    LedRule r;
    r.dataref = j.value("dataref", std::string{});

    if (j.contains("op") && j["op"].is_string()) {
        LedCompareOp parsedOp = LedCompareOp::Eq;
        if (ParseLedCompareOp(j["op"].get<std::string>(), parsedOp)) {
            r.op = parsedOp;
        }
    }

    if (j.contains("value") && j["value"].is_number()) {
        r.value = j["value"].get<double>();
    }

    X52LedColor parsedColor = X52LedColor::Green;
    if (j.contains("color") && j["color"].is_string()) {
        ParseLedColorName(j["color"].get<std::string>(), parsedColor);
    }
    r.color = SanitizeLedColor(ledId, parsedColor);

    r.blink = j.value("blink", false);
    return r;
}

std::array<X52LedColor, kLedCount> DefaultLedColors() {
    return {
        X52LedColor::On,    // Fire
        X52LedColor::Green, // FireA
        X52LedColor::Green, // FireB
        X52LedColor::Green, // Pov2
        X52LedColor::Green, // FireD
        X52LedColor::Green, // FireE
        X52LedColor::Green, // ButtonInfo
        X52LedColor::On,    // Throttle
        X52LedColor::Green, // T1T2
        X52LedColor::Green, // T3T4
        X52LedColor::Green, // T5T6
    };
}

nlohmann::json ModeLedConfig::ToJson() const {
    nlohmann::json ledStates = nlohmann::json::object();
    nlohmann::json stateBlinksObj = nlohmann::json::object();
    nlohmann::json rulesObj = nlohmann::json::object();
    for (std::size_t i = 0; i < kLedCount; ++i) {
        const auto ledId = static_cast<X52LedId>(i);
        const std::string key(LedKeyName(ledId));
        ledStates[key] = LedColorName(SanitizeLedColor(ledId, states[i]));
        if (stateBlinks[i]) {
            stateBlinksObj[key] = true;
        }
        if (!rules[i].empty()) {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& rule : rules[i]) {
                arr.push_back(rule.ToJson(ledId));
            }
            rulesObj[key] = std::move(arr);
        }
    }

    nlohmann::json out = {
        {"states", std::move(ledStates)},
    };
    if (!stateBlinksObj.empty()) {
        out["state_blinks"] = std::move(stateBlinksObj);
    }
    if (!rulesObj.empty()) {
        out["rules"] = std::move(rulesObj);
    }
    return out;
}

namespace {

const nlohmann::json* FindLedEntry(const nlohmann::json& obj, X52LedId ledId) {
    const std::string key(LedKeyName(ledId));
    if (obj.contains(key)) {
        return &obj[key];
    }
    if (ledId == X52LedId::ButtonInfo && obj.contains("clutch")) {
        return &obj["clutch"];
    }
    return nullptr;
}

} // namespace

ModeLedConfig ModeLedConfig::FromJson(const nlohmann::json& j) {
    ModeLedConfig modeCfg;
    if (j.contains("states") && j["states"].is_object()) {
        const auto& statesObj = j["states"];
        for (std::size_t i = 0; i < kLedCount; ++i) {
            const auto ledId = static_cast<X52LedId>(i);
            const nlohmann::json* entry = FindLedEntry(statesObj, ledId);
            if (entry != nullptr && entry->is_string()) {
                X52LedColor color = modeCfg.states[i];
                if (ParseLedColorName(entry->get<std::string>(), color)) {
                    modeCfg.states[i] = SanitizeLedColor(ledId, color);
                }
            }
        }
    }

    if (j.contains("state_blinks") && j["state_blinks"].is_object()) {
        const auto& blinksObj = j["state_blinks"];
        for (std::size_t i = 0; i < kLedCount; ++i) {
            const auto ledId = static_cast<X52LedId>(i);
            const nlohmann::json* entry = FindLedEntry(blinksObj, ledId);
            if (entry != nullptr && entry->is_boolean()) {
                modeCfg.stateBlinks[i] = entry->get<bool>();
            }
        }
    }

    if (j.contains("rules") && j["rules"].is_object()) {
        const auto& rulesObj = j["rules"];
        for (std::size_t i = 0; i < kLedCount; ++i) {
            const auto ledId = static_cast<X52LedId>(i);
            const nlohmann::json* entry = FindLedEntry(rulesObj, ledId);
            if (entry != nullptr && entry->is_array()) {
                for (const auto& item : *entry) {
                    if (item.is_object()) {
                        modeCfg.rules[i].push_back(LedRule::FromJson(item, ledId));
                    }
                }
            }
        }
    }
    return modeCfg;
}

nlohmann::json ModeActionConfig::ToJson() const {
    return nlohmann::json{
        {"description", description},
        {"enter_command", enterCommand},
        {"leave_command", leaveCommand},
    };
}

ModeActionConfig ModeActionConfig::FromJson(const nlohmann::json& j) {
    ModeActionConfig cfg;
    if (j.contains("description") && j["description"].is_string()) {
        cfg.description = j["description"].get<std::string>();
    }
    if (j.contains("enter_command") && j["enter_command"].is_string()) {
        cfg.enterCommand = j["enter_command"].get<std::string>();
    }
    if (j.contains("leave_command") && j["leave_command"].is_string()) {
        cfg.leaveCommand = j["leave_command"].get<std::string>();
    }
    return cfg;
}

std::array<X52LedColor, kLedCount> AircraftConfig::DefaultLedColors() {
    return x52::aircraft::DefaultLedColors();
}

std::array<ModeLedConfig, kModeCount> AircraftConfig::DefaultLedModes() {
    return {};
}

std::size_t AircraftConfig::ModeIndex(int mode) {
    return static_cast<std::size_t>(std::clamp(mode, 1, kModeCount) - 1);
}

ModeLedConfig& AircraftConfig::LedMode(int mode) {
    return ledModes[ModeIndex(mode)];
}

const ModeLedConfig& AircraftConfig::LedMode(int mode) const {
    return ledModes[ModeIndex(mode)];
}

ModeActionConfig& AircraftConfig::ModeAction(int mode) {
    return modeActions[ModeIndex(mode)];
}

const ModeActionConfig& AircraftConfig::ModeAction(int mode) const {
    return modeActions[ModeIndex(mode)];
}

const ButtonMapping* AircraftConfig::FindMapping(int button, int mode, bool shifted) const {
    for (const auto& entry : mappings) {
        if (entry.button == button && entry.mode == mode && entry.shifted == shifted) {
            return &entry;
        }
    }
    return nullptr;
}

nlohmann::json AircraftConfig::ToJson() const {
    nlohmann::json ledModesJson = nlohmann::json::object();
    nlohmann::json modeActionsJson = nlohmann::json::object();
    for (int mode = 1; mode <= kModeCount; ++mode) {
        const std::string modeKey = std::to_string(mode);
        ledModesJson[modeKey] = LedMode(mode).ToJson();
        modeActionsJson[modeKey] = ModeAction(mode).ToJson();
    }

    nlohmann::json mappingList = nlohmann::json::array();
    for (const auto& m : mappings) {
        mappingList.push_back(m.ToJson());
    }

    nlohmann::json ledsJson = {
        {"brightness", ledBrightness},
        {"modes", std::move(ledModesJson)},
    };

    return nlohmann::json{
        {"schema_version", schemaVersion},
        {"aircraft_relative_path", aircraftRelativePath},
        {"aircraft_name", aircraftName},
        {"mfd", {{"brightness", mfdBrightness}}},
        {"leds", std::move(ledsJson)},
        {"modes", std::move(modeActionsJson)},
        {"mappings", mappingList},
    };
}

AircraftConfig AircraftConfig::FromJson(const nlohmann::json& j) {
    AircraftConfig cfg;
    cfg.schemaVersion = j.value("schema_version", kConfigSchemaVersion);
    cfg.aircraftRelativePath = j.value("aircraft_relative_path", std::string{});
    cfg.aircraftName = j.value("aircraft_name", std::string{});

    if (j.contains("mfd") && j["mfd"].is_object()) {
        const int bri = j["mfd"].value("brightness", 100);
        cfg.mfdBrightness = static_cast<uint8_t>(std::clamp(bri, 0, static_cast<int>(kMaxBrightness)));
    }

    if (j.contains("leds") && j["leds"].is_object()) {
        const auto& ledsObj = j["leds"];
        const int bri = ledsObj.value("brightness", 100);
        cfg.ledBrightness = static_cast<uint8_t>(std::clamp(bri, 0, static_cast<int>(kMaxBrightness)));

        if (ledsObj.contains("modes") && ledsObj["modes"].is_object()) {
            const auto& modesObj = ledsObj["modes"];
            for (int mode = 1; mode <= kModeCount; ++mode) {
                const std::string modeKey = std::to_string(mode);
                if (modesObj.contains(modeKey) && modesObj[modeKey].is_object()) {
                    cfg.LedMode(mode) = ModeLedConfig::FromJson(modesObj[modeKey]);
                }
            }
        } else {
            // Legacy flat leds.states / leds.rules schema: apply states across modes
            // and place mode-unscoped rules into Mode 1.
            if (ledsObj.contains("states") && ledsObj["states"].is_object()) {
                std::array<X52LedColor, kLedCount> legacyStates = DefaultLedColors();
                for (std::size_t i = 0; i < kLedCount; ++i) {
                    const auto ledId = static_cast<X52LedId>(i);
                    const nlohmann::json* entry = FindLedEntry(ledsObj["states"], ledId);
                    if (entry != nullptr && entry->is_string()) {
                        X52LedColor color = legacyStates[i];
                        if (ParseLedColorName(entry->get<std::string>(), color)) {
                            legacyStates[i] = SanitizeLedColor(ledId, color);
                        }
                    }
                }
                for (int mode = 1; mode <= kModeCount; ++mode) {
                    cfg.LedMode(mode).states = legacyStates;
                }
            }

            if (ledsObj.contains("rules") && ledsObj["rules"].is_object()) {
                for (std::size_t i = 0; i < kLedCount; ++i) {
                    const auto ledId = static_cast<X52LedId>(i);
                    const nlohmann::json* entry = FindLedEntry(ledsObj["rules"], ledId);
                    if (entry != nullptr && entry->is_array()) {
                        for (const auto& item : *entry) {
                            if (!item.is_object()) {
                                continue;
                            }
                            int targetMode = 1;
                            if (item.contains("mode") && item["mode"].is_number_integer()) {
                                const int m = item["mode"].get<int>();
                                if (m >= 1 && m <= kModeCount) {
                                    targetMode = m;
                                }
                            }
                            cfg.LedMode(targetMode).rules[i].push_back(LedRule::FromJson(item, ledId));
                        }
                    }
                }
            }
        }
    }

    if (j.contains("modes") && j["modes"].is_object()) {
        const auto& modesObj = j["modes"];
        for (int mode = 1; mode <= kModeCount; ++mode) {
            const std::string modeKey = std::to_string(mode);
            if (modesObj.contains(modeKey) && modesObj[modeKey].is_object()) {
                cfg.ModeAction(mode) = ModeActionConfig::FromJson(modesObj[modeKey]);
            }
        }
    }

    if (j.contains("mappings") && j["mappings"].is_array()) {
        for (const auto& item : j["mappings"]) {
            if (item.is_object()) {
                cfg.mappings.push_back(ButtonMapping::FromJson(item));
            }
        }
    }

    return cfg;
}

std::string_view ClockSourceName(ClockSource source) {
    switch (source) {
    case ClockSource::System:    return "system";
    case ClockSource::Simulator: return "simulator";
    }
    return "system";
}

bool ParseClockSource(std::string_view name, ClockSource& outSource) {
    if (name == "system" || name == "System") {
        outSource = ClockSource::System;
        return true;
    }
    if (name == "simulator" || name == "Simulator") {
        outSource = ClockSource::Simulator;
        return true;
    }
    return false;
}

std::string_view ClockOffsetModeName(ClockOffsetMode mode) {
    switch (mode) {
    case ClockOffsetMode::Fixed:          return "fixed";
    case ClockOffsetMode::SimulatorLocal: return "simulator_local";
    }
    return "fixed";
}

bool ParseClockOffsetMode(std::string_view name, ClockOffsetMode& outMode) {
    if (name == "fixed" || name == "Fixed") {
        outMode = ClockOffsetMode::Fixed;
        return true;
    }
    if (name == "simulator_local" || name == "SimulatorLocal" || name == "local") {
        outMode = ClockOffsetMode::SimulatorLocal;
        return true;
    }
    return false;
}

std::string_view DateFormatName(X52DateFormat fmt) {
    switch (fmt) {
    case X52DateFormat::DDMMYY: return "DDMMYY";
    case X52DateFormat::MMDDYY: return "MMDDYY";
    case X52DateFormat::YYMMDD: return "YYMMDD";
    }
    return "MMDDYY";
}

bool ParseDateFormatName(std::string_view name, X52DateFormat& outFmt) {
    if (name == "DDMMYY" || name == "DD-MM-YY") {
        outFmt = X52DateFormat::DDMMYY;
        return true;
    }
    if (name == "MMDDYY" || name == "MM-DD-YY") {
        outFmt = X52DateFormat::MMDDYY;
        return true;
    }
    if (name == "YYMMDD" || name == "YY-MM-DD") {
        outFmt = X52DateFormat::YYMMDD;
        return true;
    }
    return false;
}

int SanitizeMouseRotationDegrees(int degrees) {
    switch (degrees) {
    case 90:
    case 180:
    case 270:
        return degrees;
    default:
        return 0;
    }
}

nlohmann::json GlobalSettings::ToJson() const {
    return nlohmann::json{
        {"schema_version", schemaVersion},
        {"button_info", {
            {"enabled", buttonInfoEnabled},
            {"latched", buttonInfoLatched},
        }},
        {"clock", {
            {"source", ClockSourceName(clockSource)},
            {"clock1_24h", clock1Is24h},
            {"clock2_mode", ClockOffsetModeName(clock2Mode)},
            {"clock2_offset_minutes", clock2OffsetMinutes},
            {"clock2_24h", clock2Is24h},
            {"clock3_mode", ClockOffsetModeName(clock3Mode)},
            {"clock3_offset_minutes", clock3OffsetMinutes},
            {"clock3_24h", clock3Is24h},
            {"date_format", DateFormatName(dateFormat)},
        }},
        {"mouse", {
            {"enabled", mouse.enabled},
            {"speed", std::clamp(mouse.speed, kMouseSpeedMin, kMouseSpeedMax)},
            {"deadzone", std::clamp(mouse.deadzone, kMouseDeadzoneMin, kMouseDeadzoneMax)},
            {"rotation_degrees", SanitizeMouseRotationDegrees(mouse.rotationDegrees)},
            {"invert_x", mouse.invertX},
            {"invert_y", mouse.invertY},
            {"invert_scroll", mouse.invertScroll},
            {"scroll_click_right_click", mouse.scrollClickRightClick},
        }},
    };
}

GlobalSettings GlobalSettings::FromJson(const nlohmann::json& j) {
    GlobalSettings s;
    s.schemaVersion = j.value("schema_version", kConfigSchemaVersion);

    const nlohmann::json* buttonInfoObj = nullptr;
    if (j.contains("button_info") && j["button_info"].is_object()) {
        buttonInfoObj = &j["button_info"];
    } else if (j.contains("clutch") && j["clutch"].is_object()) {
        buttonInfoObj = &j["clutch"];
    }
    if (buttonInfoObj != nullptr) {
        s.buttonInfoEnabled = buttonInfoObj->value("enabled", true);
        s.buttonInfoLatched = buttonInfoObj->value("latched", false);
    }

    if (j.contains("clock") && j["clock"].is_object()) {
        const auto& c = j["clock"];
        if (c.contains("source") && c["source"].is_string()) {
            ParseClockSource(c["source"].get<std::string>(), s.clockSource);
        }
        s.clock1Is24h = c.value("clock1_24h", true);
        if (c.contains("clock2_mode") && c["clock2_mode"].is_string()) {
            ParseClockOffsetMode(c["clock2_mode"].get<std::string>(), s.clock2Mode);
        }
        if (c.contains("clock2_offset_minutes") && c["clock2_offset_minutes"].is_number()) {
            s.clock2OffsetMinutes = std::clamp(c["clock2_offset_minutes"].get<int>(), -1440, 1440);
        }
        s.clock2Is24h = c.value("clock2_24h", true);
        if (c.contains("clock3_mode") && c["clock3_mode"].is_string()) {
            ParseClockOffsetMode(c["clock3_mode"].get<std::string>(), s.clock3Mode);
        }
        if (c.contains("clock3_offset_minutes") && c["clock3_offset_minutes"].is_number()) {
            s.clock3OffsetMinutes = std::clamp(c["clock3_offset_minutes"].get<int>(), -1440, 1440);
        }
        s.clock3Is24h = c.value("clock3_24h", true);
        if (c.contains("date_format") && c["date_format"].is_string()) {
            ParseDateFormatName(c["date_format"].get<std::string>(), s.dateFormat);
        }
    }

    if (j.contains("mouse") && j["mouse"].is_object()) {
        const auto& m = j["mouse"];
        s.mouse.enabled = m.value("enabled", true);
        s.mouse.speed = std::clamp(m.value("speed", kMouseSpeedDefault), kMouseSpeedMin, kMouseSpeedMax);
        s.mouse.deadzone = std::clamp(m.value("deadzone", kMouseDeadzoneDefault),
                                      kMouseDeadzoneMin,
                                      kMouseDeadzoneMax);
        s.mouse.rotationDegrees = SanitizeMouseRotationDegrees(m.value("rotation_degrees", 0));
        s.mouse.invertX = m.value("invert_x", false);
        s.mouse.invertY = m.value("invert_y", false);
        s.mouse.invertScroll = m.value("invert_scroll", false);
        s.mouse.scrollClickRightClick = m.value("scroll_click_right_click", true);
    }

    return s;
}

} // namespace x52::aircraft
