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
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace x52::engine {

/**
 * @brief Evaluates dataref-driven LED rules and software blinking, pushing
 *        effective LED colors and brightness to IX52Device.
 */
class LedController {
public:
    LedController(IX52Device& device, xp::IXPlaneApi& xplane);

    void SetConfig(const aircraft::AircraftConfig& config);
    void NotifyDataRefsAdded();

    void Update(float elapsedSec, int currentMode, bool force = false);

    void SetIdentifyLed(std::optional<X52LedId> led,
                        X52LedColor previewColor = X52LedColor::Off,
                        uint8_t previewBrightness = 100);
    void ClearIdentifyLed();
    std::optional<X52LedId> IdentifiedLed() const;
    void UpdateIdentify(float elapsedSec);

private:
    struct CachedDataRef {
        void* handle = nullptr;
        int types = 0;
    };

    const CachedDataRef& ResolveDataRef(const std::string& baseName, bool allowRetry);

    IX52Device& m_device;
    xp::IXPlaneApi& m_xplane;

    uint8_t m_mfdBrightness = 100;
    uint8_t m_ledBrightness = 100;
    std::array<X52LedColor, kLedCount> m_defaultLeds = aircraft::AircraftConfig::DefaultLedColors();
    std::array<std::vector<aircraft::LedRule>, kLedCount> m_rules{};
    std::unordered_map<std::string, CachedDataRef> m_dataRefCache;

    float m_evalAccumSec = 0.0f;
    float m_blinkAccumSec = 0.0f;
    float m_retryAccumSec = 0.0f;
    bool m_blinkOn = true;
    bool m_forceNextEval = true;
    bool m_retryUnresolvedNow = false;
    int m_lastMode = -1;

    std::optional<X52LedId> m_identifyLed;
    X52LedColor m_identifyFlashColor = X52LedColor::Green;
    X52LedColor m_identifyRestoreColor = X52LedColor::Green;
    uint8_t m_identifySavedBrightness = 100;
    bool m_identifyBoostedBrightness = false;
    float m_identifyAccumSec = 0.0f;
    bool m_identifyPhaseOn = true;
};

} // namespace x52::engine
