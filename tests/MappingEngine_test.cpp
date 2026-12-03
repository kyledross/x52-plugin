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

#include "aircraft/AircraftDetector.h"
#include "engine/DataRefUtils.h"
#include "engine/MappingEngine.h"
#include "engine/MfdPresenter.h"
#include "MockX52Device.h"
#include "MockXPlaneApi.h"

#include <gtest/gtest.h>

namespace x52::engine {
namespace {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

TEST(DataRefUtilsTest, ParsesScalarAndIndexedArrayNames) {
    const auto scalar = ParseDataRef("sim/cockpit/autopilot/heading_mag");
    EXPECT_EQ(scalar.name, "sim/cockpit/autopilot/heading_mag");
    EXPECT_EQ(scalar.index, -1);

    const auto array = ParseDataRef("sim/cockpit2/switches/generic_lights_switch[12]");
    EXPECT_EQ(array.name, "sim/cockpit2/switches/generic_lights_switch");
    EXPECT_EQ(array.index, 12);

    const auto neg = ParseDataRef("sim/test/arr[-1]");
    EXPECT_EQ(neg.name, "sim/test/arr[-1]");
    EXPECT_EQ(neg.index, -1);

    const auto bad = ParseDataRef("sim/test/arr[abc]");
    EXPECT_EQ(bad.name, "sim/test/arr[abc]");
    EXPECT_EQ(bad.index, -1);
}

TEST(MappingEngineTest, ExecutesModeAndShiftedCommandOnceAndCommandHoldSafely) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int cmdOnceToken = 1;
    int cmdHoldToken = 2;

    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 2,
        .mode = 1,
        .shifted = false,
        .description = "Once Action",
        .type = aircraft::MappingBehavior::CommandOnce,
        .target = "sim/test/once",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 2,
        .mode = 2,
        .shifted = true,
        .description = "Hold Action",
        .type = aircraft::MappingBehavior::CommandHold,
        .target = "sim/test/hold",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    engine.SetAircraftConfig(cfg);

    EXPECT_CALL(xp, FindCommand("sim/test/once")).WillOnce(Return(&cmdOnceToken));
    EXPECT_CALL(xp, CommandOnce(&cmdOnceToken)).Times(1);
    const auto res1 = engine.HandleButtonEvent({2, true, 1, false});
    EXPECT_TRUE(res1.matched);
    EXPECT_EQ(res1.mfdDescription, "Once Action");
    engine.HandleButtonEvent({2, false, 1, false});

    // Press in Mode 2 + Shifted, then release after switching to Mode 1 unshifted.
    EXPECT_CALL(xp, FindCommand("sim/test/hold")).WillOnce(Return(&cmdHoldToken));
    EXPECT_CALL(xp, CommandBegin(&cmdHoldToken)).Times(1);
    EXPECT_CALL(xp, CommandEnd(&cmdHoldToken)).Times(1);
    const auto res2 = engine.HandleButtonEvent({2, true, 2, true});
    EXPECT_TRUE(res2.matched);
    EXPECT_EQ(res2.mfdDescription, "Hold Action");
    engine.HandleButtonEvent({2, false, 1, false});
}

TEST(MappingEngineTest, SetsAndAdjustsScalarAndArrayDataRefsWithClamping) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int drInt = 1;
    int drFloatArr = 2;
    int drIntArr = 3;

    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 3,
        .mode = 1,
        .shifted = false,
        .description = "Set Int",
        .type = aircraft::MappingBehavior::SetDataRef,
        .target = "sim/test/int_val",
        .value = 42.0,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 4,
        .mode = 1,
        .shifted = false,
        .description = "Inc Float Arr",
        .type = aircraft::MappingBehavior::AdjustDataRef,
        .target = "sim/test/float_arr[3]",
        .value = 0.25,
        .min = 0.0,
        .max = 1.0,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 6,
        .mode = 1,
        .shifted = false,
        .description = "Dec Int Arr",
        .type = aircraft::MappingBehavior::AdjustDataRef,
        .target = "sim/test/int_arr[1]",
        .value = -5.0,
        .min = 0.0,
        .max = 10.0,
    });
    engine.SetAircraftConfig(cfg);

    EXPECT_CALL(xp, FindDataRef("sim/test/int_val")).WillOnce(Return(&drInt));
    EXPECT_CALL(xp, CanWriteDataRef(&drInt)).WillOnce(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drInt)).WillOnce(Return(static_cast<int>(xp::DataRefType::Int)));
    EXPECT_CALL(xp, SetDatai(&drInt, 42)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({3, true, 1, false}).matched);

    // FloatArray clamped at max = 1.0 (0.9 + 0.25 -> 1.0)
    EXPECT_CALL(xp, FindDataRef("sim/test/float_arr")).WillOnce(Return(&drFloatArr));
    EXPECT_CALL(xp, CanWriteDataRef(&drFloatArr)).WillOnce(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drFloatArr))
        .WillOnce(Return(static_cast<int>(xp::DataRefType::FloatArray)));
    EXPECT_CALL(xp, GetDatafArray(&drFloatArr, 3)).WillOnce(Return(0.9f));
    EXPECT_CALL(xp, SetDatafArray(&drFloatArr, 1.0f, 3)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({4, true, 1, false}).matched);

    // IntArray clamped at min = 0 (2 - 5 -> 0)
    EXPECT_CALL(xp, FindDataRef("sim/test/int_arr")).WillOnce(Return(&drIntArr));
    EXPECT_CALL(xp, CanWriteDataRef(&drIntArr)).WillOnce(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drIntArr))
        .WillOnce(Return(static_cast<int>(xp::DataRefType::IntArray)));
    EXPECT_CALL(xp, GetDataiArray(&drIntArr, 1)).WillOnce(Return(2));
    EXPECT_CALL(xp, SetDataiArray(&drIntArr, 0, 1)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({6, true, 1, false}).matched);
}

TEST(MappingEngineTest, AdjustDataRefWithWrapWrapsBetweenLimitsAndRespectsEpsilon) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int drHdg = 1;
    int drFloat = 2;
    int drIntArr = 3;

    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 17,
        .mode = 1,
        .shifted = false,
        .description = "HDG Up",
        .type = aircraft::MappingBehavior::AdjustDataRefWrap,
        .target = "sim/test/hdg",
        .value = 1.0,
        .min = 0.0,
        .max = 359.0,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 16,
        .mode = 1,
        .shifted = false,
        .description = "HDG Dn",
        .type = aircraft::MappingBehavior::AdjustDataRefWrap,
        .target = "sim/test/hdg",
        .value = -1.0,
        .min = 0.0,
        .max = 359.0,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 7,
        .mode = 1,
        .shifted = false,
        .description = "Float Wrap",
        .type = aircraft::MappingBehavior::AdjustDataRefWrap,
        .target = "sim/test/flt",
        .value = 0.1,
        .min = 0.0,
        .max = 1.0,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 8,
        .mode = 1,
        .shifted = false,
        .description = "Arr Wrap",
        .type = aircraft::MappingBehavior::AdjustDataRefWrap,
        .target = "sim/test/arr[2]",
        .value = -1.0,
        .min = 0.0,
        .max = 4.0,
    });
    engine.SetAircraftConfig(cfg);
    aircraft::GlobalSettings gs{};
    gs.mouse.enabled = false;
    engine.SetGlobalSettings(gs);

    // 359 + 1 -> wraps to 0
    EXPECT_CALL(xp, FindDataRef("sim/test/hdg")).WillRepeatedly(Return(&drHdg));
    EXPECT_CALL(xp, CanWriteDataRef(&drHdg)).WillRepeatedly(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drHdg)).WillRepeatedly(Return(static_cast<int>(xp::DataRefType::Int)));
    EXPECT_CALL(xp, GetDatai(&drHdg)).WillOnce(Return(359));
    EXPECT_CALL(xp, SetDatai(&drHdg, 0)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({17, true, 1, false}).matched);

    // 0 - 1 -> wraps to 359
    EXPECT_CALL(xp, GetDatai(&drHdg)).WillOnce(Return(0));
    EXPECT_CALL(xp, SetDatai(&drHdg, 359)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({16, true, 1, false}).matched);

    // 0.9f + 0.1 -> ~1.0 (must NOT wrap prematurely to 0.0)
    // 1.0f + 0.1 -> 1.1 > 1.0 -> wraps to 0.0
    EXPECT_CALL(xp, FindDataRef("sim/test/flt")).WillRepeatedly(Return(&drFloat));
    EXPECT_CALL(xp, CanWriteDataRef(&drFloat)).WillRepeatedly(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drFloat)).WillRepeatedly(Return(static_cast<int>(xp::DataRefType::Float)));
    EXPECT_CALL(xp, GetDataf(&drFloat)).WillOnce(Return(0.9f)).WillOnce(Return(1.0f));
    EXPECT_CALL(xp, SetDataf(&drFloat, 1.0f)).Times(1);
    EXPECT_CALL(xp, SetDataf(&drFloat, 0.0f)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({7, true, 1, false}).matched);
    EXPECT_TRUE(engine.HandleButtonEvent({7, true, 1, false}).matched);

    // IntArray[2]: 0 - 1 -> wraps to 4
    EXPECT_CALL(xp, FindDataRef("sim/test/arr")).WillOnce(Return(&drIntArr));
    EXPECT_CALL(xp, CanWriteDataRef(&drIntArr)).WillOnce(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drIntArr)).WillOnce(Return(static_cast<int>(xp::DataRefType::IntArray)));
    EXPECT_CALL(xp, GetDataiArray(&drIntArr, 2)).WillOnce(Return(0));
    EXPECT_CALL(xp, SetDataiArray(&drIntArr, 4, 2)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({8, true, 1, false}).matched);
}

TEST(MappingEngineTest, SuppressesActionsWhenUiOpenOrClutchEngaged) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int cmdHoldToken = 10;
    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 0,
        .mode = 1,
        .shifted = false,
        .description = "Trigger Hold",
        .type = aircraft::MappingBehavior::CommandHold,
        .target = "sim/test/trig",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    engine.SetAircraftConfig(cfg);

    aircraft::GlobalSettings gs;
    gs.clutchEnabled = true;
    gs.clutchLatched = true;
    engine.SetGlobalSettings(gs);

    // Hold command, then engage latched Clutch -> CommandEnd should fire immediately.
    EXPECT_CALL(xp, FindCommand("sim/test/trig")).WillRepeatedly(Return(&cmdHoldToken));
    EXPECT_CALL(xp, CommandBegin(&cmdHoldToken)).Times(1);
    EXPECT_CALL(xp, CommandEnd(&cmdHoldToken)).Times(1);
    engine.HandleButtonEvent({0, true, 1, false});

    const auto clutchOn = engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), true, 1, false});
    EXPECT_TRUE(clutchOn.clutchStateChanged);
    EXPECT_TRUE(engine.IsClutchEngaged());
    engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), false, 1, false});

    // While Clutch is engaged, pressing button 0 previews description without calling CommandBegin.
    EXPECT_CALL(xp, CommandBegin(_)).Times(0);
    const auto preview = engine.HandleButtonEvent({0, true, 1, false});
    EXPECT_TRUE(preview.matched);
    EXPECT_EQ(preview.mfdDescription, "Trigger Hold");

    // Disengage latched Clutch, then test UI suppression.
    engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), true, 1, false});
    EXPECT_FALSE(engine.IsClutchEngaged());

    engine.SetUiSuppressed(true);
    EXPECT_CALL(xp, CommandBegin(_)).Times(0);
    const auto suppressed = engine.HandleButtonEvent({0, true, 1, false});
    EXPECT_FALSE(suppressed.matched);

    const auto suppressedClutch =
        engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), true, 1, false});
    EXPECT_FALSE(suppressedClutch.clutchStateChanged);
    EXPECT_FALSE(engine.IsClutchEngaged());
}

TEST(MappingEngineTest, MomentaryClutchAndLatchedToMomentaryTransitionDisengagesCleanly) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    aircraft::GlobalSettings gs;
    gs.clutchEnabled = true;
    gs.clutchLatched = false;
    engine.SetGlobalSettings(gs);

    // Momentary press engages, release disengages
    EXPECT_TRUE(engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), true, 1, false}).clutchStateChanged);
    EXPECT_TRUE(engine.IsClutchEngaged());
    EXPECT_TRUE(engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), false, 1, false}).clutchStateChanged);
    EXPECT_FALSE(engine.IsClutchEngaged());

    // Switch to latched, engage and release physical button
    gs.clutchLatched = true;
    engine.SetGlobalSettings(gs);
    engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), true, 1, false});
    engine.HandleButtonEvent({static_cast<int>(X52Button::Clutch), false, 1, false});
    ASSERT_TRUE(engine.IsClutchEngaged());

    // Switching settings back to momentary while button is not held must disengage Clutch
    gs.clutchLatched = false;
    engine.SetGlobalSettings(gs);
    EXPECT_FALSE(engine.IsClutchEngaged());
}

TEST(MappingEngineTest, CachesCommandAndDataRefHandlesAndRetriesUnresolvedAfterNotification) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int cmdToken = 1;
    int drToken = 2;
    bool registered = false;

    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 2,
        .mode = 1,
        .shifted = false,
        .description = "Cached Cmd",
        .type = aircraft::MappingBehavior::CommandOnce,
        .target = "custom/cmd",
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = 3,
        .mode = 1,
        .shifted = false,
        .description = "Cached DataRef",
        .type = aircraft::MappingBehavior::SetDataRef,
        .target = "custom/dr",
        .value = 1.0,
    });
    engine.SetAircraftConfig(cfg);

    // First attempt before registration fails; after registration, handle is resolved once and reused.
    EXPECT_CALL(xp, FindCommand("custom/cmd"))
        .Times(2)
        .WillRepeatedly([&](const std::string&) -> void* { return registered ? &cmdToken : nullptr; });
    EXPECT_CALL(xp, CommandOnce(&cmdToken)).Times(2);

    EXPECT_CALL(xp, FindDataRef("custom/dr"))
        .Times(2)
        .WillRepeatedly([&](const std::string&) -> void* { return registered ? &drToken : nullptr; });
    EXPECT_CALL(xp, CanWriteDataRef(&drToken)).WillOnce(Return(true));
    EXPECT_CALL(xp, GetDataRefTypes(&drToken)).WillOnce(Return(static_cast<int>(xp::DataRefType::Int)));
    EXPECT_CALL(xp, SetDatai(&drToken, 1)).Times(2);

    engine.HandleButtonEvent({2, true, 1, false});
    engine.HandleButtonEvent({3, true, 1, false});

    registered = true;
    engine.NotifyDataRefsAdded();

    engine.HandleButtonEvent({2, true, 1, false});
    engine.HandleButtonEvent({2, true, 1, false}); // uses cached command handle
    engine.HandleButtonEvent({3, true, 1, false});
    engine.HandleButtonEvent({3, true, 1, false}); // uses cached dataref handle
}

TEST(MfdPresenterTest, FormatsDisplayAndDeduplicatesClockSync) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MfdPresenter presenter(dev);

    EXPECT_CALL(dev, SetMfdLine(0, "Landing Gear Up")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Cessna Skyhawk (")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(true)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(false)).Times(1);

    presenter.UpdateDisplay(true, false, "Cessna Skyhawk (G1000)", "Landing Gear Up");

    EXPECT_CALL(dev, SetMfdLine(0, "Landing Gear Up")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Cessna Skyhawk (")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "[Clutch]")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(true)).Times(1);

    presenter.UpdateDisplay(false, true, "Cessna Skyhawk (G1000)", "Landing Gear Up");

    EXPECT_CALL(dev, SetMfdLine(0, "X52 Pro Config")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Copyright 2026")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "Kyle D. Ross")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(false)).Times(1);

    presenter.UpdateDisplay(false, false, "", "");

    aircraft::GlobalSettings gs;
    gs.clockSource = aircraft::ClockSource::System;
    const std::time_t sampleTime = 1796144400; // fixed timestamp

    EXPECT_CALL(dev, SetClock(_)).Times(1);
    EXPECT_CALL(dev, SetDate(_)).Times(1);
    presenter.SyncClockAndDate(gs, xp, sampleTime, false);
    // Second call with identical minute/date is deduplicated
    presenter.SyncClockAndDate(gs, xp, sampleTime, false);
}

TEST(MfdPresenterTest, SyncsSimulatorZuluClockAndAdjustsUtcDateAcrossMidnight) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MfdPresenter presenter(dev);

    int zuluDr = 1;
    int localDr = 2;
    int daysDr = 3;
    EXPECT_CALL(xp, FindDataRef("sim/time/zulu_time_sec")).WillOnce(Return(&zuluDr));
    EXPECT_CALL(xp, FindDataRef("sim/time/local_time_sec")).WillOnce(Return(&localDr));
    EXPECT_CALL(xp, FindDataRef("sim/time/local_date_days")).WillOnce(Return(&daysDr));

    // Local time is 21:00 on Jan 10 (dayOfYear=9), while Zulu time is 02:30 next day (Jan 11).
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(2.5f * 3600.0f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(21.0f * 3600.0f));
    EXPECT_CALL(xp, GetDatai(&daysDr)).WillOnce(Return(9));

    X52ClockConfig capturedClock{};
    X52DateConfig capturedDate{};
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&capturedClock));
    EXPECT_CALL(dev, SetDate(_)).WillOnce(::testing::SaveArg<0>(&capturedDate));

    aircraft::GlobalSettings gs;
    gs.clockSource = aircraft::ClockSource::Simulator;
    const std::time_t sample2026 = 1781481600; // 2026 UTC year reference
    presenter.SyncClockAndDate(gs, xp, sample2026, true);

    EXPECT_EQ(capturedClock.clock1Hour, 2);
    EXPECT_EQ(capturedClock.clock1Minute, 30);
    EXPECT_EQ(capturedDate.year2Digit, 26);
    EXPECT_EQ(capturedDate.month, 1);
    EXPECT_EQ(capturedDate.day, 11);
}

TEST(MfdPresenterTest, AppliesShutdownStateWithLedsOffAndCenteredDefaultMfdText) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    EXPECT_CALL(dev, SetMfdBrightness(0)).Times(1);
    EXPECT_CALL(dev, SetLedBrightness(0)).Times(1);
    for (std::size_t i = 0; i < kLedCount; ++i) {
        EXPECT_CALL(dev, SetLedColor(static_cast<X52LedId>(i), X52LedColor::Off)).Times(1);
    }
    EXPECT_CALL(dev, SetShiftIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetMfdLine(0, "X52 Professional")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "  Space/Flight")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "   H.O.T.A.S.")).Times(1);

    presenter.ApplyShutdownState();
}

TEST(AircraftDetectorTest, EmitsOnlyOnChange) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    aircraft::AircraftDetector detector(xp);

    int pathDr = 1;
    int nameDr = 2;
    EXPECT_CALL(xp, FindDataRef("sim/aircraft/view/acf_relative_path")).WillRepeatedly(Return(&pathDr));
    EXPECT_CALL(xp, FindDataRef("sim/aircraft/view/acf_ui_name")).WillRepeatedly(Return(&nameDr));

    EXPECT_CALL(xp, GetDatabString(&pathDr, _))
        .WillOnce(Return("Aircraft/C172.acf"))
        .WillOnce(Return("Aircraft/C172.acf"))
        .WillOnce(Return("Aircraft/F16.acf"));
    EXPECT_CALL(xp, GetDatabString(&nameDr, _))
        .WillOnce(Return("Cessna 172"))
        .WillOnce(Return("Cessna 172"))
        .WillOnce(Return("F-16C"));

    const auto first = detector.Poll();
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->uiName, "Cessna 172");

    EXPECT_FALSE(detector.Poll().has_value());

    const auto switched = detector.Poll();
    ASSERT_TRUE(switched.has_value());
    EXPECT_EQ(switched->relativePath, "Aircraft/F16.acf");
}

TEST(MappingEngineTest, SuppressesMouseClickButtonWhenMouseEmulationEnabled) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int cmdToken = 1;
    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = static_cast<int>(X52Button::MouseClick),
        .mode = 1,
        .shifted = false,
        .description = "Legacy Click",
        .type = aircraft::MappingBehavior::CommandOnce,
        .target = "sim/test/click",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    engine.SetAircraftConfig(cfg);

    // Enabled by default: MouseClick is reserved for mouse emulation and not dispatched.
    EXPECT_CALL(xp, CommandOnce(_)).Times(0);
    const auto suppressed = engine.HandleButtonEvent(
        {static_cast<int>(X52Button::MouseClick), true, 1, false});
    EXPECT_FALSE(suppressed.matched);
    EXPECT_TRUE(suppressed.mfdDescription.empty());

    // When mouse emulation is disabled, MouseClick behaves as a normal mapped button.
    aircraft::GlobalSettings gs{};
    gs.mouse.enabled = false;
    engine.SetGlobalSettings(gs);
    EXPECT_CALL(xp, FindCommand("sim/test/click")).WillOnce(Return(&cmdToken));
    EXPECT_CALL(xp, CommandOnce(&cmdToken)).Times(1);
    const auto dispatched = engine.HandleButtonEvent(
        {static_cast<int>(X52Button::MouseClick), true, 1, false});
    EXPECT_TRUE(dispatched.matched);
    EXPECT_EQ(dispatched.mfdDescription, "Legacy Click");
}

TEST(MappingEngineTest, OverridesScrollWheelAndOptionalScrollPressWithoutDeletingMappings) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int scrollUpCmd = 1;
    int scrollPressCmd = 2;
    aircraft::AircraftConfig cfg;
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = static_cast<int>(X52Button::ScrollUp),
        .mode = 1,
        .shifted = false,
        .description = "Scroll Up Action",
        .type = aircraft::MappingBehavior::CommandOnce,
        .target = "sim/test/scroll_up",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    cfg.mappings.push_back(aircraft::ButtonMapping{
        .button = static_cast<int>(X52Button::ScrollPress),
        .mode = 1,
        .shifted = false,
        .description = "Scroll Press Action",
        .type = aircraft::MappingBehavior::CommandOnce,
        .target = "sim/test/scroll_press",
        .value = std::nullopt,
        .min = std::nullopt,
        .max = std::nullopt,
    });
    engine.SetAircraftConfig(cfg);

    // Default: mouse enabled, scrollClickRightClick=true -> both ScrollUp and ScrollPress are overridden without deleting mappings.
    EXPECT_CALL(xp, CommandOnce(&scrollUpCmd)).Times(0);
    EXPECT_CALL(xp, CommandOnce(&scrollPressCmd)).Times(0);
    EXPECT_FALSE(engine.HandleButtonEvent({static_cast<int>(X52Button::ScrollUp), true, 1, false}).matched);
    EXPECT_FALSE(engine.HandleButtonEvent({static_cast<int>(X52Button::ScrollPress), true, 1, false}).matched);
    EXPECT_NE(engine.ActiveAircraftConfig().FindMapping(static_cast<int>(X52Button::ScrollPress), 1, false), nullptr);

    // Disabling scrollClickRightClick restores ScrollPress mapping immediately.
    aircraft::GlobalSettings gs{};
    gs.mouse.enabled = true;
    gs.mouse.scrollClickRightClick = false;
    engine.SetGlobalSettings(gs);
    EXPECT_CALL(xp, FindCommand("sim/test/scroll_press")).WillOnce(Return(&scrollPressCmd));
    EXPECT_CALL(xp, CommandOnce(&scrollPressCmd)).Times(1);
    EXPECT_TRUE(engine.HandleButtonEvent({static_cast<int>(X52Button::ScrollPress), true, 1, false}).matched);

    // Re-enabling scrollClickRightClick suppresses ScrollPress again.
    gs.mouse.scrollClickRightClick = true;
    engine.SetGlobalSettings(gs);
    EXPECT_CALL(xp, CommandOnce(&scrollPressCmd)).Times(0);
    EXPECT_FALSE(engine.HandleButtonEvent({static_cast<int>(X52Button::ScrollPress), true, 1, false}).matched);
}

TEST(MappingEngineTest, IgnoresFirmwareReservedMfdButtonsWhileAllowingMfdWheels) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int reservedCmd = 1;
    int wheelCmd = 2;
    aircraft::AircraftConfig cfg;
    for (X52Button btn : {X52Button::MfdFunction, X52Button::MfdStartStop, X52Button::MfdReset}) {
        cfg.mappings.push_back(aircraft::ButtonMapping{
            .button = static_cast<int>(btn),
            .mode = 1,
            .shifted = false,
            .description = "Reserved",
            .type = aircraft::MappingBehavior::CommandOnce,
            .target = "sim/test/reserved",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        });
    }
    for (X52Button btn : {X52Button::MfdPgUp, X52Button::MfdPgDn, X52Button::MfdWheelUp,
                          X52Button::MfdWheelDn, X52Button::MfdWheelSelect}) {
        cfg.mappings.push_back(aircraft::ButtonMapping{
            .button = static_cast<int>(btn),
            .mode = 1,
            .shifted = false,
            .description = "MFD Wheel",
            .type = aircraft::MappingBehavior::CommandOnce,
            .target = "sim/test/mfd_wheel",
            .value = std::nullopt,
            .min = std::nullopt,
            .max = std::nullopt,
        });
    }
    engine.SetAircraftConfig(cfg);

    EXPECT_CALL(xp, CommandOnce(&reservedCmd)).Times(0);
    for (X52Button btn : {X52Button::MfdFunction, X52Button::MfdStartStop, X52Button::MfdReset}) {
        const auto res = engine.HandleButtonEvent({static_cast<int>(btn), true, 1, false});
        EXPECT_FALSE(res.matched);
        EXPECT_TRUE(res.mfdDescription.empty());
    }

    EXPECT_CALL(xp, FindCommand("sim/test/mfd_wheel")).WillOnce(Return(&wheelCmd));
    EXPECT_CALL(xp, CommandOnce(&wheelCmd)).Times(5);
    for (X52Button btn : {X52Button::MfdPgUp, X52Button::MfdPgDn, X52Button::MfdWheelUp,
                          X52Button::MfdWheelDn, X52Button::MfdWheelSelect}) {
        const auto res = engine.HandleButtonEvent({static_cast<int>(btn), true, 1, false});
        EXPECT_TRUE(res.matched);
        EXPECT_EQ(res.mfdDescription, "MFD Wheel");
    }
}

} // namespace
} // namespace x52::engine
