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

#include <algorithm>
#include <chrono>
#include <cmath>

namespace x52::engine {

namespace {

constexpr auto kTickInterval = std::chrono::milliseconds(10); // 100 Hz
constexpr auto kIdleInterval = std::chrono::milliseconds(100);
constexpr double kAxisCenter = 7.5;
constexpr double kResponseExponent = 1.5;
constexpr double kMinPixelsPerSec = 100.0;
constexpr double kMaxPixelsPerSec = 1800.0;
constexpr double kMaxStepDtSeconds = 0.05;
constexpr double kVelocitySmoothingTauSeconds = 0.15;

} // namespace

MouseController::MouseController(IX52Device& device, IVirtualMouse& virtualMouse)
    : m_device(device),
      m_virtualMouse(virtualMouse) {}

MouseController::~MouseController() {
    Stop();
}

void MouseController::Start() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_running) {
        return;
    }
    m_running = true;
    m_openAttemptedFailed = false;
    m_leftHeld = false;
    m_rightHeld = false;
    m_accumX = 0.0;
    m_accumY = 0.0;
    m_currentNormX = 0.0;
    m_currentNormY = 0.0;
    m_workerThread = std::thread(&MouseController::WorkerLoop, this);
}

void MouseController::Stop() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running) {
            return;
        }
        m_running = false;
    }
    m_cv.notify_all();

    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_leftHeld) {
        m_virtualMouse.SetLeftButton(false);
        m_leftHeld = false;
    }
    if (m_rightHeld) {
        m_virtualMouse.SetRightButton(false);
        m_rightHeld = false;
    }
    m_accumX = 0.0;
    m_accumY = 0.0;
    m_currentNormX = 0.0;
    m_currentNormY = 0.0;
    m_virtualMouse.Close();
}

void MouseController::SetSettings(const aircraft::MouseSettings& settings) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const bool reEnabled = !m_settings.enabled && settings.enabled;
        m_settings.enabled = settings.enabled;
        m_settings.speed = std::clamp(settings.speed, aircraft::kMouseSpeedMin, aircraft::kMouseSpeedMax);
        m_settings.deadzone = std::clamp(settings.deadzone,
                                         aircraft::kMouseDeadzoneMin,
                                         aircraft::kMouseDeadzoneMax);
        m_settings.rotationDegrees = aircraft::SanitizeMouseRotationDegrees(settings.rotationDegrees);
        m_settings.invertX = settings.invertX;
        m_settings.invertY = settings.invertY;
        m_settings.invertScroll = settings.invertScroll;
        m_settings.scrollClickRightClick = settings.scrollClickRightClick;

        if (reEnabled) {
            m_openAttemptedFailed = false;
            (void)m_device.DrainScrollWheelDelta();
        }
        if (!m_settings.enabled || !m_settings.scrollClickRightClick) {
            if (m_rightHeld) {
                m_virtualMouse.SetRightButton(false);
                m_rightHeld = false;
            }
        }
        if (!m_settings.enabled) {
            if (m_leftHeld) {
                m_virtualMouse.SetLeftButton(false);
                m_leftHeld = false;
            }
            m_accumX = 0.0;
            m_accumY = 0.0;
            m_currentNormX = 0.0;
            m_currentNormY = 0.0;
            m_virtualMouse.Close();
        }
    }
    m_cv.notify_all();
}

aircraft::MouseSettings MouseController::Settings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings;
}

bool MouseController::IsEnabled() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings.enabled;
}

bool MouseController::IsScrollClickRightClickEnabled() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings.enabled && m_settings.scrollClickRightClick;
}

bool MouseController::IsAvailable() const {
    return m_virtualMouse.IsOpen();
}

std::string MouseController::StatusError() const {
    return m_virtualMouse.LastError();
}

double MouseController::ComputeAxisNormalized(uint8_t rawValue, int deadzone, bool invert) {
    const uint8_t clampedRaw = std::min(rawValue, kMouseAxisMax);
    const int clampedDz = std::clamp(deadzone, aircraft::kMouseDeadzoneMin, aircraft::kMouseDeadzoneMax);

    const double offset = static_cast<double>(clampedRaw) - kAxisCenter;
    const double dzRadius = 0.5 + static_cast<double>(clampedDz);
    const double mag = std::abs(offset);
    if (mag <= dzRadius) {
        return 0.0;
    }

    const double span = kAxisCenter - dzRadius;
    if (span <= 0.0) {
        return 0.0;
    }

    const double linear = std::clamp((mag - dzRadius) / span, 0.0, 1.0);
    const double curved = std::pow(linear, kResponseExponent);
    double signedVal = (offset < 0.0) ? -curved : curved;
    if (invert) {
        signedVal = -signedVal;
    }
    return signedVal;
}

void MouseController::ApplyAxisRotation(double& x, double& y, int rotationDegrees) {
    const double origX = x;
    const double origY = y;
    switch (aircraft::SanitizeMouseRotationDegrees(rotationDegrees)) {
    case 90:
        x = -origY;
        y = origX;
        break;
    case 180:
        x = -origX;
        y = -origY;
        break;
    case 270:
        x = origY;
        y = -origX;
        break;
    default:
        break;
    }
}

double MouseController::SpeedToPixelsPerSecond(int speed) {
    const int clamped = std::clamp(speed, aircraft::kMouseSpeedMin, aircraft::kMouseSpeedMax);
    const double t = static_cast<double>(clamped - aircraft::kMouseSpeedMin) /
                     static_cast<double>(aircraft::kMouseSpeedMax - aircraft::kMouseSpeedMin);
    return kMinPixelsPerSec + t * (kMaxPixelsPerSec - kMinPixelsPerSec);
}

double MouseController::SmoothAxisVelocity(double currentNorm, double targetNorm, double dtSeconds) {
    if (targetNorm == 0.0) {
        return 0.0;
    }
    if (currentNorm * targetNorm < 0.0) {
        currentNorm = 0.0;
    }
    if (dtSeconds <= 0.0) {
        return currentNorm;
    }
    const double alpha = 1.0 - std::exp(-dtSeconds / kVelocitySmoothingTauSeconds);
    return currentNorm + (targetNorm - currentNorm) * alpha;
}

void MouseController::Step(double dtSeconds) {
    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_settings.enabled) {
        if (m_leftHeld) {
            m_virtualMouse.SetLeftButton(false);
            m_leftHeld = false;
        }
        if (m_rightHeld) {
            m_virtualMouse.SetRightButton(false);
            m_rightHeld = false;
        }
        m_accumX = 0.0;
        m_accumY = 0.0;
        m_currentNormX = 0.0;
        m_currentNormY = 0.0;
        if (m_virtualMouse.IsOpen()) {
            m_virtualMouse.Close();
        }
        return;
    }

    if (!m_virtualMouse.IsOpen()) {
        if (m_openAttemptedFailed) {
            return;
        }
        if (!m_virtualMouse.Open()) {
            m_openAttemptedFailed = true;
            return;
        }
    }

    if (!m_device.IsConnected()) {
        if (m_leftHeld) {
            m_virtualMouse.SetLeftButton(false);
            m_leftHeld = false;
        }
        if (m_rightHeld) {
            m_virtualMouse.SetRightButton(false);
            m_rightHeld = false;
        }
        (void)m_device.DrainScrollWheelDelta();
        m_accumX = 0.0;
        m_accumY = 0.0;
        m_currentNormX = 0.0;
        m_currentNormY = 0.0;
        return;
    }

    const bool clickPressed = m_device.IsMouseClickPressed();
    if (clickPressed != m_leftHeld) {
        m_virtualMouse.SetLeftButton(clickPressed);
        m_leftHeld = clickPressed;
    }

    const bool rightPressed = m_settings.scrollClickRightClick && m_device.IsScrollPressPressed();
    if (rightPressed != m_rightHeld) {
        m_virtualMouse.SetRightButton(rightPressed);
        m_rightHeld = rightPressed;
    }

    const int rawScroll = m_device.DrainScrollWheelDelta();
    if (rawScroll != 0) {
        m_virtualMouse.ScrollWheel(m_settings.invertScroll ? -rawScroll : rawScroll);
    }

    const double clampedDt = std::clamp(dtSeconds, 0.0, kMaxStepDtSeconds);
    if (clampedDt <= 0.0) {
        return;
    }

    double targetNormX = ComputeAxisNormalized(m_device.MouseStickX(), m_settings.deadzone, false);
    double targetNormY = ComputeAxisNormalized(m_device.MouseStickY(), m_settings.deadzone, false);
    ApplyAxisRotation(targetNormX, targetNormY, m_settings.rotationDegrees);
    if (m_settings.invertX) {
        targetNormX = -targetNormX;
    }
    if (m_settings.invertY) {
        targetNormY = -targetNormY;
    }

    if (m_accumX * targetNormX < 0.0) {
        m_accumX = 0.0;
    }
    if (m_accumY * targetNormY < 0.0) {
        m_accumY = 0.0;
    }

    m_currentNormX = SmoothAxisVelocity(m_currentNormX, targetNormX, clampedDt);
    m_currentNormY = SmoothAxisVelocity(m_currentNormY, targetNormY, clampedDt);

    if (m_currentNormX == 0.0) {
        m_accumX = 0.0;
    }
    if (m_currentNormY == 0.0) {
        m_accumY = 0.0;
    }
    if (m_currentNormX == 0.0 && m_currentNormY == 0.0) {
        return;
    }

    const double pxPerSec = SpeedToPixelsPerSecond(m_settings.speed);
    m_accumX += m_currentNormX * pxPerSec * clampedDt;
    m_accumY += m_currentNormY * pxPerSec * clampedDt;

    const int dx = static_cast<int>(std::trunc(m_accumX));
    const int dy = static_cast<int>(std::trunc(m_accumY));
    m_accumX -= static_cast<double>(dx);
    m_accumY -= static_cast<double>(dy);

    if (dx != 0 || dy != 0) {
        m_virtualMouse.MoveRelative(dx, dy);
    }
}

void MouseController::WorkerLoop() {
    auto lastTick = std::chrono::steady_clock::now();

    while (true) {
        bool shouldTickFast = false;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            if (!m_running) {
                break;
            }
            shouldTickFast = m_settings.enabled && !m_openAttemptedFailed && m_device.IsConnected();
            const auto waitDuration = shouldTickFast ? kTickInterval : kIdleInterval;
            m_cv.wait_for(lock, waitDuration, [this] { return !m_running; });
            if (!m_running) {
                break;
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - lastTick).count();
        lastTick = now;

        Step(dt);
    }
}

} // namespace x52::engine
