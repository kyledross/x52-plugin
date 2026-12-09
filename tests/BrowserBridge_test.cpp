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
#include "MockVirtualMouse.h"
#include "MockX52Device.h"
#include "MockXPlaneApi.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>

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
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(activeCfg);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    const auto initJson = nlohmann::json::parse(bridge.HandleGetInitialState());
    EXPECT_TRUE(initJson["connected"].get<bool>());
    EXPECT_EQ(initJson["aircraftConfig"]["aircraft_name"], "Active Plane");
    EXPECT_EQ(initJson["buttons"].size(), static_cast<std::size_t>(kButtonCount));
    EXPECT_EQ(initJson["leds"].size(), kLedCount);
    EXPECT_EQ(initJson["savedAircraft"].size(), 2u);
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::Trigger1)].contains("led"));
    EXPECT_EQ(initJson["buttons"][static_cast<std::size_t>(X52Button::Fire)]["led"], "fire");
    EXPECT_EQ(initJson["buttons"][static_cast<std::size_t>(X52Button::A)]["led"], "fire_a");
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::C)].contains("led"));
    EXPECT_EQ(initJson["buttons"][static_cast<std::size_t>(X52Button::T1)]["led"], "t1_t2");
    EXPECT_EQ(initJson["buttons"][static_cast<std::size_t>(X52Button::Pov2N)]["led"], "pov_2");
    EXPECT_EQ(initJson["buttons"][static_cast<std::size_t>(X52Button::ButtonInfo)]["led"], "button_info");
    EXPECT_TRUE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdFunction)]["firmwareReserved"].get<bool>());
    EXPECT_TRUE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdStartStop)]["firmwareReserved"].get<bool>());
    EXPECT_TRUE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdReset)]["firmwareReserved"].get<bool>());
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdPgUp)]["firmwareReserved"].get<bool>());
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdPgDn)]["firmwareReserved"].get<bool>());
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdWheelUp)]["firmwareReserved"].get<bool>());
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdWheelDn)]["firmwareReserved"].get<bool>());
    EXPECT_FALSE(initJson["buttons"][static_cast<std::size_t>(X52Button::MfdWheelSelect)]["firmwareReserved"].get<bool>());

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
            {"button_info", {{"enabled", true}, {"latched", true}}},
            {"clock", {{"source", "system"}, {"date_format", "DDMMYY"}}},
        }},
    };
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetMfdLine(0, "")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Config Saved")).Times(1);
    const auto saveRes = nlohmann::json::parse(bridge.HandleSaveConfig(saveReq.dump()));
    EXPECT_TRUE(saveRes["ok"].get<bool>());
    EXPECT_TRUE(globalSettings.buttonInfoLatched);
    EXPECT_EQ(globalSettings.dateFormat, X52DateFormat::DDMMYY);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(4.0f);

    const auto reloaded = repo.LoadOrCreateAircraft("Aircraft/Active.acf", "Active Plane");
    ASSERT_EQ(reloaded.mappings.size(), 1u);
    EXPECT_EQ(reloaded.mappings[0].type, aircraft::MappingBehavior::AdjustDataRefWrap);
}

TEST_F(BrowserBridgeTest, ReadsLiveDataRefsAndSavesLedRules) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, CurrentMode()).WillByDefault(Return(1));

    int intDr = 0;
    int arrDr = 0;
    ON_CALL(xp, FindDataRef("sim/cockpit2/autopilot/servos_on")).WillByDefault(Return(&intDr));
    ON_CALL(xp, GetDataRefTypes(&intDr)).WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&intDr)).WillByDefault(Return(1));

    ON_CALL(xp, FindDataRef("sim/flightmodel2/gear/deploy_ratio")).WillByDefault(Return(&arrDr));
    ON_CALL(xp, GetDataRefTypes(&arrDr)).WillByDefault(Return(static_cast<int>(xp::DataRefType::FloatArray)));
    ON_CALL(xp, GetDatafArray(&arrDr, 0)).WillByDefault(Return(0.75f));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/Active.acf", "Active Plane");

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine.SetGlobalSettings(globalSettings);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(activeCfg);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    const auto readRes = nlohmann::json::parse(bridge.HandleReadDataRefs(R"({
        "datarefs": [
            "sim/cockpit2/autopilot/servos_on",
            "sim/flightmodel2/gear/deploy_ratio[0]",
            "sim/nonexistent/dataref"
        ]
    })"));
    ASSERT_TRUE(readRes.contains("values"));
    EXPECT_TRUE(readRes["values"]["sim/cockpit2/autopilot/servos_on"]["found"].get<bool>());
    EXPECT_TRUE(readRes["values"]["sim/cockpit2/autopilot/servos_on"]["isInteger"].get<bool>());
    EXPECT_DOUBLE_EQ(readRes["values"]["sim/cockpit2/autopilot/servos_on"]["value"].get<double>(), 1.0);

    EXPECT_TRUE(readRes["values"]["sim/flightmodel2/gear/deploy_ratio[0]"]["found"].get<bool>());
    EXPECT_FALSE(readRes["values"]["sim/flightmodel2/gear/deploy_ratio[0]"]["isInteger"].get<bool>());
    EXPECT_NEAR(readRes["values"]["sim/flightmodel2/gear/deploy_ratio[0]"]["value"].get<double>(), 0.75, 1e-5);

    EXPECT_FALSE(readRes["values"]["sim/nonexistent/dataref"]["found"].get<bool>());

    nlohmann::json cfgJson = activeCfg.ToJson();
    cfgJson["leds"]["modes"]["1"]["states"]["fire_a"] = "red";
    cfgJson["leds"]["modes"]["1"]["rules"]["fire_a"] = nlohmann::json::array({
        {
            {"dataref", "sim/cockpit2/autopilot/servos_on"},
            {"op", ">="},
            {"value", 1},
            {"color", "green"},
            {"blink", false},
        },
    });
    cfgJson["leds"]["modes"]["3"]["states"]["fire_a"] = "amber";
    cfgJson["leds"]["modes"]["3"]["rules"]["fire_a"] = nlohmann::json::array({
        {
            {"dataref", "sim/flightmodel2/gear/deploy_ratio[0]"},
            {"op", ">"},
            {"value", 0.5},
            {"color", "red"},
            {"blink", true},
        },
    });

    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Green)).Times(1);
    const auto saveRes = nlohmann::json::parse(bridge.HandleSaveConfig(
        nlohmann::json{{"aircraftConfig", cfgJson}}.dump()));
    EXPECT_TRUE(saveRes["ok"].get<bool>());
    ASSERT_EQ(engine.ActiveAircraftConfig().LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)].size(), 1u);
    EXPECT_EQ(engine.ActiveAircraftConfig().LedMode(3).states[static_cast<std::size_t>(X52LedId::FireA)],
              X52LedColor::Amber);
    ASSERT_EQ(engine.ActiveAircraftConfig().LedMode(3).rules[static_cast<std::size_t>(X52LedId::FireA)].size(), 1u);
}

TEST_F(BrowserBridgeTest, IdentifiesLedThroughPreviewAndClearsOnDiscard) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, CurrentMode()).WillByDefault(Return(1));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/Active.acf", "Active Plane");
    activeCfg.ledBrightness = 80;
    activeCfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Green;
    activeCfg.LedMode(2).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Red;

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine.SetGlobalSettings(globalSettings);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(activeCfg);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Amber)).Times(1);
    const auto idRes = nlohmann::json::parse(bridge.HandleIdentifyLed(R"({
        "led": "fire_d",
        "color": "amber",
        "ledBrightness": 80
    })"));
    EXPECT_TRUE(idRes["ok"].get<bool>());
    ASSERT_TRUE(ledController.IdentifiedLed().has_value());
    EXPECT_EQ(*ledController.IdentifiedLed(), X52LedId::FireD);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Previewing a new color keeps identify active with the updated color
    EXPECT_CALL(dev, SetMfdBrightness(_)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedBrightness(_)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Red)).Times(AtLeast(1));
    bridge.HandlePreviewHardware(R"({
        "mode": 2,
        "ledBrightness": 60,
        "leds": { "fire_d": "red" }
    })");
    ASSERT_TRUE(ledController.IdentifiedLed().has_value());
    EXPECT_EQ(*ledController.IdentifiedLed(), X52LedId::FireD);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Identifying in an explicit mode falls back to that mode's saved default color
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Red)).Times(1);
    bridge.HandleIdentifyLed(R"({
        "led": "fire_d",
        "mode": 2,
        "ledBrightness": 80
    })");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Discard clears identify and restores saved state for current controller mode (Mode 1 -> Green)
    EXPECT_CALL(dev, SetMfdBrightness(_)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedBrightness(80)).Times(AtLeast(1));
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Green)).Times(AtLeast(1));
    bridge.HandleDiscardConfig();
    EXPECT_FALSE(ledController.IdentifiedLed().has_value());
}

TEST_F(BrowserBridgeTest, EncodesFileUrlsCachesReadDataRefsAndHandlesWindowVisibility) {
    EXPECT_EQ(BrowserBridge::PathToFileUrl("/mnt/X-Plane 12/Resources/plugins/x52-plugin/ui/index.html"),
              "file:///mnt/X-Plane%2012/Resources/plugins/x52-plugin/ui/index.html");
    EXPECT_EQ(BrowserBridge::PathToFileUrl("/mnt/Sim #1/100%Test?/index.html"),
              "file:///mnt/Sim%20%231/100%25Test%3F/index.html");

    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(false));
    ON_CALL(dev, ConnectionError()).WillByDefault(Return("USB permission denied"));

    int intDr = 0;
    EXPECT_CALL(xp, FindDataRef("sim/test/cached_dr")).WillOnce(Return(&intDr));
    EXPECT_CALL(xp, GetDataRefTypes(&intDr)).WillOnce(Return(static_cast<int>(xp::DataRefType::Int)));
    EXPECT_CALL(xp, GetDatai(&intDr)).WillOnce(Return(10)).WillOnce(Return(20));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/Active.acf", "Active Plane");

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    // Two polls reuse the cached DataRef handle (FindDataRef called once)
    const auto r1 = nlohmann::json::parse(
        bridge.HandleReadDataRefs(R"({"datarefs":["sim/test/cached_dr"]})"));
    const auto r2 = nlohmann::json::parse(
        bridge.HandleReadDataRefs(R"({"datarefs":["sim/test/cached_dr"]})"));
    EXPECT_DOUBLE_EQ(r1["values"]["sim/test/cached_dr"]["value"].get<double>(), 10.0);
    EXPECT_DOUBLE_EQ(r2["values"]["sim/test/cached_dr"]["value"].get<double>(), 20.0);

    // Previewing LED brightness 0 while an LED is identified clears identify instead of boosting to 100
    bridge.HandleIdentifyLed(R"({"led":"fire_a","color":"green","ledBrightness":80})");
    ASSERT_TRUE(ledController.IdentifiedLed().has_value());
    EXPECT_CALL(dev, SetLedBrightness(0)).Times(1);
    EXPECT_CALL(dev, SetLedBrightness(100)).Times(0);
    bridge.HandlePreviewHardware(R"({"ledBrightness":0})");
    EXPECT_FALSE(ledController.IdentifiedLed().has_value());

    // Status and hidden-window events include error and saved config snapshot
    const auto statusJson = nlohmann::json::parse(bridge.BuildStatusEventJson());
    EXPECT_EQ(statusJson["connectionError"], "USB permission denied");

    const auto visibleJson = nlohmann::json::parse(bridge.BuildWindowVisibilityEventJson(true));
    EXPECT_TRUE(visibleJson["visible"].get<bool>());
    EXPECT_EQ(visibleJson["aircraftConfig"]["aircraft_name"], "Active Plane");
    EXPECT_TRUE(visibleJson.contains("globalSettings"));
    ASSERT_TRUE(visibleJson.contains("savedAircraft"));
    EXPECT_EQ(visibleJson["savedAircraft"].size(), 1u);

    const auto hiddenJson = nlohmann::json::parse(bridge.BuildWindowVisibilityEventJson(false));
    EXPECT_FALSE(hiddenJson["visible"].get<bool>());
    EXPECT_EQ(hiddenJson["aircraftConfig"]["aircraft_name"], "Active Plane");
    EXPECT_TRUE(hiddenJson.contains("globalSettings"));
    ASSERT_TRUE(hiddenJson.contains("savedAircraft"));
    EXPECT_EQ(hiddenJson["savedAircraft"].size(), 1u);
}

TEST_F(BrowserBridgeTest, ConcatenatesLegalFilesAndValidatesExternalUrls) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    engine::MappingEngine engine(xp);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    // Missing legal files returns ok=false
    const auto missingRes = nlohmann::json::parse(bridge.HandleGetLegalText());
    EXPECT_FALSE(missingRes["ok"].get<bool>());
    EXPECT_TRUE(missingRes["text"].get<std::string>().empty());

    // Populate LICENSE, LICENSES, NOTICE
    {
        std::ofstream f(m_tempDir / "LICENSE", std::ios::binary);
        f << "Apache 2.0 body\r\n\r\n";
    }
    {
        std::ofstream f(m_tempDir / "LICENSES", std::ios::binary);
        f << "Third-party licenses body\n";
    }
    {
        std::ofstream f(m_tempDir / "NOTICE", std::ios::binary);
        f << "Notice body\n";
    }

    const auto okRes = nlohmann::json::parse(bridge.HandleGetLegalText());
    ASSERT_TRUE(okRes["ok"].get<bool>());
    const std::string text = okRes["text"].get<std::string>();
    const auto posLicense = text.find("Apache 2.0 body");
    const auto posLicenses = text.find("Third-party licenses body");
    const auto posNotice = text.find("Notice body");
    ASSERT_NE(posLicense, std::string::npos);
    ASSERT_NE(posLicenses, std::string::npos);
    ASSERT_NE(posNotice, std::string::npos);
    EXPECT_LT(posLicense, posLicenses);
    EXPECT_LT(posLicenses, posNotice);
    EXPECT_EQ(text.find('\r'), std::string::npos);

    // External URL validation
    EXPECT_TRUE(BrowserBridge::IsAllowedExternalUrl("https://buymeacoffee.com/kyledross"));
    EXPECT_FALSE(BrowserBridge::IsAllowedExternalUrl("http://buymeacoffee.com/kyledross"));
    EXPECT_FALSE(BrowserBridge::IsAllowedExternalUrl("file:///etc/passwd"));
    EXPECT_FALSE(BrowserBridge::IsAllowedExternalUrl("javascript:alert(1)"));
    EXPECT_FALSE(BrowserBridge::IsAllowedExternalUrl("https://example.com/with space"));
    EXPECT_FALSE(BrowserBridge::IsAllowedExternalUrl("https://"));
}

TEST_F(BrowserBridgeTest, PreviewsSavesAndDiscardsMouseSettings) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(mouse, IsOpen()).WillByDefault(Return(true));
    ON_CALL(mouse, LastError()).WillByDefault(Return(std::string{}));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    engine::MappingEngine engine(xp);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    engine::MouseController mouseController(dev, mouse);
    mouseController.SetSettings(globalSettings.mouse);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(
        dev, repo, engine, presenter, ledController, catalog, xp, globalSettings, &mouseController);

    const auto initJson = nlohmann::json::parse(bridge.HandleGetInitialState());
    EXPECT_TRUE(initJson["mouseStatus"]["available"].get<bool>());
    EXPECT_EQ(initJson["globalSettings"]["mouse"]["speed"], aircraft::kMouseSpeedDefault);

    // Live preview updates MouseController immediately without modifying saved globalSettings
    bridge.HandlePreviewHardware(R"({
        "globalSettings": {
            "mouse": {
                "enabled": true,
                "speed": 90,
                "deadzone": 3,
                "invert_x": true,
                "invert_y": false
            }
        }
    })");
    EXPECT_EQ(mouseController.Settings().speed, 90);
    EXPECT_EQ(mouseController.Settings().deadzone, 3);
    EXPECT_TRUE(mouseController.Settings().invertX);
    EXPECT_EQ(globalSettings.mouse.speed, aircraft::kMouseSpeedDefault);

    // Discard reverts MouseController back to saved globalSettings
    bridge.HandleDiscardConfig();
    EXPECT_EQ(mouseController.Settings().speed, aircraft::kMouseSpeedDefault);
    EXPECT_EQ(mouseController.Settings().deadzone, aircraft::kMouseDeadzoneDefault);
    EXPECT_FALSE(mouseController.Settings().invertX);

    // Save persists new mouse settings and updates MouseController
    const auto saveRes = nlohmann::json::parse(bridge.HandleSaveConfig(R"({
        "globalSettings": {
            "mouse": {
                "enabled": true,
                "speed": 75,
                "deadzone": 2,
                "rotation_degrees": 90,
                "invert_x": false,
                "invert_y": true,
                "invert_scroll": true,
                "scroll_click_right_click": true
            }
        }
    })"));
    EXPECT_TRUE(saveRes["ok"].get<bool>());
    EXPECT_EQ(globalSettings.mouse.speed, 75);
    EXPECT_EQ(mouseController.Settings().speed, 75);
    EXPECT_EQ(mouseController.Settings().deadzone, 2);
    EXPECT_EQ(mouseController.Settings().rotationDegrees, 90);
    EXPECT_TRUE(mouseController.Settings().invertY);
    EXPECT_TRUE(mouseController.Settings().invertScroll);
    EXPECT_TRUE(mouseController.Settings().scrollClickRightClick);
}

TEST_F(BrowserBridgeTest, PreviewAndSaveSupportSimulatorLocalClockMode) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    int zuluDr = 1;
    int localDr = 2;
    int daysDr = 3;
    ON_CALL(xp, FindDataRef("sim/time/zulu_time_sec")).WillByDefault(Return(&zuluDr));
    ON_CALL(xp, FindDataRef("sim/time/local_time_sec")).WillByDefault(Return(&localDr));
    ON_CALL(xp, FindDataRef("sim/time/local_date_days")).WillByDefault(Return(&daysDr));
    ON_CALL(xp, GetDataf(&zuluDr)).WillByDefault(Return(12.0f * 3600.0f));
    ON_CALL(xp, GetDataf(&localDr)).WillByDefault(Return(8.0f * 3600.0f)); // -240 min
    ON_CALL(xp, GetDatai(&daysDr)).WillByDefault(Return(100));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    engine::MappingEngine engine(xp);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(
        dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    X52ClockConfig previewClock{};
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&previewClock));
    const auto previewRes = nlohmann::json::parse(bridge.HandlePreviewHardware(R"({
        "globalSettings": {
            "clock": {
                "source": "simulator",
                "clock2_mode": "simulator_local",
                "clock2_offset_minutes": 60,
                "clock3_mode": "fixed",
                "clock3_offset_minutes": -300
            }
        }
    })"));
    EXPECT_TRUE(previewRes["ok"].get<bool>());
    EXPECT_EQ(previewClock.clock2OffsetMinutes, -240);
    EXPECT_EQ(previewClock.clock3OffsetMinutes, -300);
    EXPECT_EQ(globalSettings.clock2Mode, aircraft::ClockOffsetMode::Fixed);

    X52ClockConfig savedClock{};
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&savedClock));
    const auto saveRes = nlohmann::json::parse(bridge.HandleSaveConfig(R"({
        "globalSettings": {
            "clock": {
                "source": "simulator",
                "clock2_mode": "simulator_local",
                "clock2_offset_minutes": 60,
                "clock3_mode": "simulator_local",
                "clock3_offset_minutes": -300
            }
        }
    })"));
    EXPECT_TRUE(saveRes["ok"].get<bool>());
    EXPECT_EQ(savedClock.clock2OffsetMinutes, -240);
    EXPECT_EQ(savedClock.clock3OffsetMinutes, -240);
    EXPECT_EQ(globalSettings.clock2Mode, aircraft::ClockOffsetMode::SimulatorLocal);
    EXPECT_EQ(globalSettings.clock3Mode, aircraft::ClockOffsetMode::SimulatorLocal);

    const aircraft::GlobalSettings reloaded = repo.LoadGlobalSettings();
    EXPECT_EQ(reloaded.clock2Mode, aircraft::ClockOffsetMode::SimulatorLocal);
    EXPECT_EQ(reloaded.clock2OffsetMinutes, 60);
    EXPECT_EQ(reloaded.clock3Mode, aircraft::ClockOffsetMode::SimulatorLocal);
    EXPECT_EQ(reloaded.clock3OffsetMinutes, -300);
}

TEST_F(BrowserBridgeTest, SaveGlobalOnlyPreservesAircraftAndRejectsMismatchedAircraftPath) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(mouse, IsOpen()).WillByDefault(Return(true));
    ON_CALL(mouse, LastError()).WillByDefault(Return(std::string{}));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/SR22/SR22.acf", "Cirrus SR22");
    activeCfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 1,
        .mode = 1,
        .shifted = false,
        .description = "Landing Light",
        .type = aircraft::MappingBehavior::CommandOnce,
        .target = "sim/lights/landing_lights_toggle",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    ASSERT_TRUE(repo.SaveAircraft(activeCfg));

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine.SetGlobalSettings(globalSettings);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(activeCfg);
    engine::MouseController mouseController(dev, mouse);
    mouseController.SetSettings(globalSettings.mouse);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(
        dev, repo, engine, presenter, ledController, catalog, xp, globalSettings, &mouseController);

    // Global-only save updates settings.json without touching active aircraft mappings.
    const auto globalOnlyRes = nlohmann::json::parse(bridge.HandleSaveConfig(R"({
        "globalSettings": {
            "mouse": {
                "enabled": true,
                "speed": 30,
                "deadzone": 1,
                "rotation_degrees": 90
            }
        }
    })"));
    EXPECT_TRUE(globalOnlyRes["ok"].get<bool>());
    EXPECT_EQ(globalSettings.mouse.rotationDegrees, 90);
    EXPECT_EQ(engine.ActiveAircraftConfig().mappings.size(), 1u);
    EXPECT_EQ(repo.LoadOrCreateAircraft("Aircraft/SR22/SR22.acf", "Cirrus SR22").mappings.size(), 1u);

    // Mismatched aircraft_relative_path (e.g. empty or another aircraft) is rejected before any write.
    const auto emptyPathRes = nlohmann::json::parse(bridge.HandleSaveConfig(R"({
        "aircraftConfig": {
            "aircraft_relative_path": "",
            "mappings": []
        },
        "globalSettings": {
            "mouse": {
                "rotation_degrees": 180
            }
        }
    })"));
    EXPECT_FALSE(emptyPathRes["ok"].get<bool>());
    EXPECT_EQ(emptyPathRes["aircraftConfig"]["mappings"].size(), 1u);
    EXPECT_EQ(globalSettings.mouse.rotationDegrees, 90);
    EXPECT_EQ(repo.LoadGlobalSettings().mouse.rotationDegrees, 90);
    EXPECT_EQ(engine.ActiveAircraftConfig().mappings.size(), 1u);
    EXPECT_EQ(repo.LoadOrCreateAircraft("Aircraft/SR22/SR22.acf", "Cirrus SR22").mappings.size(), 1u);

    const auto otherAircraftRes = nlohmann::json::parse(bridge.HandleSaveConfig(R"({
        "aircraftConfig": {
            "aircraft_relative_path": "Aircraft/C172/Cessna_172SP.acf",
            "mappings": []
        }
    })"));
    EXPECT_FALSE(otherAircraftRes["ok"].get<bool>());
    EXPECT_EQ(engine.ActiveAircraftConfig().mappings.size(), 1u);
    EXPECT_EQ(repo.LoadOrCreateAircraft("Aircraft/SR22/SR22.acf", "Cirrus SR22").mappings.size(), 1u);
}

TEST_F(BrowserBridgeTest, BuildInitialStateEventIncludesFullStateAndButtonMetadata) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, CurrentMode()).WillByDefault(Return(2));
    ON_CALL(dev, IsPinkyShifted()).WillByDefault(Return(true));
    ON_CALL(mouse, IsOpen()).WillByDefault(Return(true));
    ON_CALL(mouse, LastError()).WillByDefault(Return(std::string{}));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();
    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/SR22/SR22.acf", "Cirrus SR-22");
    activeCfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 36,
        .mode = 1,
        .shifted = false,
        .description = "Mixture rich",
        .type = aircraft::MappingBehavior::AdjustDataRef,
        .target = "sim/cockpit2/engine/actuators/mixture_ratio_all",
        .value = 0.05,
        .min = 0.0,
        .max = 1.0,
    });
    ASSERT_TRUE(repo.SaveAircraft(activeCfg));

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine.SetGlobalSettings(globalSettings);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(activeCfg);
    engine::MouseController mouseController(dev, mouse);
    mouseController.SetSettings(globalSettings.mouse);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(
        dev, repo, engine, presenter, ledController, catalog, xp, globalSettings, &mouseController);

    const auto evt = nlohmann::json::parse(bridge.BuildInitialStateEventJson());
    EXPECT_EQ(evt["type"], "initialState");
    EXPECT_TRUE(evt["connected"].get<bool>());
    EXPECT_EQ(evt["mode"].get<int>(), 2);
    EXPECT_TRUE(evt["shifted"].get<bool>());
    EXPECT_EQ(evt["version"], "0.3.0");
    EXPECT_EQ(evt["aircraftConfig"]["aircraft_relative_path"], "Aircraft/SR22/SR22.acf");
    EXPECT_EQ(evt["aircraftConfig"]["aircraft_name"], "Cirrus SR-22");
    ASSERT_EQ(evt["aircraftConfig"]["mappings"].size(), 1u);
    EXPECT_EQ(evt["aircraftConfig"]["mappings"][0]["button"].get<int>(), 36);
    EXPECT_TRUE(evt["globalSettings"].is_object());
    EXPECT_TRUE(evt["mouseStatus"]["available"].get<bool>());
    EXPECT_EQ(evt["savedAircraft"].size(), 1u);
    ASSERT_EQ(evt["buttons"].size(), static_cast<std::size_t>(kButtonCount));
    for (int id : {16, 17, 18, 36, 37}) {
        const auto& entry = evt["buttons"][static_cast<std::size_t>(id)];
        EXPECT_EQ(entry["id"].get<int>(), id);
        EXPECT_FALSE(entry["name"].get<std::string>().empty());
    }
    EXPECT_EQ(evt["leds"].size(), kLedCount);
    EXPECT_TRUE(evt["catalogStats"].contains("commands"));
    EXPECT_TRUE(evt["catalogStats"].contains("dataRefs"));
}

TEST_F(BrowserBridgeTest, RoundTripsModeCommandsAndPreservesActiveModeOnSave) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, CurrentMode()).WillByDefault(Return(1));

    int cmdEnter = 1;
    ON_CALL(xp, FindCommand("sim/mode1/enter")).WillByDefault(Return(&cmdEnter));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();

    auto donor = repo.LoadOrCreateAircraft("Aircraft/DonorMode.acf", "Donor Mode");
    donor.ModeAction(1).enterCommand = "sim/mode1/enter";
    donor.ModeAction(1).leaveCommand = "sim/mode1/leave";
    donor.ModeAction(2).enterCommand = "sim/mode2/enter";
    ASSERT_TRUE(repo.SaveAircraft(donor));

    auto activeCfg = repo.LoadOrCreateAircraft("Aircraft/ActiveMode.acf", "Active Mode");
    activeCfg.ModeAction(1).enterCommand = "sim/mode1/enter";
    ASSERT_TRUE(repo.SaveAircraft(activeCfg));

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(activeCfg);
    engine.SetGlobalSettings(globalSettings);
    EXPECT_CALL(xp, CommandOnce(&cmdEnter)).Times(1);
    engine.SyncMode(1);

    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(activeCfg);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    const auto initJson = nlohmann::json::parse(bridge.HandleGetInitialState());
    EXPECT_EQ(initJson["aircraftConfig"]["modes"]["1"]["enter_command"], "sim/mode1/enter");
    EXPECT_EQ(initJson["aircraftConfig"]["modes"]["1"]["leave_command"], "");

    const auto copyRes = nlohmann::json::parse(bridge.HandleCopyFromAircraft(R"({
        "sourceRelativePath": "Aircraft/DonorMode.acf",
        "includeLighting": false
    })"));
    EXPECT_TRUE(copyRes["ok"].get<bool>());
    EXPECT_EQ(copyRes["aircraftConfig"]["modes"]["1"]["enter_command"], "sim/mode1/enter");
    EXPECT_EQ(copyRes["aircraftConfig"]["modes"]["1"]["leave_command"], "sim/mode1/leave");
    EXPECT_EQ(copyRes["aircraftConfig"]["modes"]["2"]["enter_command"], "sim/mode2/enter");

    nlohmann::json saveReq = {
        {"aircraftConfig", copyRes["aircraftConfig"]},
    };
    const auto saveRes = nlohmann::json::parse(bridge.HandleSaveConfig(saveReq.dump()));
    EXPECT_TRUE(saveRes["ok"].get<bool>());
    EXPECT_EQ(saveRes["aircraftConfig"]["modes"]["1"]["leave_command"], "sim/mode1/leave");

    // Saving must not reset active mode tracking or re-fire Mode 1's enter command.
    EXPECT_CALL(xp, CommandOnce(_)).Times(0);
    engine.SyncMode(1);

    const auto discardRes = nlohmann::json::parse(bridge.HandleDiscardConfig());
    EXPECT_TRUE(discardRes["ok"].get<bool>());
    EXPECT_EQ(discardRes["aircraftConfig"]["modes"]["1"]["leave_command"], "sim/mode1/leave");
    EXPECT_EQ(discardRes["aircraftConfig"]["modes"]["2"]["enter_command"], "sim/mode2/enter");
}

TEST_F(BrowserBridgeTest, CopyAfterMidSessionAircraftSwitchUpdatesEngineAndDisk) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, CurrentMode()).WillByDefault(Return(1));
    ON_CALL(dev, IsPinkyShifted()).WillByDefault(Return(false));

    int cmdOldBrake = 1;
    int cmdNewBrake = 2;
    ON_CALL(xp, FindCommand("sim/flight_controls/brakes_regular")).WillByDefault(Return(&cmdOldBrake));
    ON_CALL(xp, FindCommand("diffbrakeplugin/braking/hold_brakes_progressive_abs"))
        .WillByDefault(Return(&cmdNewBrake));

    aircraft::ConfigRepository repo(m_tempDir);
    aircraft::GlobalSettings globalSettings = repo.LoadGlobalSettings();

    const std::string sr22Path = "Aircraft/Laminar Research/Cirrus SR22/Cirrus SR22.acf";
    const std::string sf50Path = "Aircraft/Laminar Research/Cirrus Vision SF50/CirrusSF50.acf";

    // Start session in SR-22 with brake initially on trigger (button 0)
    auto sr22 = repo.LoadOrCreateAircraft(sr22Path, "Cirrus SR-22");
    sr22.mfdBrightness = 78;
    sr22.ledBrightness = 26;
    sr22.ModeAction(3).description = "Landing";
    sr22.ModeAction(3).enterCommand = "sim/view/quick_look_4";
    sr22.ModeAction(3).leaveCommand = "sim/view/quick_look_4";
    sr22.mappings = {
        aircraft::ButtonMapping{
            .button = 0,
            .mode = 1,
            .shifted = false,
            .description = "Brake",
            .type = aircraft::MappingBehavior::CommandHold,
            .target = "sim/flight_controls/brakes_regular",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
    };
    ASSERT_TRUE(repo.SaveAircraft(sr22));

    // Pre-existing SF50 config with brake on trigger (button 0) and SF50-only gear mapping
    auto sf50 = repo.LoadOrCreateAircraft(sf50Path, "Cirrus Vision SF50");
    sf50.mfdBrightness = 59;
    sf50.ledBrightness = 34;
    sf50.ModeAction(3).enterCommand = "sim/view/quick_look_1";
    sf50.ModeAction(3).leaveCommand = "sim/view/quick_look_1";
    sf50.mappings = {
        aircraft::ButtonMapping{
            .button = 0,
            .mode = 1,
            .shifted = false,
            .description = "Brake",
            .type = aircraft::MappingBehavior::CommandHold,
            .target = "sim/flight_controls/brakes_regular",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
        aircraft::ButtonMapping{
            .button = 12,
            .mode = 1,
            .shifted = false,
            .description = "Gear up",
            .type = aircraft::MappingBehavior::CommandOnce,
            .target = "sim/flight_controls/landing_gear_up",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
    };
    ASSERT_TRUE(repo.SaveAircraft(sf50));

    engine::MappingEngine engine(xp);
    engine.SetAircraftConfig(sr22);
    engine.SetGlobalSettings(globalSettings);
    engine::MfdPresenter presenter(dev);
    engine::LedController ledController(dev, xp);
    ledController.SetConfig(sr22);
    catalog::SimulatorCatalog catalog;

    BrowserBridge bridge(dev, repo, engine, presenter, ledController, catalog, xp, globalSettings);

    // Edit SR-22: move brake from trigger (0) to button D (6) and add Mode 3 mapping, then save
    sr22.mappings = {
        aircraft::ButtonMapping{
            .button = 6,
            .mode = 1,
            .shifted = false,
            .description = "Brake",
            .type = aircraft::MappingBehavior::CommandHold,
            .target = "diffbrakeplugin/braking/hold_brakes_progressive_abs",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
        aircraft::ButtonMapping{
            .button = 8,
            .mode = 3,
            .shifted = false,
            .description = "NAV On",
            .type = aircraft::MappingBehavior::CommandOnce,
            .target = "sim/lights/nav_lights_on",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        },
    };
    const auto saveSr22 = nlohmann::json::parse(bridge.HandleSaveConfig(
        nlohmann::json{{"aircraftConfig", sr22.ToJson()}}.dump()));
    ASSERT_TRUE(saveSr22["ok"].get<bool>());

    // Switch aircraft mid-session to SF50
    const auto loadedSf50 = repo.LoadOrCreateAircraft(sf50Path, "Cirrus Vision SF50");
    engine.SetAircraftConfig(loadedSf50);
    ledController.SetConfig(loadedSf50);
    const auto switchedEvt = nlohmann::json::parse(bridge.BuildAircraftChangedEventJson());
    EXPECT_EQ(switchedEvt["aircraftConfig"]["aircraft_relative_path"], sf50Path);

    // Copy SR-22 into SF50 with MFD/LEDs included, then save
    const auto copyRes = nlohmann::json::parse(bridge.HandleCopyFromAircraft(nlohmann::json{
        {"sourceRelativePath", sr22Path},
        {"includeLighting", true},
    }.dump()));
    ASSERT_TRUE(copyRes["ok"].get<bool>());
    EXPECT_EQ(copyRes["aircraftConfig"]["aircraft_relative_path"], sf50Path);
    EXPECT_EQ(copyRes["aircraftConfig"]["aircraft_name"], "Cirrus Vision SF50");
    EXPECT_EQ(copyRes["aircraftConfig"]["mfd"]["brightness"], 78);
    EXPECT_EQ(copyRes["aircraftConfig"]["leds"]["brightness"], 26);
    EXPECT_EQ(copyRes["aircraftConfig"]["modes"]["3"]["description"], "Landing");
    EXPECT_EQ(copyRes["aircraftConfig"]["modes"]["3"]["enter_command"], "sim/view/quick_look_4");
    EXPECT_EQ(copyRes["aircraftConfig"]["modes"]["3"]["leave_command"], "sim/view/quick_look_4");
    ASSERT_EQ(copyRes["aircraftConfig"]["mappings"].size(), 2u);

    const auto saveSf50 = nlohmann::json::parse(bridge.HandleSaveConfig(
        nlohmann::json{{"aircraftConfig", copyRes["aircraftConfig"]}}.dump()));
    ASSERT_TRUE(saveSf50["ok"].get<bool>());

    // Verify live engine immediately uses button D (6) for brakes and no longer fires trigger (0)
    EXPECT_CALL(xp, CommandBegin(&cmdOldBrake)).Times(0);
    EXPECT_CALL(xp, CommandBegin(&cmdNewBrake)).Times(1);
    EXPECT_CALL(xp, CommandEnd(&cmdNewBrake)).Times(1);
    engine.HandleButtonEvent(X52ButtonEvent{.button = 0, .pressed = true, .mode = 1, .shifted = false});
    engine.HandleButtonEvent(X52ButtonEvent{.button = 6, .pressed = true, .mode = 1, .shifted = false});
    engine.HandleButtonEvent(X52ButtonEvent{.button = 6, .pressed = false, .mode = 1, .shifted = false});

    // Verify SF50 on disk has all SR-22 mappings, mode commands, and lighting, with SF50 identity
    const auto reloadedSf50 = repo.LoadOrCreateAircraft(sf50Path, "Cirrus Vision SF50");
    EXPECT_EQ(reloadedSf50.aircraftRelativePath, sf50Path);
    EXPECT_EQ(reloadedSf50.aircraftName, "Cirrus Vision SF50");
    EXPECT_EQ(reloadedSf50.mappings.size(), 2u);
    EXPECT_EQ(reloadedSf50.FindMapping(0, 1, false), nullptr);
    EXPECT_EQ(reloadedSf50.FindMapping(12, 1, false), nullptr);
    ASSERT_NE(reloadedSf50.FindMapping(6, 1, false), nullptr);
    EXPECT_EQ(reloadedSf50.FindMapping(6, 1, false)->target,
              "diffbrakeplugin/braking/hold_brakes_progressive_abs");
    ASSERT_NE(reloadedSf50.FindMapping(8, 3, false), nullptr);
    EXPECT_EQ(reloadedSf50.ModeAction(3).description, "Landing");
    EXPECT_EQ(reloadedSf50.ModeAction(3).enterCommand, "sim/view/quick_look_4");
    EXPECT_EQ(reloadedSf50.ModeAction(3).leaveCommand, "sim/view/quick_look_4");
    EXPECT_EQ(reloadedSf50.mfdBrightness, 78);
    EXPECT_EQ(reloadedSf50.ledBrightness, 26);
}

} // namespace
} // namespace x52::ui
