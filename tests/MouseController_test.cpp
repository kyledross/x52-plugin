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

#include "engine/MouseController.h"
#include "MockVirtualMouse.h"
#include "MockX52Device.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace x52::engine {
namespace {

using ::testing::_;
using ::testing::Gt;
using ::testing::Lt;
using ::testing::NiceMock;
using ::testing::Return;

TEST(MouseControllerMathTest, DeadzoneAndCurveBehaveAsExpected) {
    // Center values 7 and 8 are always neutral, even at deadzone 0.
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(7, 0, false), 0.0);
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(8, 0, false), 0.0);

    // At deadzone 0, 6 and 9 move in opposite directions.
    EXPECT_LT(MouseController::ComputeAxisNormalized(6, 0, false), 0.0);
    EXPECT_GT(MouseController::ComputeAxisNormalized(9, 0, false), 0.0);

    // At deadzone 1, 6..9 are neutral; 5 and 10 move.
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(6, 1, false), 0.0);
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(9, 1, false), 0.0);
    EXPECT_LT(MouseController::ComputeAxisNormalized(5, 1, false), 0.0);
    EXPECT_GT(MouseController::ComputeAxisNormalized(10, 1, false), 0.0);

    // Full deflection reaches -1.0 and +1.0, and inversion flips sign.
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(0, 1, false), -1.0);
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(15, 1, false), 1.0);
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(0, 1, true), 1.0);
    EXPECT_DOUBLE_EQ(MouseController::ComputeAxisNormalized(15, 1, true), -1.0);

    // Speed mapping is monotonic and clamped.
    EXPECT_LT(MouseController::SpeedToPixelsPerSecond(1), MouseController::SpeedToPixelsPerSecond(50));
    EXPECT_LT(MouseController::SpeedToPixelsPerSecond(50), MouseController::SpeedToPixelsPerSecond(100));
    EXPECT_DOUBLE_EQ(MouseController::SpeedToPixelsPerSecond(-5), MouseController::SpeedToPixelsPerSecond(1));
    EXPECT_DOUBLE_EQ(MouseController::SpeedToPixelsPerSecond(200), MouseController::SpeedToPixelsPerSecond(100));

    // Axis rotation (screen coordinates: +X right, +Y down, clockwise rotation):
    // Push stick Up = (0, -1)
    {
        double x = 0.0, y = -1.0;
        MouseController::ApplyAxisRotation(x, y, 0);
        EXPECT_DOUBLE_EQ(x, 0.0);
        EXPECT_DOUBLE_EQ(y, -1.0);
    }
    {
        double x = 0.0, y = -1.0;
        MouseController::ApplyAxisRotation(x, y, 90);
        EXPECT_DOUBLE_EQ(x, 1.0);  // Right
        EXPECT_DOUBLE_EQ(y, 0.0);
    }
    {
        double x = 0.0, y = -1.0;
        MouseController::ApplyAxisRotation(x, y, 180);
        EXPECT_DOUBLE_EQ(x, 0.0);
        EXPECT_DOUBLE_EQ(y, 1.0);  // Down
    }
    {
        double x = 0.0, y = -1.0;
        MouseController::ApplyAxisRotation(x, y, 270);
        EXPECT_DOUBLE_EQ(x, -1.0); // Left
        EXPECT_DOUBLE_EQ(y, 0.0);
    }
    // Invalid angle falls back to 0 degrees
    {
        double x = 1.0, y = 0.0;
        MouseController::ApplyAxisRotation(x, y, 45);
        EXPECT_DOUBLE_EQ(x, 1.0);
        EXPECT_DOUBLE_EQ(y, 0.0);
    }
}

TEST(MouseControllerTest, EmitsRelativeMotionAndRespectsInversionAndSubpixelAccumulation) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;

    bool isOpen = false;
    ON_CALL(mouse, IsOpen()).WillByDefault([&] { return isOpen; });
    ON_CALL(mouse, Open()).WillByDefault([&] {
        isOpen = true;
        return true;
    });
    ON_CALL(mouse, Close()).WillByDefault([&] { isOpen = false; });

    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, IsMouseClickPressed()).WillByDefault(Return(false));

    MouseController controller(dev, mouse);
    aircraft::MouseSettings settings{};
    settings.enabled = true;
    settings.speed = 50;
    settings.deadzone = 1;
    settings.invertX = false;
    settings.invertY = false;
    controller.SetSettings(settings);

    // Centered stick produces no movement.
    ON_CALL(dev, MouseStickX()).WillByDefault(Return(7));
    ON_CALL(dev, MouseStickY()).WillByDefault(Return(8));
    EXPECT_CALL(mouse, MoveRelative(_, _)).Times(0);
    controller.Step(0.01);

    // Full right and full up (0 on Y) produces positive X and negative Y.
    ON_CALL(dev, MouseStickX()).WillByDefault(Return(15));
    ON_CALL(dev, MouseStickY()).WillByDefault(Return(0));
    EXPECT_CALL(mouse, MoveRelative(Gt(0), Lt(0))).Times(1);
    controller.Step(0.01);

    // Invert Y flips Y movement to positive.
    settings.invertY = true;
    controller.SetSettings(settings);
    EXPECT_CALL(mouse, MoveRelative(Gt(0), Gt(0))).Times(1);
    controller.Step(0.01);

    // Low speed + slight deflection accumulates fractional pixels across ticks.
    settings.speed = 1;
    settings.invertY = false;
    controller.SetSettings(settings);
    ON_CALL(dev, MouseStickX()).WillByDefault(Return(10)); // smallest non-zero step at deadzone 1
    ON_CALL(dev, MouseStickY()).WillByDefault(Return(7));

    int totalDx = 0;
    EXPECT_CALL(mouse, MoveRelative(_, 0)).WillRepeatedly([&](int dx, int /*dy*/) {
        totalDx += dx;
    });
    for (int i = 0; i < 30; ++i) {
        controller.Step(0.01);
    }
    EXPECT_GT(totalDx, 0);
}

TEST(MouseControllerTest, EmitsLeftClicksAndReleasesOnDisconnectOrDisable) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;

    bool isOpen = false;
    ON_CALL(mouse, IsOpen()).WillByDefault([&] { return isOpen; });
    ON_CALL(mouse, Open()).WillByDefault([&] {
        isOpen = true;
        return true;
    });
    ON_CALL(mouse, Close()).WillByDefault([&] { isOpen = false; });

    bool connected = true;
    bool clickPressed = false;
    ON_CALL(dev, IsConnected()).WillByDefault([&] { return connected; });
    ON_CALL(dev, MouseStickX()).WillByDefault(Return(7));
    ON_CALL(dev, MouseStickY()).WillByDefault(Return(7));
    ON_CALL(dev, IsMouseClickPressed()).WillByDefault([&] { return clickPressed; });

    MouseController controller(dev, mouse);

    // Pressing MouseClick emits SetLeftButton(true) once; holding does not repeat.
    clickPressed = true;
    EXPECT_CALL(mouse, SetLeftButton(true)).Times(1);
    controller.Step(0.01);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    // Disconnecting while held releases the left mouse button.
    connected = false;
    EXPECT_CALL(mouse, SetLeftButton(false)).Times(1);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    // Reconnect and press again, then disable emulation -> releases left button and closes device.
    connected = true;
    clickPressed = true;
    EXPECT_CALL(mouse, SetLeftButton(true)).Times(1);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    EXPECT_CALL(mouse, SetLeftButton(false)).Times(1);
    EXPECT_CALL(mouse, Close()).Times(1);
    aircraft::MouseSettings disabled{};
    disabled.enabled = false;
    controller.SetSettings(disabled);
    EXPECT_FALSE(isOpen);
}

TEST(MouseControllerTest, StopsRetryingAfterOpenFailureUntilReEnabled) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;

    ON_CALL(mouse, IsOpen()).WillByDefault(Return(false));
    ON_CALL(mouse, LastError()).WillByDefault(Return("Permission denied"));
    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));

    MouseController controller(dev, mouse);

    EXPECT_CALL(mouse, Open()).Times(1).WillOnce(Return(false));
    controller.Step(0.01);
    controller.Step(0.01); // Should not retry open every tick
    EXPECT_FALSE(controller.IsAvailable());
    EXPECT_EQ(controller.StatusError(), "Permission denied");
}

TEST(MouseControllerTest, EmitsScrollWheelAndOptionalRightClick) {
    NiceMock<x52::testing::MockX52Device> dev;
    NiceMock<x52::testing::MockVirtualMouse> mouse;

    bool isOpen = false;
    ON_CALL(mouse, IsOpen()).WillByDefault([&] { return isOpen; });
    ON_CALL(mouse, Open()).WillByDefault([&] {
        isOpen = true;
        return true;
    });
    ON_CALL(mouse, Close()).WillByDefault([&] { isOpen = false; });

    bool scrollPressed = false;
    int pendingScroll = 0;
    ON_CALL(dev, IsConnected()).WillByDefault(Return(true));
    ON_CALL(dev, MouseStickX()).WillByDefault(Return(7));
    ON_CALL(dev, MouseStickY()).WillByDefault(Return(7));
    ON_CALL(dev, IsMouseClickPressed()).WillByDefault(Return(false));
    ON_CALL(dev, IsScrollPressPressed()).WillByDefault([&] { return scrollPressed; });
    ON_CALL(dev, DrainScrollWheelDelta()).WillByDefault([&] {
        const int d = pendingScroll;
        pendingScroll = 0;
        return d;
    });

    MouseController controller(dev, mouse);
    aircraft::MouseSettings settings{};
    settings.enabled = true;
    settings.invertScroll = false;
    settings.scrollClickRightClick = false;
    controller.SetSettings(settings);

    // Normal scroll wheel emits positive delta up, negative delta down.
    pendingScroll = 2;
    EXPECT_CALL(mouse, ScrollWheel(2)).Times(1);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    // Inverted scroll flips sign.
    settings.invertScroll = true;
    controller.SetSettings(settings);
    pendingScroll = 1;
    EXPECT_CALL(mouse, ScrollWheel(-1)).Times(1);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    // When scrollClickRightClick is false, pressing ScrollPress does NOT emit right click.
    scrollPressed = true;
    EXPECT_CALL(mouse, SetRightButton(_)).Times(0);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    // Enabling scrollClickRightClick emits right click while held, and disabling releases it.
    settings.scrollClickRightClick = true;
    controller.SetSettings(settings);
    EXPECT_CALL(mouse, SetRightButton(true)).Times(1);
    controller.Step(0.01);
    ::testing::Mock::VerifyAndClearExpectations(&mouse);

    EXPECT_CALL(mouse, SetRightButton(false)).Times(1);
    settings.scrollClickRightClick = false;
    controller.SetSettings(settings);
}

} // namespace
} // namespace x52::engine
