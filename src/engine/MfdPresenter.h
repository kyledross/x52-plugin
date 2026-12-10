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
#include "hardware/IX52Device.h"
#include "xplane/IXPlaneApi.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>

namespace x52::engine {

/**
 * @brief Formats and pushes MFD text, LED states/brightness, Shift/Blink flags,
 *        and Clock/Date updates to IX52Device.
 */
class MfdPresenter {
public:
    explicit MfdPresenter(IX52Device& device);

    void ApplyAircraftLighting(const aircraft::AircraftConfig& config, int mode = 1);
    void ApplyShutdownState();

    void SetLine(uint8_t lineIndex, std::string_view text);
    void Update(float elapsedSec);

    void UpdateDisplay(bool shifted,
                       bool buttonInfoActive,
                       bool aircraftActive,
                       std::string_view modeDescription = {});

    void ShowAction(std::string_view description,
                    std::optional<int> heldButton = std::nullopt);
    void ShowIfr1Message(std::string_view message);
    void NotifyButtonReleased(int buttonId);
    void ReleaseHeldButton();
    void ClearAction();

    void SyncClockAndDate(const aircraft::GlobalSettings& settings,
                          xp::IXPlaneApi& xplane,
                          std::time_t nowUtc,
                          bool force = false);

private:
    struct LineScrollState {
        std::string fullText;
        std::size_t offset = 0;
        double cycleElapsedSec = 0.0;
    };

    struct ActiveActionState {
        std::string text;
        std::optional<int> heldButton;
        double elapsedSec = 0.0;
        double minDisplaySec = 0.0;
        bool active = false;
    };

    static std::string SanitizeFullLine(std::string_view text);
    static std::string CenterLine(std::string_view text);
    static std::string VisibleWindow(const LineScrollState& line);

    IX52Device& m_device;
    std::array<LineScrollState, kMfdLines> m_lines{};
    bool m_aircraftActive = false;
    bool m_buttonInfoActive = false;
    ActiveActionState m_action{};
    std::string m_ifr1Message;
    void* m_zuluSecRef = nullptr;
    void* m_localSecRef = nullptr;
    void* m_dateDaysRef = nullptr;
    bool m_hasLastClock = false;
    X52ClockConfig m_lastClock{};
    X52DateConfig m_lastDate{};
};

} // namespace x52::engine
