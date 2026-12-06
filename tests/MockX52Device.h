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

#include "hardware/IX52Device.h"

#include <gmock/gmock.h>

namespace x52::testing {

class MockX52Device : public IX52Device {
public:
    MOCK_METHOD(void, Start, (), (override));
    MOCK_METHOD(void, Stop, (), (override));

    MOCK_METHOD(bool, IsConnected, (), (const, override));
    MOCK_METHOD(std::string, ConnectionError, (), (const, override));
    MOCK_METHOD(int, CurrentMode, (), (const, override));
    MOCK_METHOD(bool, IsPinkyShifted, (), (const, override));
    MOCK_METHOD(bool, IsButtonInfoPressed, (), (const, override));
    MOCK_METHOD(uint8_t, MouseStickX, (), (const, override));
    MOCK_METHOD(uint8_t, MouseStickY, (), (const, override));
    MOCK_METHOD(bool, IsMouseClickPressed, (), (const, override));
    MOCK_METHOD(bool, IsScrollPressPressed, (), (const, override));
    MOCK_METHOD(int, DrainScrollWheelDelta, (), (override));

    MOCK_METHOD(std::vector<X52ButtonEvent>, DrainEvents, (), (override));

    MOCK_METHOD(void, SetMfdLine, (uint8_t lineIndex, std::string text), (override));
    MOCK_METHOD(void, SetMfdBrightness, (uint8_t brightness), (override));
    MOCK_METHOD(void, SetLedBrightness, (uint8_t brightness), (override));
    MOCK_METHOD(void, SetLedColor, (X52LedId led, X52LedColor color), (override));
    MOCK_METHOD(void, SetShiftIndicator, (bool shifted), (override));
    MOCK_METHOD(void, SetBlinkIndicator, (bool blinking), (override));
    MOCK_METHOD(void, SetClock, (const X52ClockConfig& clock), (override));
    MOCK_METHOD(void, SetDate, (const X52DateConfig& date), (override));
};

} // namespace x52::testing
