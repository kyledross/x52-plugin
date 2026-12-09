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

#include "engine/LedController.h"
#include "MockX52Device.h"
#include "MockXPlaneApi.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace x52::engine {
namespace {

using ::testing::_;
using ::testing::AnyNumber;
using ::testing::NiceMock;
using ::testing::Return;

TEST(LedControllerTest, AppliesDefaultStaticLightingWhenNoRulesConfigured) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    aircraft::AircraftConfig cfg;
    cfg.mfdBrightness = 42;
    cfg.ledBrightness = 77;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::Fire)] = X52LedColor::Off;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Amber;

    EXPECT_CALL(dev, SetMfdBrightness(42)).Times(1);
    EXPECT_CALL(dev, SetLedBrightness(77)).Times(1);
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::Fire, X52LedColor::Off)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Amber)).Times(1);

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);
    ctrl.Update(0.0f, 1, true);
}

TEST(LedControllerTest, EvaluatesOrderedRulesAndFallsBackToDefault) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    int servoVal = 1;
    int fdVal = 1;
    int servoDr = 0;
    int fdDr = 0;

    ON_CALL(xp, FindDataRef("sim/cockpit2/autopilot/servos_on")).WillByDefault(Return(&servoDr));
    ON_CALL(xp, GetDataRefTypes(&servoDr))
        .WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&servoDr)).WillByDefault([&](void*) { return servoVal; });

    ON_CALL(xp, FindDataRef("sim/cockpit2/autopilot/flight_director_mode")).WillByDefault(Return(&fdDr));
    ON_CALL(xp, GetDataRefTypes(&fdDr))
        .WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&fdDr)).WillByDefault([&](void*) { return fdVal; });

    aircraft::AircraftConfig cfg;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Red;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)] = {
        aircraft::LedRule{
            .dataref = "sim/cockpit2/autopilot/servos_on",
            .op = aircraft::LedCompareOp::Ge,
            .value = 1.0,
            .color = X52LedColor::Green,
            .blink = false,
        },
        aircraft::LedRule{
            .dataref = "sim/cockpit2/autopilot/flight_director_mode",
            .op = aircraft::LedCompareOp::Eq,
            .value = 1.0,
            .color = X52LedColor::Amber,
            .blink = false,
        },
    };

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);

    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Green)).Times(1);
    ctrl.Update(0.0f, 1, true);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Servos off, FD still on -> second rule matches (Amber)
    servoVal = 0;
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Amber)).Times(1);
    ctrl.Update(0.06f, 1);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Both off -> fallback to default (Red)
    fdVal = 0;
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Red)).Times(1);
    ctrl.Update(0.06f, 1);
}

TEST(LedControllerTest, SupportsArrayDataRefsAndAllOperators) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    float gearRatio = 0.5f;
    int intArrVal = 3;
    int floatArrDr = 0;
    int intArrDr = 0;

    ON_CALL(xp, FindDataRef("sim/flightmodel2/gear/deploy_ratio")).WillByDefault(Return(&floatArrDr));
    ON_CALL(xp, GetDataRefTypes(&floatArrDr))
        .WillByDefault(Return(static_cast<int>(xp::DataRefType::FloatArray)));
    ON_CALL(xp, GetDatafArray(&floatArrDr, 0)).WillByDefault([&](void*, int) { return gearRatio; });

    ON_CALL(xp, FindDataRef("sim/test/int_arr")).WillByDefault(Return(&intArrDr));
    ON_CALL(xp, GetDataRefTypes(&intArrDr))
        .WillByDefault(Return(static_cast<int>(xp::DataRefType::IntArray)));
    ON_CALL(xp, GetDataiArray(&intArrDr, 2)).WillByDefault([&](void*, int) { return intArrVal; });

    aircraft::AircraftConfig cfg;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::T1T2)] = X52LedColor::Off;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::T1T2)] = {
        {.dataref = "sim/flightmodel2/gear/deploy_ratio[0]", .op = aircraft::LedCompareOp::Ge, .value = 0.99, .color = X52LedColor::Green, .blink = false},
        {.dataref = "sim/flightmodel2/gear/deploy_ratio[0]", .op = aircraft::LedCompareOp::Gt, .value = 0.01, .color = X52LedColor::Amber, .blink = false},
    };

    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireB)] = X52LedColor::Off;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireB)] = {
        {.dataref = "sim/test/int_arr[2]", .op = aircraft::LedCompareOp::Lt, .value = 2.0, .color = X52LedColor::Red, .blink = false},
        {.dataref = "sim/test/int_arr[2]", .op = aircraft::LedCompareOp::Le, .value = 3.0, .color = X52LedColor::Amber, .blink = false},
        {.dataref = "sim/test/int_arr[2]", .op = aircraft::LedCompareOp::Ne, .value = 5.0, .color = X52LedColor::Green, .blink = false},
    };

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);

    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::T1T2, X52LedColor::Amber)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireB, X52LedColor::Amber)).Times(1);
    ctrl.Update(0.0f, 1, true);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    gearRatio = 1.0f;
    intArrVal = 4; // Lt 2 false, Le 3 false, Ne 5 true -> Green
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::T1T2, X52LedColor::Green)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireB, X52LedColor::Green)).Times(1);
    ctrl.Update(0.06f, 1);
}

TEST(LedControllerTest, FiltersRulesByModeAndEvaluatesImmediatelyOnModeChange) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    int dr = 0;
    ON_CALL(xp, FindDataRef("sim/test/flag")).WillByDefault(Return(&dr));
    ON_CALL(xp, GetDataRefTypes(&dr)).WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&dr)).WillByDefault(Return(1));

    aircraft::AircraftConfig cfg;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Off;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireD)] = {
        {.dataref = "sim/test/flag", .op = aircraft::LedCompareOp::Eq, .value = 1.0, .color = X52LedColor::Green, .blink = false},
    };
    cfg.LedMode(2).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Amber;
    cfg.LedMode(2).rules[static_cast<std::size_t>(X52LedId::FireD)] = {
        {.dataref = "sim/test/flag", .op = aircraft::LedCompareOp::Eq, .value = 1.0, .color = X52LedColor::Red, .blink = false},
    };
    cfg.LedMode(3).states[static_cast<std::size_t>(X52LedId::FireD)] = X52LedColor::Amber;

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);

    // Mode 1 evaluates Mode-1 rule (Green)
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Green)).Times(1);
    ctrl.Update(0.0f, 1, true);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Switching to Mode 2 triggers immediate evaluation even with small dt (Mode-2 rule -> Red)
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Red)).Times(1);
    ctrl.Update(0.01f, 2);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Switching to Mode 3 triggers immediate evaluation and uses Mode-3 default color (Amber)
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireD, X52LedColor::Amber)).Times(1);
    ctrl.Update(0.01f, 3);
}

TEST(LedControllerTest, HandlesSoftwareBlinkingAndIgnoresBlinkOnOffColor) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    int dr = 0;
    ON_CALL(xp, FindDataRef("sim/test/warn")).WillByDefault(Return(&dr));
    ON_CALL(xp, GetDataRefTypes(&dr)).WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&dr)).WillByDefault(Return(1));

    aircraft::AircraftConfig cfg;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireE)] = X52LedColor::Green;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireE)] = {
        {.dataref = "sim/test/warn", .op = aircraft::LedCompareOp::Eq, .value = 1.0, .color = X52LedColor::Red, .blink = true},
    };
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::Throttle)] = X52LedColor::On;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::Throttle)] = {
        {.dataref = "sim/test/warn", .op = aircraft::LedCompareOp::Eq, .value = 1.0, .color = X52LedColor::Off, .blink = true},
    };

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);

    // Initial blink phase is ON -> Red for FireE, Off for Throttle
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireE, X52LedColor::Red)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::Throttle, X52LedColor::Off)).Times(1);
    ctrl.Update(0.0f, 1, true);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // After 250ms, blink phase toggles OFF -> FireE becomes Off
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireE, X52LedColor::Off)).Times(1);
    ctrl.Update(0.25f, 1);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // After another 250ms, blink phase toggles ON -> FireE returns to Red
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireE, X52LedColor::Red)).Times(1);
    ctrl.Update(0.25f, 1);
}

TEST(LedControllerTest, CachesResolvedDataRefsAndRetriesUnresolvedHandles) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    int customDr = 0;
    bool registered = false;
    EXPECT_CALL(xp, FindDataRef("custom/late/dataref"))
        .Times(3) // initial miss, 2s timer miss, then NotifyDataRefsAdded hit
        .WillRepeatedly([&](const std::string&) -> void* { return registered ? &customDr : nullptr; });
    ON_CALL(xp, GetDataRefTypes(&customDr))
        .WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&customDr)).WillByDefault(Return(1));

    aircraft::AircraftConfig cfg;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Red;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)] = {
        {.dataref = "custom/late/dataref", .op = aircraft::LedCompareOp::Eq, .value = 1.0, .color = X52LedColor::Green, .blink = false},
    };

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);

    // 1st FindDataRef -> nullptr, falls back to Red
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Red)).Times(1);
    ctrl.Update(0.0f, 1, true);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Before 2s elapsed, does not spam FindDataRef
    ctrl.Update(0.1f, 1);
    ctrl.Update(0.1f, 1);

    // Crossing 2s retry interval triggers 2nd FindDataRef (still nullptr)
    ctrl.Update(1.9f, 1);

    // Late registration + NotifyDataRefsAdded triggers 3rd FindDataRef -> resolves & caches!
    registered = true;
    ctrl.NotifyDataRefsAdded();
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Green)).Times(1);
    ctrl.Update(0.05f, 1);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Subsequent updates reuse cached handle without calling FindDataRef again
    ctrl.Update(2.5f, 1);
}

TEST(LedControllerTest, RapidlyBlinksIdentifiedLedAndRestoresOnSwitchOrClear) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    LedController ctrl(dev, xp);

    // Start identifying FireA configured as Amber -> starts ON (Amber)
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Amber)).Times(1);
    ctrl.SetIdentifyLed(X52LedId::FireA, X52LedColor::Amber, 100);
    ASSERT_TRUE(ctrl.IdentifiedLed().has_value());
    EXPECT_EQ(*ctrl.IdentifiedLed(), X52LedId::FireA);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // After 90 ms -> toggles OFF
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Off)).Times(1);
    ctrl.UpdateIdentify(0.09f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // After another 90 ms -> toggles ON (Amber)
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Amber)).Times(1);
    ctrl.UpdateIdentify(0.09f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Switching to FireB (currently Off) restores FireA to Amber and flashes FireB as Green
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Amber)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireB, X52LedColor::Green)).Times(1);
    ctrl.SetIdentifyLed(X52LedId::FireB, X52LedColor::Off, 100);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Toggle FireB off after 90 ms, then ClearIdentifyLed restores FireB to Off
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireB, X52LedColor::Off)).Times(1);
    ctrl.UpdateIdentify(0.09f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetLedColor(X52LedId::FireB, X52LedColor::Off)).Times(1);
    ctrl.ClearIdentifyLed();
    EXPECT_FALSE(ctrl.IdentifiedLed().has_value());
}

TEST(LedControllerTest, IdentifyBoostsZeroBrightnessAndUsesOnForOffSingleColorLed) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    LedController ctrl(dev, xp);

    // Single-color Fire configured as Off + brightness 0 -> boosts brightness to 100 and flashes On
    EXPECT_CALL(dev, SetLedBrightness(100)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::Fire, X52LedColor::On)).Times(1);
    ctrl.SetIdentifyLed(X52LedId::Fire, X52LedColor::Off, 0);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Clearing restores Fire to Off and brightness back to 0
    EXPECT_CALL(dev, SetLedColor(X52LedId::Fire, X52LedColor::Off)).Times(1);
    EXPECT_CALL(dev, SetLedBrightness(0)).Times(1);
    ctrl.ClearIdentifyLed();
}

TEST(LedControllerTest, DefaultStateBlinkTogglesWhenNoRuleMatchesAndIsOverriddenByRule) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;

    int dr = 0;
    int drValue = 0;
    ON_CALL(xp, FindDataRef("sim/test/override")).WillByDefault(Return(&dr));
    ON_CALL(xp, GetDataRefTypes(&dr)).WillByDefault(Return(static_cast<int>(xp::DataRefType::Int)));
    ON_CALL(xp, GetDatai(&dr)).WillByDefault([&](void*) { return drValue; });

    aircraft::AircraftConfig cfg;
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::FireA)] = X52LedColor::Amber;
    cfg.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::FireA)] = true;
    cfg.LedMode(1).rules[static_cast<std::size_t>(X52LedId::FireA)] = {
        {.dataref = "sim/test/override", .op = aircraft::LedCompareOp::Eq, .value = 1.0, .color = X52LedColor::Green, .blink = false},
    };
    // Off default state must remain Off even if stateBlinks is true
    cfg.LedMode(1).states[static_cast<std::size_t>(X52LedId::Throttle)] = X52LedColor::Off;
    cfg.LedMode(1).stateBlinks[static_cast<std::size_t>(X52LedId::Throttle)] = true;

    LedController ctrl(dev, xp);
    ctrl.SetConfig(cfg);

    // Initial blink phase ON -> FireA is Amber, Throttle is Off
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Amber)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::Throttle, X52LedColor::Off)).Times(1);
    ctrl.Update(0.0f, 1, true);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // After 250ms, blink phase OFF -> FireA becomes Off
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Off)).Times(1);
    EXPECT_CALL(dev, SetLedColor(X52LedId::Throttle, X52LedColor::Off)).Times(1);
    ctrl.Update(0.25f, 1);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Matching rule with blink=false overrides default blink even during OFF phase
    drValue = 1;
    EXPECT_CALL(dev, SetLedColor(_, _)).Times(AnyNumber());
    EXPECT_CALL(dev, SetLedColor(X52LedId::FireA, X52LedColor::Green)).Times(1);
    ctrl.Update(0.05f, 1);
}

} // namespace
} // namespace x52::engine
