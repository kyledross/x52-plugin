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

#pragma once

#include "hardware/X52Protocol.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace x52::aircraft {

inline constexpr int kConfigSchemaVersion = 1;

/**
 * @brief Supported action behaviors for a mapped button.
 */
enum class MappingBehavior : uint8_t {
    CommandOnce = 0,
    CommandHold,
    SetDataRef,
    AdjustDataRef,
    AdjustDataRefWrap
};

std::string_view MappingBehaviorName(MappingBehavior behavior);
bool ParseMappingBehavior(std::string_view name, MappingBehavior& outBehavior);

/**
 * @brief Single entry in an aircraft's (button, mode, shifted) mapping matrix.
 */
struct ButtonMapping {
    int button = 0;
    int mode = 1;
    bool shifted = false;
    std::string description;
    MappingBehavior type = MappingBehavior::CommandOnce;
    std::string target;
    std::optional<double> value;
    std::optional<double> min;
    std::optional<double> max;

    nlohmann::json ToJson() const;
    static ButtonMapping FromJson(const nlohmann::json& j);
};

/**
 * @brief Comparison operators for dataref-driven LED rules.
 */
enum class LedCompareOp : uint8_t {
    Eq = 0,
    Ne,
    Gt,
    Ge,
    Lt,
    Le
};

std::string_view LedCompareOpName(LedCompareOp op);
bool ParseLedCompareOp(std::string_view name, LedCompareOp& outOp);

/**
 * @brief Default per-LED static colors for a mode.
 */
std::array<X52LedColor, kLedCount> DefaultLedColors();

/**
 * @brief Single ordered dataref condition controlling an LED's color/blink state.
 */
struct LedRule {
    std::string dataref;
    LedCompareOp op = LedCompareOp::Eq;
    double value = 1.0;
    X52LedColor color = X52LedColor::Green;
    bool blink = false;

    nlohmann::json ToJson(X52LedId ledId) const;
    static LedRule FromJson(const nlohmann::json& j, X52LedId ledId);
};

/**
 * @brief Per-mode LED static defaults and dataref-driven rules.
 */
struct ModeLedConfig {
    std::array<X52LedColor, kLedCount> states = DefaultLedColors();
    std::array<bool, kLedCount> stateBlinks{};
    std::array<std::vector<LedRule>, kLedCount> rules{};

    nlohmann::json ToJson() const;
    static ModeLedConfig FromJson(const nlohmann::json& j);
};

/**
 * @brief Per-mode one-off X-Plane commands triggered when entering or leaving a mode.
 */
struct ModeActionConfig {
    std::string description;
    std::string enterCommand;
    std::string leaveCommand;

    nlohmann::json ToJson() const;
    static ModeActionConfig FromJson(const nlohmann::json& j);
};

/**
 * @brief Per-aircraft configuration stored in mappings/<id>.json.
 */
struct AircraftConfig {
    int schemaVersion = kConfigSchemaVersion;
    std::string aircraftRelativePath;
    std::string aircraftName;
    uint8_t mfdBrightness = 100;
    uint8_t ledBrightness = 100;
    std::array<ModeLedConfig, kModeCount> ledModes = DefaultLedModes();
    std::array<ModeActionConfig, kModeCount> modeActions{};
    std::vector<ButtonMapping> mappings;

    static std::array<X52LedColor, kLedCount> DefaultLedColors();
    static std::array<ModeLedConfig, kModeCount> DefaultLedModes();
    static std::size_t ModeIndex(int mode);

    ModeLedConfig& LedMode(int mode);
    const ModeLedConfig& LedMode(int mode) const;
    ModeActionConfig& ModeAction(int mode);
    const ModeActionConfig& ModeAction(int mode) const;

    const ButtonMapping* FindMapping(int button, int mode, bool shifted) const;
    nlohmann::json ToJson() const;
    static AircraftConfig FromJson(const nlohmann::json& j);
};

/**
 * @brief Source of time/date used when synchronizing the X52 Pro MFD clock.
 */
enum class ClockSource : uint8_t {
    System = 0,
    Simulator
};

std::string_view ClockSourceName(ClockSource source);
bool ParseClockSource(std::string_view name, ClockSource& outSource);

/**
 * @brief Mode for calculating MFD Clock 2 and Clock 3 offsets relative to Clock 1.
 */
enum class ClockOffsetMode : uint8_t {
    Fixed = 0,
    SimulatorLocal
};

std::string_view ClockOffsetModeName(ClockOffsetMode mode);
bool ParseClockOffsetMode(std::string_view name, ClockOffsetMode& outMode);

std::string_view DateFormatName(X52DateFormat fmt);
bool ParseDateFormatName(std::string_view name, X52DateFormat& outFmt);

inline constexpr int kMouseSpeedMin = 1;
inline constexpr int kMouseSpeedMax = 100;
inline constexpr int kMouseSpeedDefault = 20;
inline constexpr int kMouseDeadzoneMin = 0;
inline constexpr int kMouseDeadzoneMax = 4;
inline constexpr int kMouseDeadzoneDefault = 1;

/**
 * @brief Throttle ministick mouse emulation preferences.
 */
struct MouseSettings {
    bool enabled = true;
    int speed = kMouseSpeedDefault;
    int deadzone = kMouseDeadzoneDefault;
    int rotationDegrees = 0;
    bool invertX = false;
    bool invertY = false;
    bool invertScroll = false;
    bool scrollClickRightClick = true;
};

int SanitizeMouseRotationDegrees(int degrees);

/**
 * @brief Global plugin preferences stored in settings.json.
 */
struct GlobalSettings {
    int schemaVersion = kConfigSchemaVersion;
    bool buttonInfoEnabled = true;
    bool buttonInfoLatched = false;
    ClockSource clockSource = ClockSource::System;
    bool clock1Is24h = true;
    ClockOffsetMode clock2Mode = ClockOffsetMode::Fixed;
    int clock2OffsetMinutes = 0;
    bool clock2Is24h = true;
    ClockOffsetMode clock3Mode = ClockOffsetMode::Fixed;
    int clock3OffsetMinutes = 0;
    bool clock3Is24h = true;
    X52DateFormat dateFormat = X52DateFormat::MMDDYY;
    MouseSettings mouse{};

    nlohmann::json ToJson() const;
    static GlobalSettings FromJson(const nlohmann::json& j);
};

} // namespace x52::aircraft
