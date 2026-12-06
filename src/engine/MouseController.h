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

#include "aircraft/AircraftConfig.h"
#include "hardware/IVirtualMouse.h"
#include "hardware/IX52Device.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace x52::engine {

/**
 * @brief Converts X52 Pro throttle ministick deflections and the adjacent
 *        Mouse Click button into OS-level pointer movement and left clicks
 *        via an IVirtualMouse backend on a dedicated background thread.
 */
class MouseController {
public:
    MouseController(IX52Device& device, IVirtualMouse& virtualMouse);
    ~MouseController();

    MouseController(const MouseController&) = delete;
    MouseController& operator=(const MouseController&) = delete;

    void Start();
    void Stop();

    void SetSettings(const aircraft::MouseSettings& settings);
    aircraft::MouseSettings Settings() const;
    bool IsEnabled() const;
    bool IsScrollClickRightClickEnabled() const;
    bool IsAvailable() const;
    std::string StatusError() const;

    /**
     * @brief Runs a single emulation tick for elapsed duration dtSeconds.
     *        Exposed publicly for deterministic unit testing.
     */
    void Step(double dtSeconds);

    /**
     * @brief Maps a raw 4-bit ministick axis value (0..15) with deadzone
     *        and non-linear response curve into [-1.0, +1.0].
     */
    static double ComputeAxisNormalized(uint8_t rawValue, int deadzone, bool invert);

    /**
     * @brief Rotates normalized screen-space pointer axes clockwise by 0, 90, 180, or 270 degrees.
     */
    static void ApplyAxisRotation(double& x, double& y, int rotationDegrees);

    /**
     * @brief Maps the 1..100 user speed setting to maximum pixels per second.
     */
    static double SpeedToPixelsPerSecond(int speed);

    /**
     * @brief Exponentially smooths normalized axis velocity toward targetNorm.
     *        Returns 0.0 immediately when targetNorm == 0.0, and zeroes currentNorm
     *        before ramping when the sign reverses.
     */
    static double SmoothAxisVelocity(double currentNorm, double targetNorm, double dtSeconds);

private:
    void WorkerLoop();

    IX52Device& m_device;
    IVirtualMouse& m_virtualMouse;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    aircraft::MouseSettings m_settings{};
    bool m_running = false;
    bool m_openAttemptedFailed = false;
    bool m_leftHeld = false;
    bool m_rightHeld = false;
    double m_accumX = 0.0;
    double m_accumY = 0.0;
    double m_currentNormX = 0.0;
    double m_currentNormY = 0.0;

    std::thread m_workerThread;
};

} // namespace x52::engine
