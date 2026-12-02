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
#include "MockX52Device.h"
#include "MockXPlaneApi.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>

namespace x52::ui {
namespace {

using ::testing::_;
using ::testing::AnyNumber;
using ::testing::AtLeast;
using ::testing::NiceMock;
using ::testing::Return;

class BrowserBridgeTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        m_tempDir = std::filesystem::temp_directory_path() /
                    ("x52_bridge_test_" + std::to_string(unique));
        std::filesystem::create_directories(m_tempDir);
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(m_tempDir, ec);
    }

    std::filesystem::path m_tempDir;
};

TEST_F(BrowserBridgeTest, HandlesPreviewSaveDiscardAndCopyFrom) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, CurrentMode()).WillByDefault(Return(1));
    ON_CALL(dev, IsPinkyShifted()).WillByDefault(Return(false));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();

    // Seed another aircraft to copy from
    auto donor = repo.LoadOrCreateAircraft("Aircraft/Donor.acf", "Donor Plane");
    donor.mfdBrightness = 25;
    donor.mappings.push_back(aircraft::ButtonMapping{
        .button = 3,
        .mode = 1,
        .shifted = false,
        .description = "Donor Action",
        .type = aircraft::MappingBehavior::AdjustDataRefWrap,
        .target = "sim/test/wrap",
        .value = 1.0,
        .min = 0.0,
        .max = 10.0,
    });
    ASSERT_TRUE(repo.SaveAircraft(donor));

    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/Active.acf", "Active Plane");
    activeCfg.mfdBrightness = 88;
    ASSERT_TRUE(repo.SaveAircraft(activeCfg));

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine.SetGlobalSettings(globalSettings);

    engine::MfdPresenter presenter(dev);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, catalog, xp, globalSettings);

    const auto initJson = nlohmann::json::parse(bridge.HandleGetInitialState());
    EXPECT_TRUE(initJson["connected"].get<bool>());
    EXPECT_EQ(initJson["aircraftConfig"]["aircraft_name"], "Active Plane");
    EXPECT_EQ(initJson["buttons"].size(), static_cast<std::size_t>(kButtonCount));
    EXPECT_EQ(initJson["leds"].size(), kLedCount);
    EXPECT_EQ(initJson["savedAircraft"].size(), 2u);

    // Live preview sends temporary brightness without modifying saved config
    EXPECT_CALL(dev, SetMfdBrightness(_)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedBrightness(_)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetMfdBrightness(15)).Times(1);
    EXPECT_CALL(dev, SetLedBrightness(45)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Red)).Times(1);
    const auto previewRes = nlohmann::json::parse(bridge.HandlePreviewHardware(R"({
        "mfdBrightness": 15,
        "ledBrightness": 45,
        "leds": { "fire_a": "red" }
    })"));
    EXPECT_TRUE(previewRes["ok"].get<bool>());
    EXPECT_EQ(engine.ActiveAircraftConfig().mfdBrightness, 88);

    // Discard reverts hardware back to saved mfdBrightness=88
    EXPECT_CALL(dev, SetMfdBrightness(88)).Times(AtLeast(1));
    const auto discardRes = nlohmann::json::parse(bridge.HandleDiscardConfig());
    EXPECT_TRUE(discardRes["ok"].get<bool>());
    EXPECT_EQ(discardRes["aircraftConfig"]["mfd"]["brightness"], 88);

    // Copy from Donor into draft without altering active identity
    const auto copyRes = nlohmann::json::parse(bridge.HandleCopyFromAircraft(R"({
        "sourceRelativePath": "Aircraft/Donor.acf",
        "includeLighting": false
    })"));
    EXPECT_TRUE(copyRes["ok"].get<bool>());
    EXPECT_EQ(copyRes["aircraftConfig"]["aircraft_relative_path"], "Aircraft/Active.acf");
    EXPECT_EQ(copyRes["aircraftConfig"]["mfd"]["brightness"], 88);
    ASSERT_EQ(copyRes["aircraftConfig"]["mappings"].size(), 1u);
    EXPECT_EQ(copyRes["aircraftConfig"]["mappings"][0]["type"], "adjust_dataref_with_wrap");

    // Save persists copied mappings and updated global settings
    nlohmann::json saveReq = {
        {"aircraftConfig", copyRes["aircraftConfig"]},
        {"globalSettings", {
            {"clutch", {{"enabled", true}, {"latched", true}}},
            {"clock", {{"source", "system"}, {"date_format", "DDMMYY"}}},
        }},
    };
    const auto saveRes = nlohmann::json::parse(bridge.HandleSaveConfig(saveReq.dump()));
    EXPECT_TRUE(saveRes["ok"].get<bool>());
    EXPECT_TRUE(globalSettings.clutchLatched);
    EXPECT_EQ(globalSettings.dateFormat, X52DateFormat::DDMMYY);

    const auto reloaded = repo.LoadOrCreateAircraft("Aircraft/Active.acf", "Active Plane");
    ASSERT_EQ(reloaded.mappings.size(), 1u);
    EXPECT_EQ(reloaded.mappings[0].type, aircraft::MappingBehavior::AdjustDataRefWrap);
}

} // namespace
} // namespace x52::ui
