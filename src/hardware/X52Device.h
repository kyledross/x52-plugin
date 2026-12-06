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

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct hid_device_;
using hid_device = struct hid_device_;
struct libusb_context;
struct libusb_device_handle;

namespace x52 {

/**
 * @brief Linux X52 Pro hardware driver using hidapi (hidraw) for inputs
 *        and libusb-1.0 Endpoint 0 vendor control transfers for MFD/LED outputs.
 *
 * Coexists with the kernel usbhid driver so X-Plane continues reading all
 * analog axes and Main POV 1 natively.
 */
class X52Device final : public IX52Device {
public:
    X52Device();
    ~X52Device() override;

    X52Device(const X52Device&) = delete;
    X52Device& operator=(const X52Device&) = delete;

    void Start() override;
    void Stop() override;

    bool IsConnected() const override;
    bool HasInputState() const override;
    std::string ConnectionError() const override;
    int CurrentMode() const override;
    bool IsPinkyShifted() const override;
    bool IsButtonInfoPressed() const override;
    uint8_t MouseStickX() const override;
    uint8_t MouseStickY() const override;
    bool IsMouseClickPressed() const override;
    bool IsScrollPressPressed() const override;
    int DrainScrollWheelDelta() override;

    std::vector<X52ButtonEvent> DrainEvents() override;

    void SetMfdLine(uint8_t lineIndex, std::string text) override;
    void SetMfdBrightness(uint8_t brightness) override;
    void SetLedBrightness(uint8_t brightness) override;
    void SetLedColor(X52LedId led, X52LedColor color) override;
    void SetShiftIndicator(bool shifted) override;
    void SetBlinkIndicator(bool blinking) override;
    void SetClock(const X52ClockConfig& clock) override;
    void SetDate(const X52DateConfig& date) override;

private:
    enum DirtyBit : uint32_t {
        kDirtyLine1 = 1u << 0,
        kDirtyLine2 = 1u << 1,
        kDirtyLine3 = 1u << 2,
        kDirtyMfdBrightness = 1u << 3,
        kDirtyLedBrightness = 1u << 4,
        kDirtyShift = 1u << 5,
        kDirtyBlink = 1u << 6,
        kDirtyClock = 1u << 7,
        kDirtyDate = 1u << 8,
        kDirtyLedsStartBit = 9,
        kDirtyAll = 0xFFFFFFFFu
    };

    void HidReaderLoop();
    void UsbWriterLoop();

    hid_device* OpenHidDevice();
    libusb_device_handle* OpenUsbDevice(libusb_context* ctx, bool& outDevicePresent);
    void SetConnectionError(std::string error);
    bool SendControlTransfer(libusb_device_handle* handle,
                             const X52ControlTransfer& xfer,
                             bool& outDeviceLost);
    void FlushDirtyState(libusb_device_handle*& handle, uint32_t mask, bool allowWhenStopping = false);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_hidConnected{false};
    std::atomic<bool> m_hasInputState{false};
    std::atomic<bool> m_usbConnected{false};
    std::atomic<bool> m_usbDevicePresent{false};
    std::atomic<int> m_currentMode{1};
    std::atomic<bool> m_pinkyShifted{false};
    std::atomic<bool> m_buttonInfoPressed{false};
    std::atomic<uint8_t> m_mouseX{kMouseAxisCenter};
    std::atomic<uint8_t> m_mouseY{kMouseAxisCenter};
    std::atomic<bool> m_mouseClickPressed{false};
    std::atomic<bool> m_scrollPressPressed{false};
    std::atomic<int> m_pendingScrollDelta{0};

    mutable std::mutex m_errorMutex;
    std::string m_connectionError;

    mutable std::mutex m_eventMutex;
    std::vector<X52ButtonEvent> m_eventQueue;

    std::mutex m_outputMutex;
    std::condition_variable m_outputCv;
    X52HardwareOutputState m_desiredOutput{};
    uint32_t m_dirtyMask = kDirtyAll;

    std::thread m_readerThread;
    std::thread m_writerThread;
};

} // namespace x52
