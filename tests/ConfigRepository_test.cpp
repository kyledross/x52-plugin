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

#include "aircraft/ConfigRepository.h"
#include "MockXPlaneApi.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>

namespace x52::aircraft {
namespace {

class ConfigRepositoryTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        m_tempDir = std::filesystem::temp_directory_path() /
                    ("x52plugin_test_" + std::to_string(unique));
        std::filesystem::create_directories(m_tempDir);
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(m_tempDir, ec);
    }

    std::filesystem::path m_tempDir;
};

TEST_F(ConfigRepositoryTest, CreatesStubAndReloadsAircraftConfig) {
    ConfigRepository repo(m_tempDir);

    const std::string relPath = "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf";
    AircraftConfig cfg = repo.LoadOrCreateAircraft(relPath, "Cessna Skyhawk");

    EXPECT_EQ(cfg.aircraftRelativePath, relPath);
    EXPECT_EQ(cfg.aircraftName, "Cessna Skyhawk");
    EXPECT_TRUE(cfg.mappings.empty());
    EXPECT_TRUE(std::filesystem::exists(repo.MappingsDir()));

    cfg.mfdBrightness = 77;
    cfg.ledBrightness = 55;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Amber;
    cfg.LedMode(2).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Red;
    cfg.mappings.push_back(ButtonMapping{
        .button = 8,
        .mode = 2,
        .shifted = true,
        .description = "Gear Toggle",
        .type = MappingBehavior::CommandOnce,
        .target = "sim/flight_controls/landing_gear_toggle",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    cfg.mappings.push_back(ButtonMapping{
        .button = 10,
        .mode = 1,
        .shifted = false,
        .description = "HDG Bug",
        .type = MappingBehavior::AdjustDataRef,
        .target = "sim/cockpit/autopilot/heading_mag",
        .value = 1.0,
        .min = 0.0,
        .max = 359.0,
    });
    ASSERT_TRUE(repo.SaveAircraft(cfg));

    const AircraftConfig reloaded = repo.LoadOrCreateAircraft(relPath, "Cessna Skyhawk");
    EXPECT_EQ(reloaded.mfdBrightness, 77);
    EXPECT_EQ(reloaded.ledBrightness, 55);
    EXPECT_EQ(reloaded.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Amber);
    EXPECT_EQ(reloaded.LedMode(2).states[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Red);
    EXPECT_EQ(reloaded.LedMode(3).states[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Green);
    ASSERT_EQ(reloaded.mappings.size(), 2u);

    const ButtonMapping* found = reloaded.FindMapping(10, 1, false);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->type, MappingBehavior::AdjustDataRef);
    ASSERT_TRUE(found->value.has_value());
    EXPECT_DOUBLE_EQ(*found->value, 1.0);
    ASSERT_TRUE(found->min.has_value());
    EXPECT_DOUBLE_EQ(*found->min, 0.0);
    ASSERT_TRUE(found->max.has_value());
    EXPECT_DOUBLE_EQ(*found->max, 359.0);
}

TEST_F(ConfigRepositoryTest, HandlesFilenameCollisionsForSameUiName) {
    ConfigRepository repo(m_tempDir);

    const std::string path1 = "Aircraft/Addons/A/F16.acf";
    const std::string path2 = "Aircraft/Addons/B/F16.acf";

    auto cfg1 = repo.LoadOrCreateAircraft(path1, "F-16C");
    cfg1.mfdBrightness = 40;
    ASSERT_TRUE(repo.SaveAircraft(cfg1));

    auto cfg2 = repo.LoadOrCreateAircraft(path2, "F-16C");
    cfg2.mfdBrightness = 90;
    ASSERT_TRUE(repo.SaveAircraft(cfg2));

    const auto list = repo.ListSavedAircraft();
    ASSERT_EQ(list.size(), 2u);
    EXPECT_NE(list[0].filename, list[1].filename);

    EXPECT_EQ(repo.LoadOrCreateAircraft(path1, "F-16C").mfdBrightness, 40);
    EXPECT_EQ(repo.LoadOrCreateAircraft(path2, "F-16C").mfdBrightness, 90);
}

TEST_F(ConfigRepositoryTest, CopiesMappingsFromAnotherAircraft) {
    ConfigRepository repo(m_tempDir);

    const std::string srcPath = "Aircraft/C172.acf";
    const std::string dstPath = "Aircraft/C182.acf";

    auto src = repo.LoadOrCreateAircraft(srcPath, "C172");
    src.mfdBrightness = 33;
    src.LedMode(1).states[static_cast<std::size_t>(X52LedId::ButtonInfo)] = X52LedColor::Red;
    src.LedMode(3).states[static_cast<std::size_t>(X52LedId::ButtonInfo)] = X52LedColor::Amber;
    src.mappings.push_back(ButtonMapping{
        .button = 2,
        .mode = 1,
        .shifted = false,
        .description = "Flaps Down",
        .type = MappingBehavior::CommandOnce,
        .target = "sim/flight_controls/flaps_down",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    ASSERT_TRUE(repo.SaveAircraft(src));

    auto dst = repo.LoadOrCreateAircraft(dstPath, "C182");
    dst.mfdBrightness = 111;

    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, false));
    EXPECT_EQ(dst.aircraftRelativePath, dstPath);
    EXPECT_EQ(dst.aircraftName, "C182");
    EXPECT_EQ(dst.mfdBrightness, 111); // lighting preserved when includeLighting=false
    ASSERT_EQ(dst.mappings.size(), 1u);
    EXPECT_EQ(dst.mappings[0].target, "sim/flight_controls/flaps_down");

    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, true));
    EXPECT_EQ(dst.mfdBrightness, 33);
    EXPECT_EQ(dst.LedMode(1).states[static_cast<std::size_t>(X52LedId::ButtonInfo)], X52LedColor::Red);
    EXPECT_EQ(dst.LedMode(3).states[static_cast<std::size_t>(X52LedId::ButtonInfo)], X52LedColor::Amber);
}

TEST_F(ConfigRepositoryTest, LoadsAndSavesGlobalSettings) {
    ConfigRepository repo(m_tempDir);

    GlobalSettings settings = repo.LoadGlobalSettings();
    EXPECT_TRUE(settings.buttonInfoEnabled);
    EXPECT_FALSE(settings.buttonInfoLatched);
    EXPECT_EQ(settings.clockSource, ClockSource::System);

    settings.buttonInfoLatched = true;
    settings.clockSource = ClockSource::Simulator;
    settings.clock2OffsetMinutes = -300;
    settings.dateFormat = X52DateFormat::YYMMDD;
    ASSERT_TRUE(repo.SaveGlobalSettings(settings));

    const GlobalSettings reloaded = repo.LoadGlobalSettings();
    EXPECT_TRUE(reloaded.buttonInfoLatched);
    EXPECT_EQ(reloaded.clockSource, ClockSource::Simulator);
    EXPECT_EQ(reloaded.clock2OffsetMinutes, -300);
    EXPECT_EQ(reloaded.dateFormat, X52DateFormat::YYMMDD);
}

TEST_F(ConfigRepositoryTest, RoundTripsAdjustDataRefWithWrap) {
    ConfigRepository repo(m_tempDir);
    const std::string relPath = "Aircraft/WrapTest.acf";
    AircraftConfig cfg = repo.LoadOrCreateAircraft(relPath, "Wrap Test");
    cfg.mappings.push_back(ButtonMapping{
        .button = 16,
        .mode = 1,
        .shifted = false,
        .description = "HDG Wrap",
        .type = MappingBehavior::AdjustDataRefWrap,
        .target = "sim/cockpit/autopilot/heading_mag",
        .value = 1.0,
        .min = 0.0,
        .max = 359.0,
    });
    ASSERT_TRUE(repo.SaveAircraft(cfg));

    const AircraftConfig reloaded = repo.LoadOrCreateAircraft(relPath, "Wrap Test");
    const ButtonMapping* found = reloaded.FindMapping(16, 1, false);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->type, MappingBehavior::AdjustDataRefWrap);
}

TEST_F(ConfigRepositoryTest, RoundTripsLedRulesAndCopiesThemWithLighting) {
    ConfigRepository repo(m_tempDir);
    const std::string srcPath = "Aircraft/LedSrc.acf";
    const std::string dstPath = "Aircraft/LedDst.acf";

    AircraftConfig cfg = repo.LoadOrCreateAircraft(srcPath, "LED Source");
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Red;
    cfg.LedMode(2).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Amber;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)] = {
        LedRule{
            .dataref = "sim/cockpit2/autopilot/servos_on",
            .op = LedCompareOp::Ge,
            .value = 1.0,
            .color = X52LedColor::Green,
            .blink = false,
        },
        LedRule{
            .dataref = "sim/cockpit2/annunciators/master_warning",
            .op = LedCompareOp::Ne,
            .value = 0.0,
            .color = X52LedColor::Amber,
            .blink = true,
        },
    };
    cfg.LedMode(2).rules[static_cast<std::size_t>(X52LedId::FireA)] = {
        LedRule{
            .dataref = "sim/cockpit2/switches/landing_lights_on",
            .op = LedCompareOp::Eq,
            .value = 1.0,
            .color = X52LedColor::Green,
            .blink = false,
        },
    };
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::Fire)] = {
        LedRule{
            .dataref = "sim/test/armed",
            .op = LedCompareOp::Eq,
            .value = 1.0,
            .color = X52LedColor::Red, // Single-color LED must sanitize to On
            .blink = false,
        },
    };
    ASSERT_TRUE(repo.SaveAircraft(cfg));

    const AircraftConfig reloaded = repo.LoadOrCreateAircraft(srcPath, "LED Source");
    EXPECT_EQ(reloaded.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Red);
    EXPECT_EQ(reloaded.LedMode(2).states[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Amber);
    ASSERT_EQ(reloaded.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)].size(), 2u);
    const auto& r0 = reloaded.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)][0];
    EXPECT_EQ(r0.dataref, "sim/cockpit2/autopilot/servos_on");
    EXPECT_EQ(r0.op, LedCompareOp::Ge);
    EXPECT_DOUBLE_EQ(r0.value, 1.0);
    EXPECT_EQ(r0.color, X52LedColor::Green);
    EXPECT_FALSE(r0.blink);

    const auto& r1 = reloaded.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)][1];
    EXPECT_EQ(r1.op, LedCompareOp::Ne);
    EXPECT_EQ(r1.color, X52LedColor::Amber);
    EXPECT_TRUE(r1.blink);

    ASSERT_EQ(reloaded.LedMode(2).rules[static_cast<std::size_t>(X52LedId::FireA)].size(), 1u);
    EXPECT_EQ(reloaded.LedMode(2).rules[static_cast<std::size_t>(X52LedId::FireA)][0].dataref,
              "sim/cockpit2/switches/landing_lights_on");
    EXPECT_TRUE(reloaded.LedMode(3).rules[static_cast<std::size_t>(X52LedId::FireA)].empty());

    ASSERT_EQ(reloaded.LedMode(1).rules[static_cast<std::size_t>(X52LedId::Fire)].size(), 1u);
    EXPECT_EQ(reloaded.LedMode(1).rules[static_cast<std::size_t>(X52LedId::Fire)][0].color, X52LedColor::On);

    AircraftConfig dst = repo.LoadOrCreateAircraft(dstPath, "LED Dest");
    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, false));
    EXPECT_TRUE(dst.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)].empty());

    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, true));
    ASSERT_EQ(dst.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)].size(), 2u);
    ASSERT_EQ(dst.LedMode(2).rules[static_cast<std::size_t>(X52LedId::FireA)].size(), 1u);
}

TEST_F(ConfigRepositoryTest, MigratesLegacyLedStatesAndRulesFromJson) {
    const nlohmann::json legacy = {
        {"schema_version", 1},
        {"aircraft_relative_path", "Aircraft/Legacy.acf"},
        {"aircraft_name", "Legacy Plane"},
        {"mfd", {{"brightness", 80}}},
        {"leds", {
            {"brightness", 45},
            {"states", {
                {"fire", "off"},
                {"fire_a", "amber"},
            }},
            {"rules", {
                {"fire_b", nlohmann::json::array({
                    {
                        {"dataref", "sim/test/unscoped"},
                        {"op", "=="},
                        {"value", 1},
                        {"color", "green"},
                        {"mode", nullptr},
                        {"blink", false},
                    },
                    {
                        {"dataref", "sim/test/mode2"},
                        {"op", "=="},
                        {"value", 1},
                        {"color", "red"},
                        {"mode", 2},
                        {"blink", true},
                    },
                    {
                        {"dataref", "sim/test/mode3"},
                        {"op", "!="},
                        {"value", 0},
                        {"color", "amber"},
                        {"mode", 3},
                        {"blink", false},
                    },
                    {
                        {"dataref", "sim/test/no_mode_key"},
                        {"op", ">"},
                        {"value", 0.5},
                        {"color", "red"},
                        {"blink", false},
                    },
                })},
            }},
        }},
        {"mappings", nlohmann::json::array()},
    };

    const AircraftConfig cfg = AircraftConfig::FromJson(legacy);
    EXPECT_EQ(cfg.ledBrightness, 45);
    for (int mode = 1; mode <= kModeCount; ++mode) {
        EXPECT_EQ(cfg.LedMode(mode).states[static_cast<std::size_t>(X52LedId::Fire)], X52LedColor::Off);
        EXPECT_EQ(cfg.LedMode(mode).states[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Amber);
    }

    const auto& m1Rules = cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireB)];
    ASSERT_EQ(m1Rules.size(), 2u);
    EXPECT_EQ(m1Rules[0].dataref, "sim/test/unscoped");
    EXPECT_EQ(m1Rules[1].dataref, "sim/test/no_mode_key");

    const auto& m2Rules = cfg.LedMode(2).rules[static_cast<std::size_t>(X52LedId::FireB)];
    ASSERT_EQ(m2Rules.size(), 1u);
    EXPECT_EQ(m2Rules[0].dataref, "sim/test/mode2");
    EXPECT_TRUE(m2Rules[0].blink);

    const auto& m3Rules = cfg.LedMode(3).rules[static_cast<std::size_t>(X52LedId::FireB)];
    ASSERT_EQ(m3Rules.size(), 1u);
    EXPECT_EQ(m3Rules[0].dataref, "sim/test/mode3");
    EXPECT_EQ(m3Rules[0].op, LedCompareOp::Ne);

    const nlohmann::json serialized = cfg.ToJson();
    ASSERT_TRUE(serialized["leds"].contains("modes"));
    EXPECT_FALSE(serialized["leds"].contains("states"));
    EXPECT_FALSE(serialized["leds"].contains("rules"));
    EXPECT_EQ(serialized["leds"]["modes"]["1"]["rules"]["fire_b"].size(), 2u);
    EXPECT_FALSE(serialized["leds"]["modes"]["1"]["rules"]["fire_b"][0].contains("mode"));
    EXPECT_EQ(serialized["leds"]["modes"]["2"]["rules"]["fire_b"].size(), 1u);
    EXPECT_EQ(serialized["leds"]["modes"]["3"]["rules"]["fire_b"].size(), 1u);
}

TEST_F(ConfigRepositoryTest, LogsCorruptJsonWithoutCreatingDuplicateHashedStub) {
    ::testing::NiceMock<x52::testing::MockXPlaneApi> xp;
    ConfigRepository repo(m_tempDir, &xp);

    std::filesystem::create_directories(repo.MappingsDir());
    const auto brokenFile = repo.MappingsDir() / "Cessna_Skyhawk.json";
    {
        std::ofstream out(brokenFile, std::ios::binary);
        out << "{ invalid json ";
    }

    EXPECT_CALL(xp, LogError(::testing::_)).Times(::testing::AtLeast(1));
    const AircraftConfig fallback = repo.LoadOrCreateAircraft(
        "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf",
        "Cessna Skyhawk");

    EXPECT_EQ(fallback.aircraftName, "Cessna Skyhawk");
    EXPECT_TRUE(fallback.mappings.empty());

    std::size_t fileCount = 0;
    for (const auto& entry : std::filesystem::directory_iterator(repo.MappingsDir())) {
        if (entry.is_regular_file()) {
            ++fileCount;
        }
    }
    EXPECT_EQ(fileCount, 1u);
}

TEST_F(ConfigRepositoryTest, PersistsMouseSettingsAndPreservesDefaultsWhenMissing) {
    // Backward compatibility: legacy settings.json without a "mouse" section loads defaults.
    const auto legacy = GlobalSettings::FromJson(nlohmann::json{
        {"schema_version", 1},
        {"clutch", {{"enabled", false}, {"latched", true}}},
    });
    EXPECT_FALSE(legacy.buttonInfoEnabled);
    EXPECT_TRUE(legacy.buttonInfoLatched);
    EXPECT_TRUE(legacy.ToJson().contains("button_info"));
    EXPECT_FALSE(legacy.ToJson().contains("clutch"));
    EXPECT_FALSE(legacy.ToJson()["button_info"]["enabled"].get<bool>());
    EXPECT_TRUE(legacy.ToJson()["button_info"]["latched"].get<bool>());
    EXPECT_TRUE(legacy.mouse.enabled);
    EXPECT_EQ(legacy.mouse.speed, kMouseSpeedDefault);
    EXPECT_EQ(legacy.mouse.deadzone, kMouseDeadzoneDefault);
    EXPECT_EQ(legacy.mouse.rotationDegrees, 0);
    EXPECT_FALSE(legacy.mouse.invertX);
    EXPECT_FALSE(legacy.mouse.invertY);
    EXPECT_FALSE(legacy.mouse.invertScroll);
    EXPECT_TRUE(legacy.mouse.scrollClickRightClick);

    ConfigRepository repo(m_tempDir);
    GlobalSettings settings{};
    settings.mouse.enabled = false;
    settings.mouse.speed = 82;
    settings.mouse.deadzone = 2;
    settings.mouse.rotationDegrees = 270;
    settings.mouse.invertX = true;
    settings.mouse.invertY = true;
    settings.mouse.invertScroll = true;
    settings.mouse.scrollClickRightClick = false;
    ASSERT_TRUE(repo.SaveGlobalSettings(settings));

    const GlobalSettings reloaded = repo.LoadGlobalSettings();
    EXPECT_FALSE(reloaded.mouse.enabled);
    EXPECT_EQ(reloaded.mouse.speed, 82);
    EXPECT_EQ(reloaded.mouse.deadzone, 2);
    EXPECT_EQ(reloaded.mouse.rotationDegrees, 270);
    EXPECT_TRUE(reloaded.mouse.invertX);
    EXPECT_TRUE(reloaded.mouse.invertY);
    EXPECT_TRUE(reloaded.mouse.invertScroll);
    EXPECT_FALSE(reloaded.mouse.scrollClickRightClick);
}

TEST_F(ConfigRepositoryTest, PersistsClockOffsetModesAndDefaultsLegacySettingsToFixed) {
    const auto legacy = GlobalSettings::FromJson(nlohmann::json{
        {"schema_version", 1},
        {"clock", {
            {"source", "simulator"},
            {"clock1_24h", true},
            {"clock2_offset_minutes", -300},
            {"clock2_24h", false},
            {"clock3_offset_minutes", 120},
            {"clock3_24h", true},
            {"date_format", "DDMMYY"},
        }},
    });
    EXPECT_EQ(legacy.clock2Mode, ClockOffsetMode::Fixed);
    EXPECT_EQ(legacy.clock2OffsetMinutes, -300);
    EXPECT_EQ(legacy.clock3Mode, ClockOffsetMode::Fixed);
    EXPECT_EQ(legacy.clock3OffsetMinutes, 120);

    ConfigRepository repo(m_tempDir);
    GlobalSettings settings{};
    settings.clockSource = ClockSource::Simulator;
    settings.clock2Mode = ClockOffsetMode::SimulatorLocal;
    settings.clock2OffsetMinutes = -300;
    settings.clock3Mode = ClockOffsetMode::SimulatorLocal;
    settings.clock3OffsetMinutes = 60;
    ASSERT_TRUE(repo.SaveGlobalSettings(settings));

    const GlobalSettings reloaded = repo.LoadGlobalSettings();
    EXPECT_EQ(reloaded.clock2Mode, ClockOffsetMode::SimulatorLocal);
    EXPECT_EQ(reloaded.clock2OffsetMinutes, -300);
    EXPECT_EQ(reloaded.clock3Mode, ClockOffsetMode::SimulatorLocal);
    EXPECT_EQ(reloaded.clock3OffsetMinutes, 60);
}

TEST_F(ConfigRepositoryTest, RoundTripsModeActionsAndPreservesLegacyCompatibility) {
    // Legacy JSON without "modes" should default all mode actions to empty strings.
    const auto legacy = AircraftConfig::FromJson(nlohmann::json{
        {"schema_version", 1},
        {"aircraft_relative_path", "Aircraft/Legacy.acf"},
        {"aircraft_name", "Legacy"},
    });
    for (int mode = 1; mode <= kModeCount; ++mode) {
        EXPECT_TRUE(legacy.ModeAction(mode).description.empty());
        EXPECT_TRUE(legacy.ModeAction(mode).enterCommand.empty());
        EXPECT_TRUE(legacy.ModeAction(mode).leaveCommand.empty());
    }

    ConfigRepository repo(m_tempDir);
    const std::string srcPath = "Aircraft/ModeSrc.acf";
    const std::string dstPath = "Aircraft/ModeDst.acf";

    auto src = repo.LoadOrCreateAircraft(srcPath, "Mode Source");
    src.ModeAction(1).description = "Takeoff";
    src.ModeAction(1).enterCommand = "sim/mode1/enter";
    src.ModeAction(1).leaveCommand = "sim/mode1/leave";
    src.ModeAction(2).description = "Cruise / Autopilot";
    src.ModeAction(2).enterCommand = "sim/mode2/enter";
    src.ModeAction(3).leaveCommand = "sim/mode3/leave";
    ASSERT_TRUE(repo.SaveAircraft(src));

    const auto reloaded = repo.LoadOrCreateAircraft(srcPath, "Mode Source");
    EXPECT_EQ(reloaded.ModeAction(1).description, "Takeoff");
    EXPECT_EQ(reloaded.ModeAction(1).enterCommand, "sim/mode1/enter");
    EXPECT_EQ(reloaded.ModeAction(1).leaveCommand, "sim/mode1/leave");
    EXPECT_EQ(reloaded.ModeAction(2).description, "Cruise / Autopilot");
    EXPECT_EQ(reloaded.ModeAction(2).enterCommand, "sim/mode2/enter");
    EXPECT_TRUE(reloaded.ModeAction(2).leaveCommand.empty());
    EXPECT_TRUE(reloaded.ModeAction(3).description.empty());
    EXPECT_TRUE(reloaded.ModeAction(3).enterCommand.empty());
    EXPECT_EQ(reloaded.ModeAction(3).leaveCommand, "sim/mode3/leave");

    auto dst = repo.LoadOrCreateAircraft(dstPath, "Mode Dest");
    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, false));
    EXPECT_EQ(dst.ModeAction(1).description, "Takeoff");
    EXPECT_EQ(dst.ModeAction(1).enterCommand, "sim/mode1/enter");
    EXPECT_EQ(dst.ModeAction(1).leaveCommand, "sim/mode1/leave");
    EXPECT_EQ(dst.ModeAction(2).description, "Cruise / Autopilot");
    EXPECT_EQ(dst.ModeAction(2).enterCommand, "sim/mode2/enter");
    EXPECT_TRUE(dst.ModeAction(3).description.empty());
    EXPECT_EQ(dst.ModeAction(3).leaveCommand, "sim/mode3/leave");
}

TEST_F(ConfigRepositoryTest, LoadsLegacyClutchLedKeysAsButtonInfo) {
    const auto idx = static_cast<std::size_t>(X52LedId::ButtonInfo);

    // Per-mode schema with legacy "clutch" LED state and rule
    const auto perMode = AircraftConfig::FromJson(nlohmann::json{
        {"schema_version", 1},
        {"aircraft_relative_path", "Aircraft/LegacyPerMode.acf"},
        {"aircraft_name", "Legacy PerMode"},
        {"leds", {
            {"brightness", 90},
            {"modes", {
                {"1", {
                    {"states", {{"clutch", "amber"}}},
                    {"rules", {{"clutch", {
                        {{"dataref", "sim/test/flag"}, {"op", "=="}, {"value", 1}, {"color", "red"}, {"blink", true}},
                    }}}},
                }},
            }},
        }},
    });
    EXPECT_EQ(perMode.LedMode(1).states[idx], X52LedColor::Amber);
    ASSERT_EQ(perMode.LedMode(1).rules[idx].size(), 1u);
    EXPECT_EQ(perMode.LedMode(1).rules[idx][0].color, X52LedColor::Red);
    EXPECT_TRUE(perMode.LedMode(1).rules[idx][0].blink);

    const auto serialized = perMode.ToJson();
    EXPECT_EQ(serialized["leds"]["modes"]["1"]["states"]["button_info"], "amber");
    EXPECT_FALSE(serialized["leds"]["modes"]["1"]["states"].contains("clutch"));
    ASSERT_TRUE(serialized["leds"]["modes"]["1"]["rules"].contains("button_info"));
    EXPECT_FALSE(serialized["leds"]["modes"]["1"]["rules"].contains("clutch"));

    // Legacy flat schema with "clutch" LED state and rule
    const auto flat = AircraftConfig::FromJson(nlohmann::json{
        {"schema_version", 1},
        {"aircraft_relative_path", "Aircraft/LegacyFlat.acf"},
        {"aircraft_name", "Legacy Flat"},
        {"leds", {
            {"states", {{"clutch", "red"}}},
            {"rules", {{"clutch", {
                {{"mode", 2}, {"dataref", "sim/test/flag"}, {"op", ">"}, {"value", 0}, {"color", "amber"}, {"blink", false}},
            }}}},
        }},
    });
    EXPECT_EQ(flat.LedMode(1).states[idx], X52LedColor::Red);
    EXPECT_EQ(flat.LedMode(2).states[idx], X52LedColor::Red);
    ASSERT_EQ(flat.LedMode(2).rules[idx].size(), 1u);
    EXPECT_EQ(flat.LedMode(2).rules[idx][0].color, X52LedColor::Amber);
}

TEST_F(ConfigRepositoryTest, CopyMappingsReplacesAllModesMappingsModeActionsAndOptionalLighting) {
    ConfigRepository repo(m_tempDir);
    const std::string srcPath = "Aircraft/Laminar Research/Cirrus SR22/Cirrus SR22.acf";
    const std::string dstPath = "Aircraft/Laminar Research/Cirrus Vision SF50/CirrusSF50.acf";

    auto src = repo.LoadOrCreateAircraft(srcPath, "Cirrus SR-22");
    src.mfdBrightness = 78;
    src.ledBrightness = 26;
    src.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Amber;
    src.LedMode(3).states[static_cast<std::size_t>(X52LedId::T1T2)] = X52LedColor::Off;
    src.LedMode(3).rules[static_cast<std::size_t>(X52LedId::T1T2)] = {
        LedRule{
            .dataref = "sim/cockpit/electrical/nav_lights_on",
            .op = LedCompareOp::Eq,
            .value = 1.0,
            .color = X52LedColor::Green,
            .blink = false,
        },
    };
    src.ModeAction(1).enterCommand = "";
    src.ModeAction(1).leaveCommand = "";
    src.ModeAction(2).enterCommand = "sim/mode2/enter";
    src.ModeAction(2).leaveCommand = "sim/mode2/leave";
    src.ModeAction(3).enterCommand = "sim/view/quick_look_4";
    src.ModeAction(3).leaveCommand = "sim/view/quick_look_4";
    src.mappings = {
        ButtonMapping{
            .button = 6,
            .mode = 1,
            .shifted = false,
            .description = "Brake",
            .type = MappingBehavior::CommandHold,
            .target = "diffbrakeplugin/braking/hold_brakes_progressive_abs",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
        ButtonMapping{
            .button = 6,
            .mode = 1,
            .shifted = true,
            .description = "Parking brake toggle",
            .type = MappingBehavior::CommandOnce,
            .target = "sim/flight_controls/park_brake_toggle",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
        ButtonMapping{
            .button = 3,
            .mode = 2,
            .shifted = false,
            .description = "Mode 2 Action",
            .type = MappingBehavior::CommandOnce,
            .target = "sim/mode2/action",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
        ButtonMapping{
            .button = 8,
            .mode = 3,
            .shifted = false,
            .description = "NAV Light On",
            .type = MappingBehavior::CommandOnce,
            .target = "sim/lights/nav_lights_on",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
    };
    ASSERT_TRUE(repo.SaveAircraft(src));

    auto dst = repo.LoadOrCreateAircraft(dstPath, "Cirrus Vision SF50");
    dst.mfdBrightness = 59;
    dst.ledBrightness = 34;
    dst.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Green;
    dst.LedMode(3).states[static_cast<std::size_t>(X52LedId::T1T2)] = X52LedColor::Red;
    dst.ModeAction(1).enterCommand = "sim/old/mode1_enter";
    dst.ModeAction(3).enterCommand = "sim/view/quick_look_1";
    dst.ModeAction(3).leaveCommand = "sim/view/quick_look_1";
    dst.mappings = {
        ButtonMapping{
            .button = 0,
            .mode = 1,
            .shifted = false,
            .description = "Old Trigger Brake",
            .type = MappingBehavior::CommandHold,
            .target = "sim/flight_controls/brakes_regular",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
        ButtonMapping{
            .button = 12,
            .mode = 1,
            .shifted = false,
            .description = "Gear up",
            .type = MappingBehavior::CommandOnce,
            .target = "sim/flight_controls/landing_gear_up",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
    };
    ASSERT_TRUE(repo.SaveAircraft(dst));

    // Copy without lighting: all mappings and mode actions replaced; lighting preserved
    AircraftConfig withoutLighting = dst;
    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, withoutLighting, false));
    EXPECT_EQ(withoutLighting.aircraftRelativePath, dstPath);
    EXPECT_EQ(withoutLighting.aircraftName, "Cirrus Vision SF50");
    EXPECT_EQ(withoutLighting.mappings.size(), 4u);
    EXPECT_EQ(withoutLighting.FindMapping(0, 1, false), nullptr);
    EXPECT_EQ(withoutLighting.FindMapping(12, 1, false), nullptr);
    ASSERT_NE(withoutLighting.FindMapping(6, 1, false), nullptr);
    EXPECT_EQ(withoutLighting.FindMapping(6, 1, false)->target,
              "diffbrakeplugin/braking/hold_brakes_progressive_abs");
    ASSERT_NE(withoutLighting.FindMapping(6, 1, true), nullptr);
    ASSERT_NE(withoutLighting.FindMapping(3, 2, false), nullptr);
    ASSERT_NE(withoutLighting.FindMapping(8, 3, false), nullptr);
    EXPECT_TRUE(withoutLighting.ModeAction(1).enterCommand.empty());
    EXPECT_EQ(withoutLighting.ModeAction(2).enterCommand, "sim/mode2/enter");
    EXPECT_EQ(withoutLighting.ModeAction(2).leaveCommand, "sim/mode2/leave");
    EXPECT_EQ(withoutLighting.ModeAction(3).enterCommand, "sim/view/quick_look_4");
    EXPECT_EQ(withoutLighting.ModeAction(3).leaveCommand, "sim/view/quick_look_4");
    EXPECT_EQ(withoutLighting.mfdBrightness, 59);
    EXPECT_EQ(withoutLighting.ledBrightness, 34);
    EXPECT_EQ(withoutLighting.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireD)], X52LedColor::Green);
    EXPECT_EQ(withoutLighting.LedMode(3).states[static_cast<std::size_t>(X52LedId::T1T2)], X52LedColor::Red);
    EXPECT_TRUE(withoutLighting.LedMode(3).rules[static_cast<std::size_t>(X52LedId::T1T2)].empty());

    // Copy with lighting: MFD brightness, LED brightness, per-mode states & rules also replaced
    AircraftConfig withLighting = dst;
    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, withLighting, true));
    EXPECT_EQ(withLighting.aircraftRelativePath, dstPath);
    EXPECT_EQ(withLighting.aircraftName, "Cirrus Vision SF50");
    EXPECT_EQ(withLighting.mappings.size(), 4u);
    EXPECT_EQ(withLighting.mfdBrightness, 78);
    EXPECT_EQ(withLighting.ledBrightness, 26);
    EXPECT_EQ(withLighting.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireD)], X52LedColor::Amber);
    EXPECT_EQ(withLighting.LedMode(3).states[static_cast<std::size_t>(X52LedId::T1T2)], X52LedColor::Off);
    ASSERT_EQ(withLighting.LedMode(3).rules[static_cast<std::size_t>(X52LedId::T1T2)].size(), 1u);
    EXPECT_EQ(withLighting.LedMode(3).rules[static_cast<std::size_t>(X52LedId::T1T2)][0].dataref,
              "sim/cockpit/electrical/nav_lights_on");
}

TEST_F(ConfigRepositoryTest, RoundTripsDefaultLedStateBlinksAndDefaultsOff) {
    ConfigRepository repo(m_tempDir);
    const std::string srcPath = "Aircraft/BlinkSrc.acf";
    const std::string dstPath = "Aircraft/BlinkDst.acf";

    AircraftConfig cfg = repo.LoadOrCreateAircraft(srcPath, "Blink Source");
    for (int mode = 1; mode <= kModeCount; ++mode) {
        for (bool b : cfg.LedMode(mode).stateBlinks) {
            EXPECT_FALSE(b);
        }
    }

    // Omitted when all false
    EXPECT_FALSE(cfg.ToJson()["leds"]["modes"]["1"].contains("state_blinks"));

    cfg.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)] = true;
    cfg.LedMode(2).stateBlinks[static_cast<std::size_t>(X52LedId::Throttle)] = true;
    ASSERT_TRUE(repo.SaveAircraft(cfg));

    const AircraftConfig reloaded = repo.LoadOrCreateAircraft(srcPath, "Blink Source");
    EXPECT_TRUE(reloaded.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)]);
    EXPECT_FALSE(reloaded.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::Throttle)]);
    EXPECT_FALSE(reloaded.LedMode(2).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)]);
    EXPECT_TRUE(reloaded.LedMode(2).stateBlinks[static_cast<std::size_t>(X52LedId::Throttle)]);
    EXPECT_FALSE(reloaded.LedMode(3).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)]);

    AircraftConfig dst = repo.LoadOrCreateAircraft(dstPath, "Blink Dest");
    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, false));
    EXPECT_FALSE(dst.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)]);

    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, true));
    EXPECT_TRUE(dst.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)]);
    EXPECT_TRUE(dst.LedMode(2).stateBlinks[static_cast<std::size_t>(X52LedId::Throttle)]);
}

} // namespace
} // namespace x52::aircraft
