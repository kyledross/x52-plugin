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
    cfg.leds[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Amber;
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
    EXPECT_EQ(reloaded.leds[static_cast<std::size_t>(X52LedId::FireA)], X52LedColor::Amber);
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
    src.leds[static_cast<std::size_t>(X52LedId::Clutch)] = X52LedColor::Red;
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
    EXPECT_EQ(dst.leds[static_cast<std::size_t>(X52LedId::Clutch)], X52LedColor::Red);
}

TEST_F(ConfigRepositoryTest, LoadsAndSavesGlobalSettings) {
    ConfigRepository repo(m_tempDir);

    GlobalSettings settings = repo.LoadGlobalSettings();
    EXPECT_TRUE(settings.clutchEnabled);
    EXPECT_FALSE(settings.clutchLatched);
    EXPECT_EQ(settings.clockSource, ClockSource::System);

    settings.clutchLatched = true;
    settings.clockSource = ClockSource::Simulator;
    settings.clock2OffsetMinutes = -300;
    settings.dateFormat = X52DateFormat::YYMMDD;
    ASSERT_TRUE(repo.SaveGlobalSettings(settings));

    const GlobalSettings reloaded = repo.LoadGlobalSettings();
    EXPECT_TRUE(reloaded.clutchLatched);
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
    cfg.leds[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Red;
    cfg.ledRules[static_cast<std::size_t>(X52LedId::FireA)] = {
        LedRule{
            .dataref = "sim/cockpit2/autopilot/servos_on",
            .op = LedCompareOp::Ge,
            .value = 1.0,
            .color = X52LedColor::Green,
            .mode = 1,
            .blink = false,
        },
        LedRule{
            .dataref = "sim/cockpit2/annunciators/master_warning",
            .op = LedCompareOp::Ne,
            .value = 0.0,
            .color = X52LedColor::Amber,
            .mode = std::nullopt,
            .blink = true,
        },
    };
    cfg.ledRules[static_cast<std::size_t>(X52LedId::Fire)] = {
        LedRule{
            .dataref = "sim/test/armed",
            .op = LedCompareOp::Eq,
            .value = 1.0,
            .color = X52LedColor::Red, // Single-color LED must sanitize to On
            .mode = std::nullopt,
            .blink = false,
        },
    };
    ASSERT_TRUE(repo.SaveAircraft(cfg));

    const AircraftConfig reloaded = repo.LoadOrCreateAircraft(srcPath, "LED Source");
    ASSERT_EQ(reloaded.ledRules[static_cast<std::size_t>(X52LedId::FireA)].size(), 2u);
    const auto& r0 = reloaded.ledRules[static_cast<std::size_t>(X52LedId::FireA)][0];
    EXPECT_EQ(r0.dataref, "sim/cockpit2/autopilot/servos_on");
    EXPECT_EQ(r0.op, LedCompareOp::Ge);
    EXPECT_DOUBLE_EQ(r0.value, 1.0);
    EXPECT_EQ(r0.color, X52LedColor::Green);
    ASSERT_TRUE(r0.mode.has_value());
    EXPECT_EQ(*r0.mode, 1);
    EXPECT_FALSE(r0.blink);

    const auto& r1 = reloaded.ledRules[static_cast<std::size_t>(X52LedId::FireA)][1];
    EXPECT_EQ(r1.op, LedCompareOp::Ne);
    EXPECT_EQ(r1.color, X52LedColor::Amber);
    EXPECT_FALSE(r1.mode.has_value());
    EXPECT_TRUE(r1.blink);

    ASSERT_EQ(reloaded.ledRules[static_cast<std::size_t>(X52LedId::Fire)].size(), 1u);
    EXPECT_EQ(reloaded.ledRules[static_cast<std::size_t>(X52LedId::Fire)][0].color, X52LedColor::On);

    AircraftConfig dst = repo.LoadOrCreateAircraft(dstPath, "LED Dest");
    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, false));
    EXPECT_TRUE(dst.ledRules[static_cast<std::size_t>(X52LedId::FireA)].empty());

    ASSERT_TRUE(repo.CopyMappingsFrom(srcPath, dst, true));
    ASSERT_EQ(dst.ledRules[static_cast<std::size_t>(X52LedId::FireA)].size(), 2u);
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
        {"clutch", {{"enabled", true}, {"latched", false}}},
    });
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

} // namespace
} // namespace x52::aircraft
