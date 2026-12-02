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

#include "hardware/X52Protocol.h"

#include <algorithm>
#include <array>

namespace x52 {

namespace {

struct LedHardwareChannel {
    bool singleColor;
    uint8_t primaryId;   // Single LED ID or Red channel ID
    uint8_t greenId;     // Green channel ID (unused when singleColor=true)
};

constexpr std::array<LedHardwareChannel, kLedCount> kLedChannels = {{
    {true,  0x01, 0x00}, // Fire
    {false, 0x02, 0x03}, // FireA
    {false, 0x04, 0x05}, // FireB
    {false, 0x10, 0x11}, // Pov2
    {false, 0x06, 0x07}, // FireD
    {false, 0x08, 0x09}, // FireE
    {false, 0x12, 0x13}, // Clutch
    {true,  0x14, 0x00}, // Throttle
    {false, 0x0a, 0x0b}, // T1T2
    {false, 0x0c, 0x0d}, // T3T4
    {false, 0x0e, 0x0f}, // T5T6
}};

constexpr std::array<std::string_view, kButtonCount> kButtonNames = {
    "Trigger Stage 1",
    "Fire",
    "Button A",
    "Button B",
    "Button C",
    "Pinky Switch",
    "Button D",
    "Button E",
    "Toggle T1 (Up)",
    "Toggle T2 (Down)",
    "Toggle T3 (Up)",
    "Toggle T4 (Down)",
    "Toggle T5 (Up)",
    "Toggle T6 (Down)",
    "Trigger Stage 2",
    "Mouse Click",
    "Scroll Wheel Down",
    "Scroll Wheel Up",
    "Scroll Wheel Press",
    "POV 2 North",
    "POV 2 East",
    "POV 2 South",
    "POV 2 West",
    "Throttle Hat North",
    "Throttle Hat East",
    "Throttle Hat South",
    "Throttle Hat West",
    "Mode 1",
    "Mode 2",
    "Mode 3",
    "Clutch (i)",
    "MFD Function",
    "MFD Start/Stop",
    "MFD Reset",
    "MFD PgUp",
    "MFD PgDn",
    "MFD Wheel Up",
    "MFD Wheel Down",
    "MFD Wheel Select",
};

constexpr std::array<std::string_view, kLedCount> kLedKeyNames = {
    "fire",
    "fire_a",
    "fire_b",
    "pov_2",
    "fire_d",
    "fire_e",
    "clutch",
    "throttle",
    "t1_t2",
    "t3_t4",
    "t5_t6",
};

constexpr uint16_t kMfdLineCommands[kMfdLines] = {
    kCmdMfdLine1,
    kCmdMfdLine2,
    kCmdMfdLine3,
};

bool BitSet(uint64_t mask, X52Button btn) {
    return (mask & (uint64_t{1} << static_cast<int>(btn))) != 0;
}

uint16_t MakeLedValue(uint8_t ledId, bool on) {
    return static_cast<uint16_t>((static_cast<uint16_t>(ledId) << 8) | (on ? 1u : 0u));
}

} // namespace

std::string_view ButtonName(int buttonId) {
    if (buttonId < 0 || buttonId >= kButtonCount) {
        return "Unknown Button";
    }
    return kButtonNames[static_cast<std::size_t>(buttonId)];
}

bool IsSingleColorLed(X52LedId led) {
    const auto idx = static_cast<std::size_t>(led);
    return idx < kLedChannels.size() && kLedChannels[idx].singleColor;
}

std::string_view LedKeyName(X52LedId led) {
    const auto idx = static_cast<std::size_t>(led);
    if (idx >= kLedKeyNames.size()) {
        return "";
    }
    return kLedKeyNames[idx];
}

bool ParseLedKeyName(std::string_view key, X52LedId& outLed) {
    for (std::size_t i = 0; i < kLedKeyNames.size(); ++i) {
        if (kLedKeyNames[i] == key) {
            outLed = static_cast<X52LedId>(i);
            return true;
        }
    }
    return false;
}

std::string_view LedColorName(X52LedColor color) {
    switch (color) {
    case X52LedColor::Off:   return "off";
    case X52LedColor::Red:   return "red";
    case X52LedColor::Amber: return "amber";
    case X52LedColor::Green: return "green";
    case X52LedColor::On:    return "on";
    }
    return "off";
}

bool ParseLedColorName(std::string_view name, X52LedColor& outColor) {
    if (name == "off" || name == "Off") {
        outColor = X52LedColor::Off;
        return true;
    }
    if (name == "red" || name == "Red") {
        outColor = X52LedColor::Red;
        return true;
    }
    if (name == "amber" || name == "Amber") {
        outColor = X52LedColor::Amber;
        return true;
    }
    if (name == "green" || name == "Green") {
        outColor = X52LedColor::Green;
        return true;
    }
    if (name == "on" || name == "On") {
        outColor = X52LedColor::On;
        return true;
    }
    return false;
}

bool ParseX52ProHidReport(std::span<const uint8_t> data,
                          X52InputState& outState,
                          int lastValidMode) {
    if (data.size() != kHidReportSize) {
        return false;
    }

    uint64_t rawButtons = 0;
    for (int i = 4; i >= 0; --i) {
        rawButtons = (rawButtons << 8) | static_cast<uint64_t>(data[8 + i]);
    }
    // Mask to 39 valid buttons (bits 0..38)
    constexpr uint64_t kValidButtonsMask = (uint64_t{1} << kButtonCount) - 1;
    outState.buttonMask = rawButtons & kValidButtonsMask;

    // Retain lastValidMode when rotary switch sits momentarily between detents.
    int resolvedMode = (lastValidMode >= 1 && lastValidMode <= 3) ? lastValidMode : 1;
    if (BitSet(outState.buttonMask, X52Button::Mode1)) {
        resolvedMode = 1;
    } else if (BitSet(outState.buttonMask, X52Button::Mode2)) {
        resolvedMode = 2;
    } else if (BitSet(outState.buttonMask, X52Button::Mode3)) {
        resolvedMode = 3;
    }
    outState.mode = resolvedMode;

    outState.pinkyPressed = BitSet(outState.buttonMask, X52Button::Pinky);
    outState.clutchPressed = BitSet(outState.buttonMask, X52Button::Clutch);
    return true;
}

bool IsModifierButton(int buttonId) {
    return buttonId == static_cast<int>(X52Button::Pinky) ||
           buttonId == static_cast<int>(X52Button::Mode1) ||
           buttonId == static_cast<int>(X52Button::Mode2) ||
           buttonId == static_cast<int>(X52Button::Mode3) ||
           buttonId == static_cast<int>(X52Button::Clutch);
}

std::optional<X52LedId> LedForButton(int buttonId) {
    switch (buttonId) {
    case static_cast<int>(X52Button::Fire):
        return X52LedId::Fire;
    case static_cast<int>(X52Button::A):
        return X52LedId::FireA;
    case static_cast<int>(X52Button::B):
        return X52LedId::FireB;
    case static_cast<int>(X52Button::D):
        return X52LedId::FireD;
    case static_cast<int>(X52Button::E):
        return X52LedId::FireE;
    case static_cast<int>(X52Button::T1):
    case static_cast<int>(X52Button::T2):
        return X52LedId::T1T2;
    case static_cast<int>(X52Button::T3):
    case static_cast<int>(X52Button::T4):
        return X52LedId::T3T4;
    case static_cast<int>(X52Button::T5):
    case static_cast<int>(X52Button::T6):
        return X52LedId::T5T6;
    case static_cast<int>(X52Button::Pov2N):
    case static_cast<int>(X52Button::Pov2E):
    case static_cast<int>(X52Button::Pov2S):
    case static_cast<int>(X52Button::Pov2W):
        return X52LedId::Pov2;
    case static_cast<int>(X52Button::Clutch):
        return X52LedId::Clutch;
    default:
        return std::nullopt;
    }
}

std::vector<X52ControlTransfer> BuildLedTransfers(X52LedId led, X52LedColor color) {
    const auto idx = static_cast<std::size_t>(led);
    if (idx >= kLedChannels.size()) {
        return {};
    }

    const auto& ch = kLedChannels[idx];
    if (ch.singleColor) {
        const bool turnOn = (color != X52LedColor::Off);
        return {{kCmdLedState, MakeLedValue(ch.primaryId, turnOn)}};
    }

    bool redOn = false;
    bool greenOn = false;
    switch (color) {
    case X52LedColor::Off:
        break;
    case X52LedColor::Red:
        redOn = true;
        break;
    case X52LedColor::Amber:
        redOn = true;
        greenOn = true;
        break;
    case X52LedColor::Green:
    case X52LedColor::On:
        greenOn = true;
        break;
    }

    return {
        {kCmdLedState, MakeLedValue(ch.primaryId, redOn)},
        {kCmdLedState, MakeLedValue(ch.greenId, greenOn)},
    };
}

std::vector<X52ControlTransfer> BuildMfdLineTransfers(uint8_t lineIndex,
                                                      std::string_view text) {
    if (lineIndex >= kMfdLines) {
        return {};
    }

    const uint16_t lineCmd = kMfdLineCommands[lineIndex];
    std::vector<X52ControlTransfer> transfers;
    transfers.reserve(9);

    // Clear the line before writing new character pairs
    transfers.push_back({static_cast<uint16_t>(lineCmd | kMfdClearMask), 0});

    const std::size_t len = std::min(text.size(), kMfdLineChars);
    for (std::size_t i = 0; i < len; i += 2) {
        auto sanitize = [](char ch) -> uint8_t {
            const auto u = static_cast<uint8_t>(ch);
            return (u >= 0x20 && u <= 0x7E) ? u : static_cast<uint8_t>(' ');
        };

        const uint8_t evenChar = sanitize(text[i]);
        const uint8_t oddChar = (i + 1 < len) ? sanitize(text[i + 1]) : static_cast<uint8_t>(' ');
        const uint16_t packed = static_cast<uint16_t>((static_cast<uint16_t>(oddChar) << 8) | evenChar);
        transfers.push_back({lineCmd, packed});
    }

    return transfers;
}

X52ControlTransfer BuildBrightnessTransfer(bool isMfd, uint8_t brightness) {
    const uint8_t clamped = std::min(brightness, kMaxBrightness);
    return {isMfd ? kCmdMfdBrightness : kCmdLedBrightness, clamped};
}

X52ControlTransfer BuildShiftTransfer(bool shifted) {
    return {kCmdShiftIndicator, shifted ? kIndicatorOn : kIndicatorOff};
}

X52ControlTransfer BuildBlinkTransfer(bool blinking) {
    return {kCmdBlinkIndicator, blinking ? kIndicatorOn : kIndicatorOff};
}

X52ControlTransfer BuildClock1Transfer(int hour, int minute, bool is24h) {
    const uint16_t h24 = is24h ? 1u : 0u;
    const uint16_t h = static_cast<uint16_t>(std::clamp(hour, 0, 23)) & 0x7Fu;
    const uint16_t m = static_cast<uint16_t>(std::clamp(minute, 0, 59)) & 0xFFu;
    const uint16_t value = static_cast<uint16_t>((h24 << 15) | (h << 8) | m);
    return {kCmdClock1, value};
}

X52ControlTransfer BuildClockOffsetTransfer(uint8_t clockSlot,
                                            int offsetMinutes,
                                            bool is24h) {
    const uint16_t index = (clockSlot == 3) ? kCmdClock3Offset : kCmdClock2Offset;

    int offset = offsetMinutes;
    // Wrap offsets larger than +/- 1023 minutes modulo 24h so they fit the 10-bit field
    while (offset > 1023) {
        offset -= 1440;
    }
    while (offset < -1023) {
        offset += 1440;
    }

    const uint16_t negative = (offset < 0) ? 1u : 0u;
    const uint16_t absOffset = static_cast<uint16_t>(negative ? -offset : offset) & 0x3FFu;
    const uint16_t h24 = is24h ? 1u : 0u;
    const uint16_t value = static_cast<uint16_t>((h24 << 15) | (negative << 10) | absOffset);
    return {index, value};
}

std::pair<X52ControlTransfer, X52ControlTransfer> BuildDateTransfers(
    int year2Digit, int month, int day, X52DateFormat format) {
    const uint16_t yy = static_cast<uint16_t>(std::clamp(year2Digit, 0, 99));
    const uint16_t mm = static_cast<uint16_t>(std::clamp(month, 1, 12));
    const uint16_t dd = static_cast<uint16_t>(std::clamp(day, 1, 31));

    uint16_t valDdMm = 0;
    uint16_t valYear = 0;
    switch (format) {
    case X52DateFormat::YYMMDD:
        valDdMm = static_cast<uint16_t>((mm << 8) | yy);
        valYear = dd;
        break;
    case X52DateFormat::MMDDYY:
        valDdMm = static_cast<uint16_t>((dd << 8) | mm);
        valYear = yy;
        break;
    case X52DateFormat::DDMMYY:
    default:
        valDdMm = static_cast<uint16_t>((mm << 8) | dd);
        valYear = yy;
        break;
    }

    return {
        {kCmdDateDdMm, valDdMm},
        {kCmdDateYear, valYear},
    };
}

} // namespace x52
