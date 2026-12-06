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
    {false, 0x12, 0x13}, // ButtonInfo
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
    "Button Info (i)",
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
    "button_info",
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

constexpr uint64_t kModeButtonsMask =
    (uint64_t{1} << static_cast<int>(X52Button::Mode1)) |
    (uint64_t{1} << static_cast<int>(X52Button::Mode2)) |
    (uint64_t{1} << static_cast<int>(X52Button::Mode3));

uint32_t DecodeNextUtf8Codepoint(std::string_view text, std::size_t& pos) {
    const auto b0 = static_cast<uint8_t>(text[pos]);
    if (b0 < 0x80u) {
        ++pos;
        return b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && pos + 1 < text.size()) {
        const auto b1 = static_cast<uint8_t>(text[pos + 1]);
        if ((b1 & 0xC0u) == 0x80u) {
            const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x1Fu) << 6) |
                                 static_cast<uint32_t>(b1 & 0x3Fu));
            if (cp >= 0x80u) {
                pos += 2;
                return cp;
            }
        }
    } else if ((b0 & 0xF0u) == 0xE0u && pos + 2 < text.size()) {
        const auto b1 = static_cast<uint8_t>(text[pos + 1]);
        const auto b2 = static_cast<uint8_t>(text[pos + 2]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
                                 (static_cast<uint32_t>(b1 & 0x3Fu) << 6) |
                                 static_cast<uint32_t>(b2 & 0x3Fu));
            if (cp >= 0x800u) {
                pos += 3;
                return cp;
            }
        }
    } else if ((b0 & 0xF8u) == 0xF0u && pos + 3 < text.size()) {
        const auto b1 = static_cast<uint8_t>(text[pos + 1]);
        const auto b2 = static_cast<uint8_t>(text[pos + 2]);
        const auto b3 = static_cast<uint8_t>(text[pos + 3]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x07u) << 18) |
                                 (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
                                 (static_cast<uint32_t>(b2 & 0x3Fu) << 6) |
                                 static_cast<uint32_t>(b3 & 0x3Fu));
            if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                pos += 4;
                return cp;
            }
        }
    }
    ++pos;
    return 0xFFFDu;
}

char TransliterateCodepointToAscii(uint32_t cp) {
    if (cp >= 0x20u && cp <= 0x7Eu) {
        return static_cast<char>(cp);
    }
    if (cp == 0x00A0u) {
        return ' ';
    }
    if ((cp >= 0x2010u && cp <= 0x2015u) || cp == 0x2212u) {
        return '-';
    }
    if (cp == 0x2018u || cp == 0x2019u) {
        return '\'';
    }
    if (cp == 0x201Cu || cp == 0x201Du) {
        return '"';
    }
    if (cp >= 0x00C0u && cp <= 0x00C5u) return 'A';
    if (cp == 0x00C7u) return 'C';
    if (cp >= 0x00C8u && cp <= 0x00CBu) return 'E';
    if (cp >= 0x00CCu && cp <= 0x00CFu) return 'I';
    if (cp == 0x00D1u) return 'N';
    if ((cp >= 0x00D2u && cp <= 0x00D6u) || cp == 0x00D8u) return 'O';
    if (cp >= 0x00D9u && cp <= 0x00DCu) return 'U';
    if (cp == 0x00DDu) return 'Y';
    if (cp >= 0x00E0u && cp <= 0x00E5u) return 'a';
    if (cp == 0x00E7u) return 'c';
    if (cp >= 0x00E8u && cp <= 0x00EBu) return 'e';
    if (cp >= 0x00ECu && cp <= 0x00EFu) return 'i';
    if (cp == 0x00F1u) return 'n';
    if ((cp >= 0x00F2u && cp <= 0x00F6u) || cp == 0x00F8u) return 'o';
    if (cp >= 0x00F9u && cp <= 0x00FCu) return 'u';
    if (cp == 0x00FDu || cp == 0x00FFu) return 'y';
    return ' ';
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
    if (key == "clutch") {
        outLed = X52LedId::ButtonInfo;
        return true;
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
    outState.buttonInfoPressed = BitSet(outState.buttonMask, X52Button::ButtonInfo);
    outState.mouseX = static_cast<uint8_t>(data[14] & 0x0Fu);
    outState.mouseY = static_cast<uint8_t>((data[14] >> 4) & 0x0Fu);
    outState.mouseClickPressed = BitSet(outState.buttonMask, X52Button::MouseClick);
    outState.scrollPressPressed = BitSet(outState.buttonMask, X52Button::ScrollPress);
    return true;
}

void X52ReportEdgeTracker::Reset() {
    m_hasBaseline = false;
    m_prevButtons = 0;
}

bool X52ReportEdgeTracker::ProcessReport(std::span<const uint8_t> report,
                                         X52InputState& outState,
                                         std::vector<X52ButtonEvent>& outEvents) {
    if (!ParseX52ProHidReport(report, outState, m_lastMode)) {
        return false;
    }

    m_lastMode = outState.mode;

    if (!m_hasBaseline) {
        m_prevButtons = outState.buttonMask & kModeButtonsMask;
        m_hasBaseline = true;
    }

    const uint64_t changed = m_prevButtons ^ outState.buttonMask;
    if (changed != 0) {
        for (int b = 0; b < kButtonCount; ++b) {
            const uint64_t bit = uint64_t{1} << b;
            if ((changed & bit) != 0) {
                const bool pressed = (outState.buttonMask & bit) != 0;
                outEvents.push_back(X52ButtonEvent{
                    .button = b,
                    .pressed = pressed,
                    .mode = outState.mode,
                    .shifted = outState.pinkyPressed,
                });
            }
        }
        m_prevButtons = outState.buttonMask;
    }

    return true;
}

bool IsModifierButton(int buttonId) {
    return buttonId == static_cast<int>(X52Button::Pinky) ||
           buttonId == static_cast<int>(X52Button::Mode1) ||
           buttonId == static_cast<int>(X52Button::Mode2) ||
           buttonId == static_cast<int>(X52Button::Mode3) ||
           buttonId == static_cast<int>(X52Button::ButtonInfo);
}

bool IsFirmwareReservedButton(int buttonId) {
    return buttonId == static_cast<int>(X52Button::MfdFunction) ||
           buttonId == static_cast<int>(X52Button::MfdStartStop) ||
           buttonId == static_cast<int>(X52Button::MfdReset);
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
    case static_cast<int>(X52Button::ButtonInfo):
        return X52LedId::ButtonInfo;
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

std::string SanitizeMfdText(std::string_view text, std::size_t maxChars) {
    std::string out;
    out.reserve(std::min(text.size(), maxChars));
    std::size_t pos = 0;
    while (pos < text.size() && out.size() < maxChars) {
        const uint32_t cp = DecodeNextUtf8Codepoint(text, pos);
        out.push_back(TransliterateCodepointToAscii(cp));
    }
    return out;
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

    const std::string sanitized = SanitizeMfdText(text, kMfdLineChars);
    const std::size_t len = sanitized.size();
    for (std::size_t i = 0; i < len; i += 2) {
        const auto evenChar = static_cast<uint8_t>(sanitized[i]);
        const auto oddChar = (i + 1 < len)
            ? static_cast<uint8_t>(sanitized[i + 1])
            : static_cast<uint8_t>(' ');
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
