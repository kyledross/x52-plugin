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

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace x52 {

/**
 * @brief Clock configuration parameters for MFD clocks 1..3.
 */
struct X52ClockConfig {
    int clock1Hour = 0;
    int clock1Minute = 0;
    bool clock1Is24h = true;
    int clock2OffsetMinutes = 0;
    bool clock2Is24h = true;
    int clock3OffsetMinutes = 0;
    bool clock3Is24h = true;
};

/**
 * @brief Date configuration parameters for the MFD bottom-right date field.
 */
struct X52DateConfig {
    int year2Digit = 26;
    int month = 1;
    int day = 1;
    X52DateFormat format = X52DateFormat::MMDDYY;
};

/**
 * @brief Complete desired hardware output state pushed to the X52 Pro.
 */
struct X52HardwareOutputState {
    std::array<std::string, kMfdLines> mfdLines = {"X52 Pro Config", "Copyright 2026", "Kyle D. Ross"};
    uint8_t mfdBrightness = 100;
    uint8_t ledBrightness = 100;
    std::array<X52LedColor, kLedCount> leds = {
        X52LedColor::On,    // Fire
        X52LedColor::Green, // FireA
        X52LedColor::Green, // FireB
        X52LedColor::Green, // Pov2
        X52LedColor::Green, // FireD
        X52LedColor::Green, // FireE
        X52LedColor::Green, // ButtonInfo
        X52LedColor::On,    // Throttle
        X52LedColor::Green, // T1T2
        X52LedColor::Green, // T3T4
        X52LedColor::Green, // T5T6
    };
    bool shiftIndicator = false;
    bool blinkIndicator = false;
    X52ClockConfig clock{};
    X52DateConfig date{};
};

/**
 * @brief Mockable hardware device abstraction for reading inputs and updating MFD/LEDs.
 */
class IX52Device {
public:
    virtual ~IX52Device() = default;

    virtual void Start() = 0;
    virtual void Stop() = 0;

    virtual bool IsConnected() const = 0;
    virtual bool HasInputState() const { return IsConnected(); }
    virtual std::string ConnectionError() const { return {}; }
    virtual int CurrentMode() const = 0;
    virtual bool IsPinkyShifted() const = 0;
    virtual bool IsButtonInfoPressed() const = 0;
    virtual uint8_t MouseStickX() const { return kMouseAxisCenter; }
    virtual uint8_t MouseStickY() const { return kMouseAxisCenter; }
    virtual bool IsMouseClickPressed() const { return false; }
    virtual bool IsScrollPressPressed() const { return false; }
    virtual int DrainScrollWheelDelta() { return 0; }

    virtual std::vector<X52ButtonEvent> DrainEvents() = 0;

    virtual void SetMfdLine(uint8_t lineIndex, std::string text) = 0;
    virtual void SetMfdBrightness(uint8_t brightness) = 0;
    virtual void SetLedBrightness(uint8_t brightness) = 0;
    virtual void SetLedColor(X52LedId led, X52LedColor color) = 0;
    virtual void SetShiftIndicator(bool shifted) = 0;
    virtual void SetBlinkIndicator(bool blinking) = 0;
    virtual void SetClock(const X52ClockConfig& clock) = 0;
    virtual void SetDate(const X52DateConfig& date) = 0;
};

} // namespace x52
