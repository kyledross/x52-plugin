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

#include "hardware/X52Device.h"

#include <hidapi/hidapi.h>
#include <libusb.h>

#include <algorithm>
#include <array>
#include <chrono>

namespace x52 {

namespace {

constexpr auto kReconnectInterval = std::chrono::milliseconds(1500);
constexpr auto kTransferPacing = std::chrono::milliseconds(2);
constexpr int kHidReadTimeoutMs = 50;
constexpr unsigned int kUsbTransferTimeoutMs = 1000;
constexpr int kMaxTransferRetries = 3;

} // namespace

X52Device::X52Device() = default;

X52Device::~X52Device() {
    Stop();
}

void X52Device::Start() {
    bool expected = false;
    if (!m_running.compare_exchange_strong(expected, true)) {
        return;
    }

    hid_init();
    m_readerThread = std::thread(&X52Device::HidReaderLoop, this);
    m_writerThread = std::thread(&X52Device::UsbWriterLoop, this);
}

void X52Device::Stop() {
    bool expected = true;
    if (!m_running.compare_exchange_strong(expected, false)) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
    }
    m_outputCv.notify_all();

    if (m_readerThread.joinable()) {
        m_readerThread.join();
    }
    if (m_writerThread.joinable()) {
        m_writerThread.join();
    }

    hid_exit();
}

bool X52Device::IsConnected() const {
    return m_hidConnected.load(std::memory_order_relaxed) ||
           m_usbConnected.load(std::memory_order_relaxed);
}

int X52Device::CurrentMode() const {
    return m_currentMode.load(std::memory_order_relaxed);
}

bool X52Device::IsPinkyShifted() const {
    return m_pinkyShifted.load(std::memory_order_relaxed);
}

bool X52Device::IsClutchPressed() const {
    return m_clutchPressed.load(std::memory_order_relaxed);
}

std::vector<X52ButtonEvent> X52Device::DrainEvents() {
    std::lock_guard<std::mutex> lock(m_eventMutex);
    std::vector<X52ButtonEvent> drained;
    drained.swap(m_eventQueue);
    return drained;
}

void X52Device::SetMfdLine(uint8_t lineIndex, std::string text) {
    if (lineIndex >= kMfdLines) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        if (m_desiredOutput.mfdLines[lineIndex] == text) {
            return;
        }
        m_desiredOutput.mfdLines[lineIndex] = std::move(text);
        m_dirtyMask |= (kDirtyLine1 << lineIndex);
    }
    m_outputCv.notify_one();
}

void X52Device::SetMfdBrightness(uint8_t brightness) {
    const uint8_t clamped = std::min(brightness, kMaxBrightness);
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        if (m_desiredOutput.mfdBrightness == clamped) {
            return;
        }
        m_desiredOutput.mfdBrightness = clamped;
        m_dirtyMask |= kDirtyMfdBrightness;
    }
    m_outputCv.notify_one();
}

void X52Device::SetLedBrightness(uint8_t brightness) {
    const uint8_t clamped = std::min(brightness, kMaxBrightness);
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        if (m_desiredOutput.ledBrightness == clamped) {
            return;
        }
        m_desiredOutput.ledBrightness = clamped;
        m_dirtyMask |= kDirtyLedBrightness;
    }
    m_outputCv.notify_one();
}

void X52Device::SetLedColor(X52LedId led, X52LedColor color) {
    const auto idx = static_cast<std::size_t>(led);
    if (idx >= kLedCount) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        if (m_desiredOutput.leds[idx] == color) {
            return;
        }
        m_desiredOutput.leds[idx] = color;
        m_dirtyMask |= (1u << (kDirtyLedsStartBit + idx));
    }
    m_outputCv.notify_one();
}

void X52Device::SetShiftIndicator(bool shifted) {
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        if (m_desiredOutput.shiftIndicator == shifted) {
            return;
        }
        m_desiredOutput.shiftIndicator = shifted;
        m_dirtyMask |= kDirtyShift;
    }
    m_outputCv.notify_one();
}

void X52Device::SetBlinkIndicator(bool blinking) {
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        if (m_desiredOutput.blinkIndicator == blinking) {
            return;
        }
        m_desiredOutput.blinkIndicator = blinking;
        m_dirtyMask |= kDirtyBlink;
    }
    m_outputCv.notify_one();
}

void X52Device::SetClock(const X52ClockConfig& clock) {
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        m_desiredOutput.clock = clock;
        m_dirtyMask |= kDirtyClock;
    }
    m_outputCv.notify_one();
}

void X52Device::SetDate(const X52DateConfig& date) {
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        m_desiredOutput.date = date;
        m_dirtyMask |= kDirtyDate;
    }
    m_outputCv.notify_one();
}

hid_device* X52Device::OpenHidDevice() {
    hid_device* dev = hid_open(kVendorId, kProductIdX52Pro, nullptr);
    return dev;
}

void X52Device::HidReaderLoop() {
    hid_device* dev = nullptr;
    bool haveBaseline = false;
    uint64_t prevButtons = 0;
    int lastMode = 1;
    std::array<uint8_t, 64> buf{};

    while (m_running.load(std::memory_order_relaxed)) {
        if (!dev) {
            dev = OpenHidDevice();
            if (!dev) {
                m_hidConnected.store(false, std::memory_order_relaxed);
                haveBaseline = false;
                std::this_thread::sleep_for(kReconnectInterval);
                continue;
            }
            m_hidConnected.store(true, std::memory_order_relaxed);
            haveBaseline = false;
        }

        const int bytesRead = hid_read_timeout(dev, buf.data(), buf.size(), kHidReadTimeoutMs);
        if (bytesRead < 0) {
            hid_close(dev);
            dev = nullptr;
            m_hidConnected.store(false, std::memory_order_relaxed);
            m_pinkyShifted.store(false, std::memory_order_relaxed);
            m_clutchPressed.store(false, std::memory_order_relaxed);
            haveBaseline = false;
            continue;
        }
        if (bytesRead == 0) {
            continue;
        }

        X52InputState state{};
        if (!ParseX52ProHidReport(std::span<const uint8_t>(buf.data(), static_cast<std::size_t>(bytesRead)),
                                  state, lastMode)) {
            continue;
        }

        lastMode = state.mode;
        m_currentMode.store(state.mode, std::memory_order_relaxed);
        m_pinkyShifted.store(state.pinkyPressed, std::memory_order_relaxed);
        m_clutchPressed.store(state.clutchPressed, std::memory_order_relaxed);

        if (!haveBaseline) {
            prevButtons = state.buttonMask;
            haveBaseline = true;
            continue;
        }

        const uint64_t changed = prevButtons ^ state.buttonMask;
        if (changed != 0) {
            std::lock_guard<std::mutex> lock(m_eventMutex);
            for (int b = 0; b < kButtonCount; ++b) {
                const uint64_t bit = uint64_t{1} << b;
                if ((changed & bit) != 0) {
                    const bool pressed = (state.buttonMask & bit) != 0;
                    m_eventQueue.push_back(X52ButtonEvent{
                        .button = b,
                        .pressed = pressed,
                        .mode = state.mode,
                        .shifted = state.pinkyPressed,
                    });
                }
            }
            prevButtons = state.buttonMask;
        }
    }

    if (dev) {
        hid_close(dev);
    }
    m_hidConnected.store(false, std::memory_order_relaxed);
}

libusb_device_handle* X52Device::OpenUsbDevice(libusb_context* ctx) {
    if (!ctx) {
        return nullptr;
    }
    // Endpoint 0 vendor requests work without detaching kernel usbhid or claiming interfaces.
    return libusb_open_device_with_vid_pid(ctx, kVendorId, kProductIdX52Pro);
}

bool X52Device::SendControlTransfer(libusb_device_handle* handle,
                                    const X52ControlTransfer& xfer,
                                    bool& outDeviceLost) {
    outDeviceLost = false;
    if (!handle) {
        outDeviceLost = true;
        return false;
    }

    int rc = LIBUSB_ERROR_OTHER;
    for (int attempt = 0; attempt < kMaxTransferRetries; ++attempt) {
        rc = libusb_control_transfer(handle,
                                     kVendorRequestType,
                                     kVendorRequest,
                                     xfer.value,
                                     xfer.index,
                                     nullptr,
                                     0,
                                     kUsbTransferTimeoutMs);
        if (rc == LIBUSB_SUCCESS) {
            std::this_thread::sleep_for(kTransferPacing);
            return true;
        }
        if (rc == LIBUSB_ERROR_NO_DEVICE) {
            outDeviceLost = true;
            return false;
        }
        std::this_thread::sleep_for(kTransferPacing);
    }

    return false;
}

void X52Device::FlushDirtyState(libusb_device_handle*& handle, uint32_t mask, bool allowWhenStopping) {
    X52HardwareOutputState snapshot;
    {
        std::lock_guard<std::mutex> lock(m_outputMutex);
        snapshot = m_desiredOutput;
    }

    std::vector<X52ControlTransfer> batch;
    batch.reserve(64);

    if ((mask & kDirtyMfdBrightness) != 0) {
        batch.push_back(BuildBrightnessTransfer(true, snapshot.mfdBrightness));
    }
    if ((mask & kDirtyLedBrightness) != 0) {
        batch.push_back(BuildBrightnessTransfer(false, snapshot.ledBrightness));
    }
    if ((mask & kDirtyShift) != 0) {
        batch.push_back(BuildShiftTransfer(snapshot.shiftIndicator));
    }
    if ((mask & kDirtyBlink) != 0) {
        batch.push_back(BuildBlinkTransfer(snapshot.blinkIndicator));
    }

    for (std::size_t i = 0; i < kLedCount; ++i) {
        if ((mask & (1u << (kDirtyLedsStartBit + i))) != 0) {
            auto ledTransfers = BuildLedTransfers(static_cast<X52LedId>(i), snapshot.leds[i]);
            batch.insert(batch.end(), ledTransfers.begin(), ledTransfers.end());
        }
    }

    for (uint8_t line = 0; line < kMfdLines; ++line) {
        if ((mask & (kDirtyLine1 << line)) != 0) {
            auto lineTransfers = BuildMfdLineTransfers(line, snapshot.mfdLines[line]);
            batch.insert(batch.end(), lineTransfers.begin(), lineTransfers.end());
        }
    }

    if ((mask & kDirtyClock) != 0) {
        batch.push_back(BuildClock1Transfer(snapshot.clock.clock1Hour,
                                            snapshot.clock.clock1Minute,
                                            snapshot.clock.clock1Is24h));
        batch.push_back(BuildClockOffsetTransfer(2,
                                                 snapshot.clock.clock2OffsetMinutes,
                                                 snapshot.clock.clock2Is24h));
        batch.push_back(BuildClockOffsetTransfer(3,
                                                 snapshot.clock.clock3OffsetMinutes,
                                                 snapshot.clock.clock3Is24h));
    }

    if ((mask & kDirtyDate) != 0) {
        auto [ddMm, year] = BuildDateTransfers(snapshot.date.year2Digit,
                                               snapshot.date.month,
                                               snapshot.date.day,
                                               snapshot.date.format);
        batch.push_back(ddMm);
        batch.push_back(year);
    }

    for (const auto& xfer : batch) {
        if (!allowWhenStopping && !m_running.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(m_outputMutex);
            m_dirtyMask |= mask;
            break;
        }
        bool deviceLost = false;
        if (!SendControlTransfer(handle, xfer, deviceLost) && deviceLost) {
            libusb_close(handle);
            handle = nullptr;
            m_usbConnected.store(false, std::memory_order_relaxed);
            std::lock_guard<std::mutex> lock(m_outputMutex);
            m_dirtyMask = kDirtyAll;
            break;
        }
    }
}

void X52Device::UsbWriterLoop() {
    libusb_context* ctx = nullptr;
    if (libusb_init(&ctx) != LIBUSB_SUCCESS) {
        return;
    }

    libusb_device_handle* handle = nullptr;

    while (m_running.load(std::memory_order_relaxed)) {
        if (!handle) {
            handle = OpenUsbDevice(ctx);
            if (!handle) {
                m_usbConnected.store(false, std::memory_order_relaxed);
                std::unique_lock<std::mutex> lock(m_outputMutex);
                m_outputCv.wait_for(lock, kReconnectInterval, [this] {
                    return !m_running.load(std::memory_order_relaxed);
                });
                continue;
            }
            m_usbConnected.store(true, std::memory_order_relaxed);
            {
                std::lock_guard<std::mutex> lock(m_outputMutex);
                m_dirtyMask = kDirtyAll;
            }
        }

        uint32_t maskToFlush = 0;
        {
            std::unique_lock<std::mutex> lock(m_outputMutex);
            m_outputCv.wait_for(lock, kReconnectInterval, [this] {
                return !m_running.load(std::memory_order_relaxed) || m_dirtyMask != 0;
            });
            if (!m_running.load(std::memory_order_relaxed)) {
                break;
            }
            maskToFlush = m_dirtyMask;
            m_dirtyMask = 0;
        }

        if (maskToFlush != 0) {
            FlushDirtyState(handle, maskToFlush);
        }
    }

    if (handle) {
        uint32_t finalMask = 0;
        {
            std::lock_guard<std::mutex> lock(m_outputMutex);
            finalMask = m_dirtyMask;
            m_dirtyMask = 0;
        }
        if (finalMask != 0) {
            FlushDirtyState(handle, finalMask, /*allowWhenStopping=*/true);
        }
    }

    if (handle) {
        libusb_close(handle);
    }
    m_usbConnected.store(false, std::memory_order_relaxed);
    libusb_exit(ctx);
}

} // namespace x52
