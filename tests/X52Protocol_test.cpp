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

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

namespace x52 {
namespace {

std::array<uint8_t, kHidReportSize> MakeEmptyReport() {
    return {};
}

void SetButtonBit(std::array<uint8_t, kHidReportSize>& report, int bitIndex) {
    const int byteOffset = 8 + (bitIndex / 8);
    const int bitOffset = bitIndex % 8;
    report[static_cast<std::size_t>(byteOffset)] |= static_cast<uint8_t>(1u << bitOffset);
}

TEST(X52ProtocolHidTest, RejectsInvalidLengths) {
    X52InputState state{};
    std::array<uint8_t, 14> shortReport{};
    std::array<uint8_t, 16> longReport{};

    EXPECT_FALSE(ParseX52ProHidReport(std::span<const uint8_t>{}, state));
    EXPECT_FALSE(ParseX52ProHidReport(shortReport, state));
    EXPECT_FALSE(ParseX52ProHidReport(longReport, state));
}

TEST(X52ProtocolHidTest, DecodesButtonsAndModifiers) {
    auto report = MakeEmptyReport();
    SetButtonBit(report, static_cast<int>(X52Button::Trigger1));
    SetButtonBit(report, static_cast<int>(X52Button::Pinky));
    SetButtonBit(report, static_cast<int>(X52Button::Trigger2));
    SetButtonBit(report, static_cast<int>(X52Button::Mode2));
    SetButtonBit(report, static_cast<int>(X52Button::ButtonInfo));
    SetButtonBit(report, static_cast<int>(X52Button::MfdWheelSelect));
    // Bit 39 in data[12] is unused and must be masked out.
    report[12] |= 0x80u;
    // Main POV 1 in upper nibble of byte 13 should be ignored without affecting buttons.
    report[13] = 0x50u;
    // Ministick X = 12 (low nibble), Y = 3 (high nibble) in byte 14.
    report[14] = static_cast<uint8_t>((3u << 4) | 12u);
    SetButtonBit(report, static_cast<int>(X52Button::MouseClick));

    X52InputState state{};
    ASSERT_TRUE(ParseX52ProHidReport(report, state, 1));
    EXPECT_EQ(state.mode, 2);
    EXPECT_TRUE(state.pinkyPressed);
    EXPECT_TRUE(state.buttonInfoPressed);
    EXPECT_EQ(state.mouseX, 12);
    EXPECT_EQ(state.mouseY, 3);
    EXPECT_TRUE(state.mouseClickPressed);

    EXPECT_NE(state.buttonMask & (uint64_t{1} << 0), 0u);
    EXPECT_NE(state.buttonMask & (uint64_t{1} << 5), 0u);
    EXPECT_NE(state.buttonMask & (uint64_t{1} << 14), 0u);
    EXPECT_NE(state.buttonMask & (uint64_t{1} << 28), 0u);
    EXPECT_NE(state.buttonMask & (uint64_t{1} << 30), 0u);
    EXPECT_NE(state.buttonMask & (uint64_t{1} << 38), 0u);
    EXPECT_EQ(state.buttonMask & (uint64_t{1} << 39), 0u);
}

TEST(X52ProtocolHidTest, RetainsLastValidModeWhenRotaryBetweenDetents) {
    auto report = MakeEmptyReport();
    X52InputState state{};

    ASSERT_TRUE(ParseX52ProHidReport(report, state, 3));
    EXPECT_EQ(state.mode, 3);

    SetButtonBit(report, static_cast<int>(X52Button::Mode1));
    ASSERT_TRUE(ParseX52ProHidReport(report, state, 3));
    EXPECT_EQ(state.mode, 1);
}

TEST(X52ProtocolLedTest, BuildsSingleColorAndBiColorLedTransfers) {
    const auto fireOn = BuildLedTransfers(X52LedId::Fire, X52LedColor::On);
    ASSERT_EQ(fireOn.size(), 1u);
    EXPECT_EQ(fireOn[0].index, kCmdLedState);
    EXPECT_EQ(fireOn[0].value, 0x0101u);

    const auto throttleOff = BuildLedTransfers(X52LedId::Throttle, X52LedColor::Off);
    ASSERT_EQ(throttleOff.size(), 1u);
    EXPECT_EQ(throttleOff[0].value, 0x1400u);

    const auto fireAAmber = BuildLedTransfers(X52LedId::FireA, X52LedColor::Amber);
    ASSERT_EQ(fireAAmber.size(), 2u);
    EXPECT_EQ(fireAAmber[0].value, 0x0201u); // Red ON
    EXPECT_EQ(fireAAmber[1].value, 0x0301u); // Green ON

    const auto buttonInfoRed = BuildLedTransfers(X52LedId::ButtonInfo, X52LedColor::Red);
    ASSERT_EQ(buttonInfoRed.size(), 2u);
    EXPECT_EQ(buttonInfoRed[0].value, 0x1201u); // Red ON
    EXPECT_EQ(buttonInfoRed[1].value, 0x1300u); // Green OFF

    const auto pov2Green = BuildLedTransfers(X52LedId::Pov2, X52LedColor::Green);
    ASSERT_EQ(pov2Green.size(), 2u);
    EXPECT_EQ(pov2Green[0].value, 0x1000u); // Red OFF
    EXPECT_EQ(pov2Green[1].value, 0x1101u); // Green ON

    const auto t1Off = BuildLedTransfers(X52LedId::T1T2, X52LedColor::Off);
    ASSERT_EQ(t1Off.size(), 2u);
    EXPECT_EQ(t1Off[0].value, 0x0a00u);
    EXPECT_EQ(t1Off[1].value, 0x0b00u);
}

TEST(X52ProtocolMfdTest, ClearsAndPacksEvenOddAndTruncatedLines) {
    const auto line1 = BuildMfdLineTransfers(0, "ABC");
    ASSERT_EQ(line1.size(), 3u);
    EXPECT_EQ(line1[0].index, 0xd9u); // Clear Line 1
    EXPECT_EQ(line1[0].value, 0x0000u);
    EXPECT_EQ(line1[1].index, 0xd1u);
    EXPECT_EQ(line1[1].value, static_cast<uint16_t>(('B' << 8) | 'A'));
    EXPECT_EQ(line1[2].index, 0xd1u);
    EXPECT_EQ(line1[2].value, static_cast<uint16_t>((' ' << 8) | 'C'));

    const auto line3 = BuildMfdLineTransfers(2, "1234567890123456EXTRA");
    ASSERT_EQ(line3.size(), 9u); // 1 clear + 8 pairs (16 chars)
    EXPECT_EQ(line3[0].index, 0xdcu); // Clear Line 3 (0xd4 | 0x08)
    EXPECT_EQ(line3[8].index, 0xd4u);
    EXPECT_EQ(line3[8].value, static_cast<uint16_t>(('6' << 8) | '5'));

    const auto emptyLine2 = BuildMfdLineTransfers(1, "");
    ASSERT_EQ(emptyLine2.size(), 1u);
    EXPECT_EQ(emptyLine2[0].index, 0xdau); // Clear Line 2

    const auto invalidLine = BuildMfdLineTransfers(3, "Test");
    EXPECT_TRUE(invalidLine.empty());
}

TEST(X52ProtocolMfdTest, SanitizesControlCharactersInMfdText) {
    const auto xfers = BuildMfdLineTransfers(0, "A\n");
    ASSERT_EQ(xfers.size(), 2u);
    EXPECT_EQ(xfers[1].value, static_cast<uint16_t>((' ' << 8) | 'A'));
}

TEST(X52ProtocolMfdTest, TransliteratesUtf8AccentsAndPunctuationWithin16Chars) {
    EXPECT_EQ(SanitizeMfdText("A\xC3\xA9rospatiale \xE2\x80\x94 Concorde"),
              "Aerospatiale - C");
    EXPECT_EQ(SanitizeMfdText("C172 \xE2\x80\x9C" "Skyhawk\xE2\x80\x9D"),
              "C172 \"Skyhawk\"");
}

TEST(X52ProtocolEdgeTrackerTest, SuppressesInitialModeBitWhilePreservingFirstButtonPress) {
    X52ReportEdgeTracker tracker;
    X52InputState state{};
    std::vector<X52ButtonEvent> events;

    // First report arrives with Mode 2 active AND Button A pressed from idle:
    // Mode 2 should not emit a synthetic press, while Button A MUST emit a press.
    auto report1 = MakeEmptyReport();
    SetButtonBit(report1, static_cast<int>(X52Button::Mode2));
    SetButtonBit(report1, static_cast<int>(X52Button::A));
    ASSERT_TRUE(tracker.ProcessReport(report1, state, events));
    EXPECT_EQ(state.mode, 2);
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].button, static_cast<int>(X52Button::A));
    EXPECT_TRUE(events[0].pressed);
    EXPECT_EQ(events[0].mode, 2);
    EXPECT_FALSE(events[0].shifted);

    // Releasing Button A emits the matching release event.
    events.clear();
    auto report2 = MakeEmptyReport();
    SetButtonBit(report2, static_cast<int>(X52Button::Mode2));
    ASSERT_TRUE(tracker.ProcessReport(report2, state, events));
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].button, static_cast<int>(X52Button::A));
    EXPECT_FALSE(events[0].pressed);

    // Resetting and receiving an idle Mode 3 report emits zero events.
    tracker.Reset();
    events.clear();
    auto report3 = MakeEmptyReport();
    SetButtonBit(report3, static_cast<int>(X52Button::Mode3));
    ASSERT_TRUE(tracker.ProcessReport(report3, state, events));
    EXPECT_EQ(state.mode, 3);
    EXPECT_TRUE(events.empty());
}

TEST(X52ProtocolControlTest, BrightnessShiftAndBlinkTransfers) {
    const auto mfdBright = BuildBrightnessTransfer(true, 200);
    EXPECT_EQ(mfdBright.index, kCmdMfdBrightness);
    EXPECT_EQ(mfdBright.value, 128u);

    const auto ledBright = BuildBrightnessTransfer(false, 64);
    EXPECT_EQ(ledBright.index, kCmdLedBrightness);
    EXPECT_EQ(ledBright.value, 64u);

    const auto shiftOn = BuildShiftTransfer(true);
    EXPECT_EQ(shiftOn.index, kCmdShiftIndicator);
    EXPECT_EQ(shiftOn.value, 0x51u);

    const auto shiftOff = BuildShiftTransfer(false);
    EXPECT_EQ(shiftOff.value, 0x50u);

    const auto blinkOn = BuildBlinkTransfer(true);
    EXPECT_EQ(blinkOn.index, kCmdBlinkIndicator);
    EXPECT_EQ(blinkOn.value, 0x51u);
}

TEST(X52ProtocolClockDateTest, BuildsClockAndDateTransfers) {
    const auto clk1 = BuildClock1Transfer(14, 35, true);
    EXPECT_EQ(clk1.index, kCmdClock1);
    EXPECT_EQ(clk1.value, static_cast<uint16_t>((1u << 15) | (14u << 8) | 35u));

    const auto clk2Neg = BuildClockOffsetTransfer(2, -300, false);
    EXPECT_EQ(clk2Neg.index, kCmdClock2Offset);
    EXPECT_EQ(clk2Neg.value, static_cast<uint16_t>((1u << 10) | 300u));

    // +22 hours (+1320 min) wraps around to -120 min
    const auto clk3Wrap = BuildClockOffsetTransfer(3, 1320, true);
    EXPECT_EQ(clk3Wrap.index, kCmdClock3Offset);
    EXPECT_EQ(clk3Wrap.value, static_cast<uint16_t>((1u << 15) | (1u << 10) | 120u));

    const auto [ddMm, yr] = BuildDateTransfers(26, 12, 1, X52DateFormat::MMDDYY);
    EXPECT_EQ(ddMm.index, kCmdDateDdMm);
    EXPECT_EQ(ddMm.value, static_cast<uint16_t>((1u << 8) | 12u));
    EXPECT_EQ(yr.index, kCmdDateYear);
    EXPECT_EQ(yr.value, 26u);
}

TEST(X52ProtocolLookupTest, LedKeyAndColorRoundTrip) {
    X52LedId led{};
    ASSERT_TRUE(ParseLedKeyName("t1_t2", led));
    EXPECT_EQ(led, X52LedId::T1T2);
    EXPECT_EQ(LedKeyName(led), "t1_t2");
    ASSERT_TRUE(ParseLedKeyName("button_info", led));
    EXPECT_EQ(led, X52LedId::ButtonInfo);
    EXPECT_EQ(LedKeyName(led), "button_info");
    ASSERT_TRUE(ParseLedKeyName("clutch", led));
    EXPECT_EQ(led, X52LedId::ButtonInfo);
    EXPECT_FALSE(IsSingleColorLed(led));
    EXPECT_TRUE(IsSingleColorLed(X52LedId::Fire));
    EXPECT_TRUE(IsSingleColorLed(X52LedId::Throttle));

    X52LedColor color{};
    ASSERT_TRUE(ParseLedColorName("Amber", color));
    EXPECT_EQ(color, X52LedColor::Amber);
    EXPECT_EQ(LedColorName(color), "amber");
}

TEST(X52ProtocolLookupTest, MapsButtonsToAssociatedLeds) {
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::Fire)), X52LedId::Fire);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::A)), X52LedId::FireA);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::B)), X52LedId::FireB);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::D)), X52LedId::FireD);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::E)), X52LedId::FireE);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::T1)), X52LedId::T1T2);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::T2)), X52LedId::T1T2);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::T3)), X52LedId::T3T4);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::T4)), X52LedId::T3T4);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::T5)), X52LedId::T5T6);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::T6)), X52LedId::T5T6);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::Pov2N)), X52LedId::Pov2);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::Pov2E)), X52LedId::Pov2);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::Pov2S)), X52LedId::Pov2);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::Pov2W)), X52LedId::Pov2);
    EXPECT_EQ(LedForButton(static_cast<int>(X52Button::ButtonInfo)), X52LedId::ButtonInfo);

    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::Trigger1)).has_value());
    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::C)).has_value());
    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::Pinky)).has_value());
    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::Trigger2)).has_value());
    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::ThrottleHatN)).has_value());
    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::Mode1)).has_value());
    EXPECT_FALSE(LedForButton(static_cast<int>(X52Button::MfdFunction)).has_value());
    EXPECT_FALSE(LedForButton(-1).has_value());
    EXPECT_FALSE(LedForButton(kButtonCount).has_value());
}

TEST(X52ProtocolLookupTest, IdentifiesFirmwareReservedMfdButtons) {
    EXPECT_TRUE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdFunction)));
    EXPECT_TRUE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdStartStop)));
    EXPECT_TRUE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdReset)));

    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::ButtonInfo)));
    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdPgUp)));
    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdPgDn)));
    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdWheelUp)));
    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdWheelDn)));
    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::MfdWheelSelect)));
    EXPECT_FALSE(IsFirmwareReservedButton(static_cast<int>(X52Button::Trigger1)));
    EXPECT_FALSE(IsFirmwareReservedButton(-1));
    EXPECT_FALSE(IsFirmwareReservedButton(kButtonCount));
}

} // namespace
} // namespace x52
