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

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace x52 {

inline constexpr uint16_t kVendorId = 0x06a3;
inline constexpr uint16_t kProductIdX52Pro = 0x0762;
inline constexpr std::size_t kHidReportSize = 15;
inline constexpr int kButtonCount = 39;
inline constexpr int kModeCount = 3;
inline constexpr std::size_t kMfdLines = 3;
inline constexpr std::size_t kMfdLineChars = 16;
inline constexpr uint8_t kMaxBrightness = 128;

// USB vendor-specific Endpoint 0 control transfer constants
inline constexpr uint8_t kVendorRequestType = 0x40; // Host-to-Device | Vendor | Device
inline constexpr uint8_t kVendorRequest = 0x91;

inline constexpr uint16_t kCmdMfdBrightness = 0xb1;
inline constexpr uint16_t kCmdLedBrightness = 0xb2;
inline constexpr uint16_t kCmdBlinkIndicator = 0xb4;
inline constexpr uint16_t kCmdLedState = 0xb8;
inline constexpr uint16_t kCmdClock1 = 0xc0;
inline constexpr uint16_t kCmdClock2Offset = 0xc1;
inline constexpr uint16_t kCmdClock3Offset = 0xc2;
inline constexpr uint16_t kCmdDateDdMm = 0xc4;
inline constexpr uint16_t kCmdDateYear = 0xc8;
inline constexpr uint16_t kCmdMfdLine1 = 0xd1;
inline constexpr uint16_t kCmdMfdLine2 = 0xd2;
inline constexpr uint16_t kCmdMfdLine3 = 0xd4;
inline constexpr uint16_t kMfdClearMask = 0x08;
inline constexpr uint16_t kCmdShiftIndicator = 0xfd;

inline constexpr uint16_t kIndicatorOn = 0x51;
inline constexpr uint16_t kIndicatorOff = 0x50;

/**
 * @brief 0-indexed physical button bits in the X52 Pro 15-byte HID report.
 */
enum class X52Button : int {
    Trigger1 = 0,
    Fire = 1,
    A = 2,
    B = 3,
    C = 4,
    Pinky = 5,
    D = 6,
    E = 7,
    T1 = 8,
    T2 = 9,
    T3 = 10,
    T4 = 11,
    T5 = 12,
    T6 = 13,
    Trigger2 = 14,
    MouseClick = 15,
    ScrollDn = 16,
    ScrollUp = 17,
    ScrollPress = 18,
    Pov2N = 19,
    Pov2E = 20,
    Pov2S = 21,
    Pov2W = 22,
    ThrottleHatN = 23,
    ThrottleHatE = 24,
    ThrottleHatS = 25,
    ThrottleHatW = 26,
    Mode1 = 27,
    Mode2 = 28,
    Mode3 = 29,
    ButtonInfo = 30,
    MfdFunction = 31,
    MfdStartStop = 32,
    MfdReset = 33,
    MfdPgUp = 34,
    MfdPgDn = 35,
    MfdWheelUp = 36,
    MfdWheelDn = 37,
    MfdWheelSelect = 38
};

/**
 * @brief Logical configurable LEDs on the X52 Pro stick and throttle.
 */
enum class X52LedId : uint8_t {
    Fire = 0,
    FireA,
    FireB,
    Pov2,
    FireD,
    FireE,
    ButtonInfo,
    Throttle,
    T1T2,
    T3T4,
    T5T6
};

inline constexpr std::size_t kLedCount = 11;

/**
 * @brief Supported LED states. Single-color LEDs (Fire, Throttle) use Off/On;
 *        bi-color LEDs use Off/Red/Amber/Green.
 */
enum class X52LedColor : uint8_t {
    Off = 0,
    Red,
    Amber,
    Green,
    On
};

/**
 * @brief MFD date display formats supported by firmware.
 */
enum class X52DateFormat : uint8_t {
    DDMMYY = 0,
    MMDDYY,
    YYMMDD
};

/**
 * @brief Single USB EP0 vendor control transfer payload.
 */
struct X52ControlTransfer {
    uint16_t index = 0;
    uint16_t value = 0;
};

inline constexpr uint8_t kMouseAxisMin = 0;
inline constexpr uint8_t kMouseAxisMax = 15;
inline constexpr uint8_t kMouseAxisCenter = 7;

/**
 * @brief Decoded input state from one X52 Pro 15-byte HID report.
 */
struct X52InputState {
    uint64_t buttonMask = 0;
    int mode = 1;
    bool pinkyPressed = false;
    bool buttonInfoPressed = false;
    uint8_t mouseX = kMouseAxisCenter;
    uint8_t mouseY = kMouseAxisCenter;
    bool mouseClickPressed = false;
    bool scrollPressPressed = false;
};

/**
 * @brief Discrete button press or release event emitted from HID report diffs.
 */
struct X52ButtonEvent {
    int button = 0;
    bool pressed = false;
    int mode = 1;
    bool shifted = false;
};

/**
 * @brief Stateful tracker converting raw 15-byte HID reports into edge events.
 *
 * On the first report after initialization or Reset(), steady-state rotary mode
 * selector bits (Mode 1/2/3) establish the baseline without emitting synthetic
 * mode press events, while any non-mode button asserted in that first report
 * emits a press event so an initial user button press is not lost.
 */
class X52ReportEdgeTracker {
public:
    void Reset();
    bool ProcessReport(std::span<const uint8_t> report,
                       X52InputState& outState,
                       std::vector<X52ButtonEvent>& outEvents);

    bool HasBaseline() const { return m_hasBaseline; }
    int LastMode() const { return m_lastMode; }

private:
    bool m_hasBaseline = false;
    uint64_t m_prevButtons = 0;
    int m_lastMode = 1;
};

/**
 * @brief Returns a human-readable label for a 0-indexed X52 Pro button.
 */
std::string_view ButtonName(int buttonId);

/**
 * @brief Returns true if the LED is single-color (Off/On only).
 */
bool IsSingleColorLed(X52LedId led);

/**
 * @brief Returns the canonical JSON key for an LED identifier.
 */
std::string_view LedKeyName(X52LedId led);

/**
 * @brief Parses a canonical JSON LED key name.
 */
bool ParseLedKeyName(std::string_view key, X52LedId& outLed);

/**
 * @brief Returns the canonical JSON string for an LED color/state.
 */
std::string_view LedColorName(X52LedColor color);

/**
 * @brief Parses an LED color/state string (case-insensitive for common forms).
 */
bool ParseLedColorName(std::string_view name, X52LedColor& outColor);

/**
 * @brief Parses a raw 15-byte X52 Pro HID input report.
 *
 * Ignores analog axes and Main POV 1 (left to X-Plane). If none of the mode
 * switch bits (27..29) is asserted during a rotary detent transition, retains
 * lastValidMode.
 */
bool ParseX52ProHidReport(std::span<const uint8_t> data,
                          X52InputState& outState,
                          int lastValidMode = 1);

/**
 * @brief Returns true if the button is a hardware modifier (Mode 1/2/3, Pinky, Button Info)
 *        rather than a standard user-mappable action button.
 */
bool IsModifierButton(int buttonId);

/**
 * @brief Returns true if the button is owned by X52 Pro firmware for the built-in
 *        MFD clock/stopwatch (MFD Function 31, Start/Stop 32, Reset 33) and should
 *        not be mapped to simulator actions.
 */
bool IsFirmwareReservedButton(int buttonId);

/**
 * @brief Returns the configurable LED physically associated with a button, if any.
 */
std::optional<X52LedId> LedForButton(int buttonId);

/**
 * @brief Builds the EP0 control transfer(s) to set one logical LED's color/state.
 */
std::vector<X52ControlTransfer> BuildLedTransfers(X52LedId led, X52LedColor color);

/**
 * @brief Transliterates common UTF-8 punctuation/Latin accents to printable
 *        7-bit ASCII (collapsing unsupported codepoints to single spaces) and
 *        truncates to at most maxChars characters.
 */
std::string SanitizeMfdText(std::string_view text,
                            std::size_t maxChars = kMfdLineChars);

/**
 * @brief Builds EP0 control transfers to clear and write one 16-char MFD line.
 */
std::vector<X52ControlTransfer> BuildMfdLineTransfers(uint8_t lineIndex,
                                                      std::string_view text);

/**
 * @brief Builds an EP0 control transfer for MFD (isMfd=true) or LED brightness (0..128).
 */
X52ControlTransfer BuildBrightnessTransfer(bool isMfd, uint8_t brightness);

/**
 * @brief Builds an EP0 control transfer for the MFD SHIFT indicator icon.
 */
X52ControlTransfer BuildShiftTransfer(bool shifted);

/**
 * @brief Builds an EP0 control transfer for Button Info + POV2 LED blinking.
 */
X52ControlTransfer BuildBlinkTransfer(bool blinking);

/**
 * @brief Builds an EP0 control transfer for MFD Clock 1 (base clock).
 */
X52ControlTransfer BuildClock1Transfer(int hour, int minute, bool is24h);

/**
 * @brief Builds an EP0 control transfer for MFD Clock 2 or Clock 3 minute offset.
 * @param clockSlot 2 for Clock 2 (0xc1), 3 for Clock 3 (0xc2).
 */
X52ControlTransfer BuildClockOffsetTransfer(uint8_t clockSlot,
                                            int offsetMinutes,
                                            bool is24h);

/**
 * @brief Builds the pair of EP0 control transfers (0xc4, 0xc8) for the MFD date.
 */
std::pair<X52ControlTransfer, X52ControlTransfer> BuildDateTransfers(
    int year2Digit, int month, int day, X52DateFormat format);

} // namespace x52
