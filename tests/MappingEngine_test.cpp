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

#include <limits>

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

TEST(MappingEngineTest, SuppressesActionsWhenUiOpenOrButtonInfoEngaged) {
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
    gs.buttonInfoEnabled = true;
    gs.buttonInfoLatched = true;
    engine.SetGlobalSettings(gs);

    // Hold command, then engage latched Button Info -> CommandEnd should fire immediately.
    EXPECT_CALL(xp, FindCommand("sim/test/trig")).WillRepeatedly(Return(&cmdHoldToken));
    EXPECT_CALL(xp, CommandBegin(&cmdHoldToken)).Times(1);
    EXPECT_CALL(xp, CommandEnd(&cmdHoldToken)).Times(1);
    engine.HandleButtonEvent({0, true, 1, false});

    const auto buttonInfoOn = engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), true, 1, false});
    EXPECT_TRUE(buttonInfoOn.buttonInfoStateChanged);
    EXPECT_TRUE(engine.IsButtonInfoEngaged());
    engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), false, 1, false});

    // While Button Info is engaged, pressing button 0 previews description without calling CommandBegin.
    EXPECT_CALL(xp, CommandBegin(_)).Times(0);
    const auto preview = engine.HandleButtonEvent({0, true, 1, false});
    EXPECT_TRUE(preview.matched);
    EXPECT_EQ(preview.mfdDescription, "Trigger Hold");

    // Disengage latched Button Info, then test UI suppression.
    engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), true, 1, false});
    EXPECT_FALSE(engine.IsButtonInfoEngaged());

    engine.SetUiSuppressed(true);
    EXPECT_CALL(xp, CommandBegin(_)).Times(0);
    const auto suppressed = engine.HandleButtonEvent({0, true, 1, false});
    EXPECT_FALSE(suppressed.matched);

    const auto suppressedButtonInfo =
        engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), true, 1, false});
    EXPECT_FALSE(suppressedButtonInfo.buttonInfoStateChanged);
    EXPECT_FALSE(engine.IsButtonInfoEngaged());
}

TEST(MappingEngineTest, MomentaryButtonInfoAndLatchedToMomentaryTransitionDisengagesCleanly) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    aircraft::GlobalSettings gs;
    gs.buttonInfoEnabled = true;
    gs.buttonInfoLatched = false;
    engine.SetGlobalSettings(gs);

    // Momentary press engages, release disengages
    EXPECT_TRUE(engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), true, 1, false}).buttonInfoStateChanged);
    EXPECT_TRUE(engine.IsButtonInfoEngaged());
    EXPECT_TRUE(engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), false, 1, false}).buttonInfoStateChanged);
    EXPECT_FALSE(engine.IsButtonInfoEngaged());

    // Switch to latched, engage and release physical button
    gs.buttonInfoLatched = true;
    engine.SetGlobalSettings(gs);
    engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), true, 1, false});
    engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), false, 1, false});
    ASSERT_TRUE(engine.IsButtonInfoEngaged());

    // Switching settings back to momentary while button is not held must disengage Button Info
    gs.buttonInfoLatched = false;
    engine.SetGlobalSettings(gs);
    EXPECT_FALSE(engine.IsButtonInfoEngaged());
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

TEST(MappingEngineTest, SyncModeFiresEnterOnStartupAndLeaveBeforeEnterOnTransition) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int cmdM2Enter = 1;
    int cmdM2Leave = 2;
    int cmdM3Enter = 3;

    aircraft::AircraftConfig cfg;
    cfg.aircraftRelativePath = "Aircraft/Test.acf";
    cfg.ModeAction(1).enterCommand = "   "; // whitespace-only is ignored silently
    cfg.ModeAction(2).enterCommand = "sim/mode2/enter";
    cfg.ModeAction(2).leaveCommand = "sim/mode2/leave";
    cfg.ModeAction(3).enterCommand = "sim/mode3/enter";
    engine.SetAircraftConfig(cfg);

    ON_CALL(xp, FindCommand("sim/mode2/enter")).WillByDefault(Return(&cmdM2Enter));
    ON_CALL(xp, FindCommand("sim/mode2/leave")).WillByDefault(Return(&cmdM2Leave));
    ON_CALL(xp, FindCommand("sim/mode3/enter")).WillByDefault(Return(&cmdM3Enter));

    // Initial sync in Mode 2 fires only Mode 2 enter command.
    EXPECT_CALL(xp, CommandOnce(&cmdM2Enter)).Times(1);
    engine.SyncMode(2);
    // Repeated sync in the same mode is a no-op.
    engine.SyncMode(2);
    ::testing::Mock::VerifyAndClearExpectations(&xp);

    // Transitioning 2 -> 3 fires Mode 2 leave strictly before Mode 3 enter.
    {
        ::testing::InSequence seq;
        EXPECT_CALL(xp, CommandOnce(&cmdM2Leave)).Times(1);
        EXPECT_CALL(xp, CommandOnce(&cmdM3Enter)).Times(1);
    }
    engine.SyncMode(3);
    ::testing::Mock::VerifyAndClearExpectations(&xp);

    // Transitioning 3 -> 1 with missing Mode 3 leave and empty Mode 1 enter is a no-op.
    EXPECT_CALL(xp, CommandOnce(_)).Times(0);
    engine.SyncMode(1);
}

TEST(MappingEngineTest, SyncModeHandlesMissingCommandsSuppressionAndConfigReset) {
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MappingEngine engine(xp);

    int cmdM1Enter = 1;
    int cmdM2Enter = 2;

    aircraft::AircraftConfig cfg;
    cfg.aircraftRelativePath = "Aircraft/Test.acf";
    cfg.ModeAction(1).enterCommand = "sim/mode1/enter";
    cfg.ModeAction(1).leaveCommand = "sim/missing/leave";
    cfg.ModeAction(2).enterCommand = "sim/mode2/enter";
    engine.SetAircraftConfig(cfg);

    ON_CALL(xp, FindCommand("sim/mode1/enter")).WillByDefault(Return(&cmdM1Enter));
    ON_CALL(xp, FindCommand("sim/missing/leave")).WillByDefault(Return(nullptr));
    ON_CALL(xp, FindCommand("sim/mode2/enter")).WillByDefault(Return(&cmdM2Enter));

    // Initial sync in Mode 1.
    EXPECT_CALL(xp, CommandOnce(&cmdM1Enter)).Times(1);
    engine.SyncMode(1);

    // Missing leave command logs error, then still fires Mode 2 enter command.
    EXPECT_CALL(xp, LogError("Command not found: sim/missing/leave")).Times(1);
    EXPECT_CALL(xp, CommandOnce(&cmdM2Enter)).Times(1);
    engine.SyncMode(2);
    ::testing::Mock::VerifyAndClearExpectations(&xp);

    // SetAircraftConfig(..., false) preserves active mode so SyncMode(2) does not re-fire.
    engine.SetAircraftConfig(cfg, false);
    EXPECT_CALL(xp, CommandOnce(_)).Times(0);
    engine.SyncMode(2);

    // SetAircraftConfig(..., true) resets active mode so SyncMode(2) fires enter again.
    engine.SetAircraftConfig(cfg, true);
    EXPECT_CALL(xp, CommandOnce(&cmdM2Enter)).Times(1);
    engine.SyncMode(2);
    ::testing::Mock::VerifyAndClearExpectations(&xp);

    // UI suppression and engaged Button Info suppress mode transition commands without replaying later.
    engine.SetUiSuppressed(true);
    EXPECT_CALL(xp, CommandOnce(_)).Times(0);
    engine.SyncMode(1);
    engine.SetUiSuppressed(false);
    engine.SyncMode(1); // already in Mode 1

    aircraft::GlobalSettings gs{};
    gs.buttonInfoEnabled = true;
    gs.buttonInfoLatched = true;
    engine.SetGlobalSettings(gs);
    engine.HandleButtonEvent({static_cast<int>(X52Button::ButtonInfo), true, 1, false});
    ASSERT_TRUE(engine.IsButtonInfoEngaged());
    EXPECT_CALL(xp, CommandOnce(_)).Times(0);
    engine.SyncMode(2);
}

TEST(MfdPresenterTest, FormatsDisplayAndDeduplicatesClockSync) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MfdPresenter presenter(dev);

    EXPECT_CALL(dev, SetMfdLine(0, "Cessna Skyhawk (")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(true)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(false)).Times(1);

    presenter.UpdateDisplay(true, false, true, "Cessna Skyhawk (G1000)");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "Landing Gear Up")).Times(1);
    presenter.ShowAction("Landing Gear Up", 2);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "Cessna Skyhawk (")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Landing Gear Up")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "[Button Info]")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(true)).Times(1);

    presenter.UpdateDisplay(false, true, true, "Cessna Skyhawk (G1000)");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Active aircraft with blank mode description leaves Line 0 blank
    EXPECT_CALL(dev, SetMfdLine(0, "")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Landing Gear Up")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(false)).Times(1);

    presenter.UpdateDisplay(false, false, true, "");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "X52 Pro Config")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Copyright 2026")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "Kyle D. Ross")).Times(1);
    EXPECT_CALL(dev, SetShiftIndicator(false)).Times(1);
    EXPECT_CALL(dev, SetBlinkIndicator(false)).Times(1);

    presenter.UpdateDisplay(false, false, false);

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

TEST(MfdPresenterTest, SyncsSimulatorLocalOffsetInSimulatorSourceModeAndFollowsChanges) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MfdPresenter presenter(dev);

    int zuluDr = 1;
    int localDr = 2;
    int daysDr = 3;
    ON_CALL(xp, FindDataRef("sim/time/zulu_time_sec")).WillByDefault(Return(&zuluDr));
    ON_CALL(xp, FindDataRef("sim/time/local_time_sec")).WillByDefault(Return(&localDr));
    ON_CALL(xp, FindDataRef("sim/time/local_date_days")).WillByDefault(Return(&daysDr));
    ON_CALL(xp, GetDatai(&daysDr)).WillByDefault(Return(9));

    aircraft::GlobalSettings gs;
    gs.clockSource = aircraft::ClockSource::Simulator;
    gs.clock2Mode = aircraft::ClockOffsetMode::SimulatorLocal;
    gs.clock2OffsetMinutes = 999; // overridden while SimulatorLocal
    gs.clock3Mode = aircraft::ClockOffsetMode::Fixed;
    gs.clock3OffsetMinutes = 120;

    const std::time_t sample2026 = 1781481600;
    X52ClockConfig captured{};

    // 1. Negative midnight-crossing offset: Zulu 02:30 (9000s), Local 21:00 (75600s) -> -330 min
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(2.5f * 3600.0f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(21.0f * 3600.0f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sample2026, true);
    EXPECT_EQ(captured.clock1Hour, 2);
    EXPECT_EQ(captured.clock1Minute, 30);
    EXPECT_EQ(captured.clock2OffsetMinutes, -330);
    EXPECT_EQ(captured.clock3OffsetMinutes, 120);

    // 2. Positive midnight-crossing offset: Zulu 20:00 (72000s), Local 05:00 (18000s) -> +540 min
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(20.0f * 3600.0f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(5.0f * 3600.0f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sample2026, false);
    EXPECT_EQ(captured.clock1Hour, 20);
    EXPECT_EQ(captured.clock1Minute, 0);
    EXPECT_EQ(captured.clock2OffsetMinutes, 540);

    // 3. Non-30-min offset (e.g., UTC+5:45): Zulu 10:00, Local 15:45 -> +345 min
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(10.0f * 3600.0f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(15.75f * 3600.0f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sample2026, false);
    EXPECT_EQ(captured.clock2OffsetMinutes, 345);

    // 4. UTC+-12 canonicalization: -43200s -> +720 min
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(14.0f * 3600.0f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(2.0f * 3600.0f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sample2026, false);
    EXPECT_EQ(captured.clock2OffsetMinutes, 720);

    // 5. Minute-boundary float jitter immunity: Zulu 01:00:00.001, Local 19:59:59.999 -> -300 min
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(3600.001f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(71999.999f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sample2026, false);
    EXPECT_EQ(captured.clock2OffsetMinutes, -300);

    // 6. Mid-flight timezone change without Clock 1 minute changing still triggers SetClock
    EXPECT_CALL(xp, GetDataf(&zuluDr)).WillOnce(Return(3600.001f));
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(75600.0f)); // -240 min
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sample2026, false);
    EXPECT_EQ(captured.clock2OffsetMinutes, -240);
}

TEST(MfdPresenterTest, SyncsSimulatorLocalOffsetInSystemSourceModeAndHandlesMissingDataRef) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockXPlaneApi> xp;
    MfdPresenter presenter(dev);

    int localDr = 2;
    EXPECT_CALL(xp, FindDataRef("sim/time/local_time_sec")).WillOnce(Return(&localDr));

    // 2026-12-04 17:00:00 UTC -> 17:00
    std::tm utcTm{};
    utcTm.tm_year = 2026 - 1900;
    utcTm.tm_mon = 11;
    utcTm.tm_mday = 4;
    utcTm.tm_hour = 17;
    utcTm.tm_min = 0;
    utcTm.tm_sec = 0;
    const std::time_t sampleUtc = timegm(&utcTm);

    aircraft::GlobalSettings gs;
    gs.clockSource = aircraft::ClockSource::System;
    gs.clock2Mode = aircraft::ClockOffsetMode::Fixed;
    gs.clock2OffsetMinutes = -300;
    gs.clock3Mode = aircraft::ClockOffsetMode::SimulatorLocal;

    X52ClockConfig captured{};
    // Sim local time is 09:30 -> diff from 17:00 UTC is -450 min
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(9.5f * 3600.0f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sampleUtc, true);
    EXPECT_EQ(captured.clock1Hour, 17);
    EXPECT_EQ(captured.clock1Minute, 0);
    EXPECT_EQ(captured.clock2OffsetMinutes, -300);
    EXPECT_EQ(captured.clock3OffsetMinutes, -450);

    // Sim local time moves to 02:15 (across midnight) -> +555 min relative to 17:00
    EXPECT_CALL(xp, GetDataf(&localDr)).WillOnce(Return(2.25f * 3600.0f));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenter.SyncClockAndDate(gs, xp, sampleUtc, false);
    EXPECT_EQ(captured.clock3OffsetMinutes, 555);

    // Fallback when sim/time/local_time_sec is unavailable
    NiceMock<x52::testing::MockXPlaneApi> xpMissing;
    MfdPresenter presenterMissing(dev);
    EXPECT_CALL(xpMissing, FindDataRef("sim/time/local_time_sec")).WillOnce(Return(nullptr));
    EXPECT_CALL(dev, SetClock(_)).WillOnce(::testing::SaveArg<0>(&captured));
    presenterMissing.SyncClockAndDate(gs, xpMissing, sampleUtc, true);
    EXPECT_EQ(captured.clock3OffsetMinutes, 0);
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

TEST(MfdPresenterTest, ScrollsLongLineWithStartPauseRateEndHaltAndRestart) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    // 22 chars: maxOffset = 6; cycle = 1.0s start + 5 * (1/3)s steps + 2.0s end = 4.666...s
    {
        ::testing::InSequence seq;
        EXPECT_CALL(dev, SetMfdLine(0, "Cessna Skyhawk (")).Times(1);
        EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
        EXPECT_CALL(dev, SetMfdLine(2, "")).Times(1);
    }
    presenter.UpdateDisplay(false, false, true, "Cessna Skyhawk (G1000)");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Still within initial 1.0s pause
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(0.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // At 1.00s: offset 1
    EXPECT_CALL(dev, SetMfdLine(0, "essna Skyhawk (G")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Within (1/3)s step interval
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(0.33f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Step through offsets 2..6 at 3 chars/sec ((1/3)s per char)
    EXPECT_CALL(dev, SetMfdLine(0, "ssna Skyhawk (G1")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "sna Skyhawk (G10")).Times(1);
    presenter.Update(0.33f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "na Skyhawk (G100")).Times(1);
    presenter.Update(0.33f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "a Skyhawk (G1000")).Times(1);
    presenter.Update(0.34f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, " Skyhawk (G1000)")).Times(1);
    presenter.Update(0.33f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Halt at right-most position for 2.0s (no update at 1.99s into halt)
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(1.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // At 4.67s (>= 4.666...s): restart at beginning (offset 0)
    EXPECT_CALL(dev, SetMfdLine(0, "Cessna Skyhawk (")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // New cycle also holds initial 1.0s pause before scrolling again
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(0.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "essna Skyhawk (G")).Times(1);
    presenter.Update(0.01f);
}

TEST(MfdPresenterTest, ScrollsMinimalOverflowOneCharAndKeeps16CharLinesStatic) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    // Line 0 is exactly 16 chars (static); Line 1 is 17 chars (maxOffset = 1, cycle = 3.0s)
    EXPECT_CALL(dev, SetMfdLine(0, "1234567890123456")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "1234567890123456")).Times(1);
    presenter.SetLine(0, "1234567890123456");
    presenter.SetLine(1, "12345678901234567");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(0.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(1, "2345678901234567")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(1.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(1, "1234567890123456")).Times(1);
    presenter.Update(0.01f);
}

TEST(MfdPresenterTest, ScrollsAllThreeLinesIndependentlyAndPreservesUnchangedLines) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    // Line 0: 20 chars (maxOffset = 4, cycle = 4.0s)
    // Line 1: 18 chars (maxOffset = 2, cycle = 3.333...s)
    // Line 2: 17 chars (maxOffset = 1, cycle = 3.0s)
    EXPECT_CALL(dev, SetMfdLine(0, "ABCDEFGHIJKLMNOP")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "abcdefghijklmnop")).Times(1);
    presenter.SetLine(0, "ABCDEFGHIJKLMNOPQRST");
    presenter.SetLine(1, "0123456789ABCDEFGH");
    presenter.SetLine(2, "abcdefghijklmnopq");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // t = 1.00s: all 3 lines advance to offset 1
    EXPECT_CALL(dev, SetMfdLine(0, "BCDEFGHIJKLMNOPQ")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "123456789ABCDEFG")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "bcdefghijklmnopq")).Times(1);
    presenter.Update(1.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // t = 1.34s: lines 0 and 1 advance to offset 2; line 2 stays at offset 1
    EXPECT_CALL(dev, SetMfdLine(0, "CDEFGHIJKLMNOPQR")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "23456789ABCDEFGH")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, _)).Times(0);
    presenter.Update(0.34f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // t = 1.67s: only line 0 advances to offset 3
    EXPECT_CALL(dev, SetMfdLine(0, "DEFGHIJKLMNOPQRS")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(2, _)).Times(0);
    presenter.Update(0.33f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // t = 2.00s: only line 0 advances to offset 4
    EXPECT_CALL(dev, SetMfdLine(0, "EFGHIJKLMNOPQRST")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(2, _)).Times(0);
    presenter.Update(0.33f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // t = 3.00s: line 2 wraps to 0 while lines 0 and 1 remain halted
    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(1, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(2, "abcdefghijklmnop")).Times(1);
    presenter.Update(1.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // t = 3.34s: line 1 wraps to 0 while line 0 remains halted at offset 4
    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, _)).Times(0);
    presenter.Update(0.34f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Changing only line 1 via ShowAction + UpdateDisplay resets line 1 without resetting line 0's offset
    EXPECT_CALL(dev, SetMfdLine(0, "EFGHIJKLMNOPQRST")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Landing Gear Dow")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "")).Times(1);
    presenter.ShowAction("Landing Gear Down");
    presenter.UpdateDisplay(false, false, true, "ABCDEFGHIJKLMNOPQRST");
}

TEST(MfdPresenterTest, SanitizesUtf8BeforeScrollingAndHandlesFrameAccumulationAndShutdown) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    // Multi-byte UTF-8 that transliterates to <= 16 ASCII chars must remain static
    EXPECT_CALL(dev, SetMfdLine(0, "Aerospatiale")).Times(1);
    // Multi-byte UTF-8 that transliterates to 23 ASCII chars ("Aerospatiale - Concorde") scrolls
    EXPECT_CALL(dev, SetMfdLine(1, "Aerospatiale - C")).Times(1);
    presenter.SetLine(0, "A\xC3\xA9rospatiale");
    presenter.SetLine(1, "A\xC3\xA9rospatiale \xE2\x80\x94 Concorde");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Zero, negative, NaN, and Inf elapsed times are ignored safely
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(0.0f);
    presenter.Update(-0.5f);
    presenter.Update(std::numeric_limits<float>::quiet_NaN());
    presenter.Update(std::numeric_limits<float>::infinity());
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // 100 frames of 10 ms accumulate to 1.0s and trigger offset 1 without float under-accumulation
    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(0);
    EXPECT_CALL(dev, SetMfdLine(1, "erospatiale - Co")).Times(1);
    for (int i = 0; i < 100; ++i) {
        presenter.Update(0.01f);
    }
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Shutdown clears active scroll state so subsequent updates do not re-emit old text
    EXPECT_CALL(dev, SetMfdLine(0, "X52 Professional")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "  Space/Flight")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "   H.O.T.A.S.")).Times(1);
    presenter.ApplyShutdownState();
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(2.0f);
}

TEST(MfdPresenterTest, ClearsReleasedButtonActionAfterFourSeconds) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "Flaps Down")).Times(1);
    presenter.ShowAction("Flaps Down", 4);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(0.5f);
    presenter.NotifyButtonReleased(4);
    presenter.Update(3.49f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // No duplicate clear after expiry
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(2.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Verify 400 x 10ms frame accumulation clears cleanly at 4.0s
    EXPECT_CALL(dev, SetMfdLine(1, "Gear Toggle")).Times(1);
    presenter.ShowAction("Gear Toggle", 5);
    presenter.NotifyButtonReleased(5);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    for (int i = 0; i < 399; ++i) {
        presenter.Update(0.01f);
    }
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
}

TEST(MfdPresenterTest, HoldsButtonActionPastFourSecondsAndClearsOnRelease) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "Push To Talk")).Times(1);
    presenter.ShowAction("Push To Talk", 0);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Remains displayed past 4.0s while button is held, and unrelated release does not clear it
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(6.5f);
    presenter.NotifyButtonReleased(1);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Releasing the held button after >= 4.0s clears immediately
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.NotifyButtonReleased(0);
}

TEST(MfdPresenterTest, ReplacesActionOnNewButtonPressAndTracksOnlyLatestButton) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "Action A")).Times(1);
    presenter.ShowAction("Action A", 1);
    presenter.Update(2.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Pressing button B replaces Line 1 and resets the 4.0s timer
    EXPECT_CALL(dev, SetMfdLine(1, "Action B")).Times(1);
    presenter.ShowAction("Action B", 2);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Releasing button A must not clear or untrack button B
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.NotifyButtonReleased(1);
    presenter.Update(3.99f);
    presenter.NotifyButtonReleased(2);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Re-pressing the same button resets the 4.0s timer; ReleaseHeldButton clears >= 4.0s
    EXPECT_CALL(dev, SetMfdLine(1, "Action C")).Times(2);
    presenter.ShowAction("Action C", 7);
    presenter.Update(3.5f);
    presenter.ShowAction("Action C", 7);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(3.5f);
    presenter.ReleaseHeldButton();
    presenter.Update(0.49f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // ReleaseHeldButton clears immediately when already >= 4.0s
    EXPECT_CALL(dev, SetMfdLine(1, "Action D")).Times(1);
    presenter.ShowAction("Action D", 8);
    presenter.Update(4.5f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.ReleaseHeldButton();
}

TEST(MfdPresenterTest, ClearsTransientMessagesAndLongScrollingActionAndProtectsSplashAndShutdown) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    // "Ready" shown before UpdateDisplay displays on Line 2 once aircraft loads and clears at 4.0s
    presenter.ShowAction("Ready");
    EXPECT_CALL(dev, SetMfdLine(0, "Cessna Skyhawk (")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Ready")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "")).Times(1);
    presenter.UpdateDisplay(false, false, true, "Cessna Skyhawk (G1000)");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(4.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // "Config Saved" transient message clears at 4.0s
    EXPECT_CALL(dev, SetMfdLine(1, "Config Saved")).Times(1);
    presenter.ShowAction("Config Saved");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(4.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Long (>16 char) action scrolls on Line 1 while active and clears cleanly at 4.0s
    presenter.UpdateDisplay(false, false, true, "ABCDEFGHIJKLMNOPQRST");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.ShowAction("0123456789ABCDEFGH", 3);
    presenter.NotifyButtonReleased(3);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "BCDEFGHIJKLMNOPQ")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "123456789ABCDEFG")).Times(1);
    presenter.Update(1.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(dev, SetMfdLine(1, "23456789ABCDEFGH")).Times(1);
    presenter.Update(0.34f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.Update(2.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.66f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Startup splash clears active action state so Update/NotifyButtonReleased cannot overwrite Line 1
    presenter.ShowAction("Held Action", 4);
    EXPECT_CALL(dev, SetMfdLine(0, "X52 Pro Config")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Copyright 2026")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "Kyle D. Ross")).Times(1);
    presenter.UpdateDisplay(false, false, false);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(5.0f);
    presenter.NotifyButtonReleased(4);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Shutdown clears active action state as well
    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    presenter.ShowAction("Held Action", 4);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "X52 Professional")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "  Space/Flight")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "   H.O.T.A.S.")).Times(1);
    presenter.ApplyShutdownState();
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(5.0f);
    presenter.NotifyButtonReleased(4);
}

TEST(MfdPresenterTest, ExtendsLongActionDisplayUntilFullScrollAndEndPauseComplete) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // 26 chars: maxOffset = 10; cycle = 1.0s start + 9 * (1/3)s steps + 2.0s end = 6.0s
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.ShowAction("0123456789ABCDEFGHIJKLMNOP", 3);
    presenter.NotifyButtonReleased(3);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // At 4.0s, text has scrolled to the end (offset 10) and must NOT clear yet
    EXPECT_CALL(dev, SetMfdLine(1, "ABCDEFGHIJKLMNOP")).Times(1);
    presenter.Update(4.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Remains displayed through the 2.0s end halt
    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(1.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // At 6.0s, clears directly to "" without wrapping back to offset 0
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
}

TEST(MfdPresenterTest, LongActionReleasedBetweenFourSecondsAndScrollCompletionWaitsForEndPause) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // 26 chars: cycle = 6.0s
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.ShowAction("0123456789ABCDEFGHIJKLMNOP", 3);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Released at 4.5s (past 4.0s, still in end pause): must not clear yet
    EXPECT_CALL(dev, SetMfdLine(1, "ABCDEFGHIJKLMNOP")).Times(1);
    presenter.Update(4.5f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.NotifyButtonReleased(3);
    presenter.Update(1.49f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Held past full scroll cycle (6.5s): clears immediately on release
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.ShowAction("0123456789ABCDEFGHIJKLMNOP", 4);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "ABCDEFGHIJKLMNOP")).Times(1);
    presenter.Update(4.5f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.Update(2.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.NotifyButtonReleased(4);
}

TEST(MfdPresenterTest, LongActionReplacedByNewButtonPressAndUsesSanitizedLength) {
    NiceMock<x52::testing::MockX52Device> dev;
    MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Start 26-char action (cycle = 6.0s), advance mid-scroll, then press a new button
    EXPECT_CALL(dev, SetMfdLine(1, "0123456789ABCDEF")).Times(1);
    presenter.ShowAction("0123456789ABCDEFGHIJKLMNOP", 3);
    presenter.NotifyButtonReleased(3);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "456789ABCDEFGHIJ")).Times(1);
    presenter.Update(2.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "Short Action")).Times(1);
    presenter.ShowAction("Short Action", 9);
    presenter.NotifyButtonReleased(9);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(3.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Multi-byte UTF-8 whose raw byte length > 16 but sanitized length <= 16 uses 4.0s min
    // "A\xC3\xA9ro \xE2\x80\x94 Test" -> "Aero - Test" (11 chars)
    EXPECT_CALL(dev, SetMfdLine(1, "Aero - Test")).Times(1);
    presenter.ShowAction("A\xC3\xA9ro \xE2\x80\x94 Test", 5);
    presenter.NotifyButtonReleased(5);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(_, _)).Times(0);
    presenter.Update(3.99f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(0.01f);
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
