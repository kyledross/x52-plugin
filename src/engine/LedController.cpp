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

#include "engine/LedController.h"

#include "engine/DataRefUtils.h"

#include <algorithm>
#include <cmath>

namespace x52::engine {

namespace {

constexpr float kEvalIntervalSec = 0.05f;
constexpr float kBlinkHalfPeriodSec = 0.25f;
constexpr float kIdentifyHalfPeriodSec = 0.09f;
constexpr float kResolveRetryIntervalSec = 2.0f;
constexpr double kFloatEpsilon = 1e-5;
constexpr uint8_t kIdentifyBoostBrightness = 100;

X52LedColor SanitizeLedColorForId(X52LedId led, X52LedColor color) {
    if (IsSingleColorLed(led)) {
        return (color == X52LedColor::Off) ? X52LedColor::Off : X52LedColor::On;
    }
    if (color == X52LedColor::On) {
        return X52LedColor::Green;
    }
    return color;
}

bool MatchesCondition(double actual, aircraft::LedCompareOp op, double target) {
    switch (op) {
    case aircraft::LedCompareOp::Eq: return std::fabs(actual - target) <= kFloatEpsilon;
    case aircraft::LedCompareOp::Ne: return std::fabs(actual - target) > kFloatEpsilon;
    case aircraft::LedCompareOp::Gt: return actual > target + kFloatEpsilon;
    case aircraft::LedCompareOp::Ge: return actual >= target - kFloatEpsilon;
    case aircraft::LedCompareOp::Lt: return actual < target - kFloatEpsilon;
    case aircraft::LedCompareOp::Le: return actual <= target + kFloatEpsilon;
    }
    return false;
}

} // namespace

LedController::LedController(IX52Device& device, xp::IXPlaneApi& xplane)
    : m_device(device),
      m_xplane(xplane) {}

void LedController::SetConfig(const aircraft::AircraftConfig& config) {
    m_mfdBrightness = config.mfdBrightness;
    m_ledBrightness = config.ledBrightness;
    m_ledModes = config.ledModes;
    m_dataRefCache.clear();
    m_retryAccumSec = 0.0f;
    m_evalAccumSec = 0.0f;
    m_forceNextEval = true;
    m_retryUnresolvedNow = false;
    m_identifyLed.reset();
    m_identifyBoostedBrightness = false;
    m_identifyAccumSec = 0.0f;
    m_identifyPhaseOn = true;
}

void LedController::NotifyDataRefsAdded() {
    m_retryUnresolvedNow = true;
    m_forceNextEval = true;
}

const LedController::CachedDataRef& LedController::ResolveDataRef(const std::string& baseName,
                                                                  bool allowRetry) {
    auto it = m_dataRefCache.find(baseName);
    if (it != m_dataRefCache.end()) {
        if (it->second.handle == nullptr && allowRetry) {
            void* handle = m_xplane.FindDataRef(baseName);
            if (handle) {
                it->second.handle = handle;
                it->second.types = m_xplane.GetDataRefTypes(handle);
            }
        }
        return it->second;
    }

    CachedDataRef entry{};
    entry.handle = m_xplane.FindDataRef(baseName);
    if (entry.handle) {
        entry.types = m_xplane.GetDataRefTypes(entry.handle);
    }
    auto [insertedIt, _] = m_dataRefCache.emplace(baseName, entry);
    return insertedIt->second;
}

void LedController::Update(float elapsedSec, int currentMode, bool force) {
    const float dt = std::max(0.0f, elapsedSec);

    m_blinkAccumSec += dt;
    bool blinkPhaseChanged = false;
    while (m_blinkAccumSec >= kBlinkHalfPeriodSec) {
        m_blinkAccumSec -= kBlinkHalfPeriodSec;
        m_blinkOn = !m_blinkOn;
        blinkPhaseChanged = true;
    }

    m_evalAccumSec += dt;
    m_retryAccumSec += dt;

    bool allowRetry = m_retryUnresolvedNow;
    if (m_retryAccumSec >= kResolveRetryIntervalSec) {
        m_retryAccumSec = 0.0f;
        allowRetry = true;
    }

    const int sanitizedMode = std::clamp(currentMode, 1, kModeCount);
    const bool modeChanged = (sanitizedMode != m_lastMode);
    const bool shouldEval = force || m_forceNextEval || modeChanged || blinkPhaseChanged ||
                            (m_evalAccumSec >= kEvalIntervalSec);

    if (!shouldEval) {
        return;
    }

    m_evalAccumSec = 0.0f;
    m_forceNextEval = false;
    m_retryUnresolvedNow = false;
    m_lastMode = sanitizedMode;

    if (force) {
        m_device.SetMfdBrightness(m_mfdBrightness);
        m_device.SetLedBrightness(m_ledBrightness);
    }

    const auto& modeCfg = m_ledModes[aircraft::AircraftConfig::ModeIndex(sanitizedMode)];
    for (std::size_t i = 0; i < kLedCount; ++i) {
        X52LedColor resolved = modeCfg.states[i];
        bool shouldBlink = modeCfg.stateBlinks[i] && (resolved != X52LedColor::Off);

        for (const auto& rule : modeCfg.rules[i]) {
            if (rule.dataref.empty()) {
                continue;
            }

            const ParsedDataRef parsed = ParseDataRef(rule.dataref);
            const CachedDataRef& cached = ResolveDataRef(parsed.name, allowRetry);
            if (!cached.handle) {
                continue;
            }

            const auto readRes = ReadNumericDataRef(m_xplane, cached.handle, cached.types, parsed.index);
            if (!readRes.has_value()) {
                continue;
            }

            if (MatchesCondition(readRes->value, rule.op, rule.value)) {
                resolved = rule.color;
                shouldBlink = rule.blink && (resolved != X52LedColor::Off);
                break;
            }
        }

        const X52LedColor outputColor = (shouldBlink && !m_blinkOn) ? X52LedColor::Off : resolved;
        m_device.SetLedColor(static_cast<X52LedId>(i), outputColor);
    }
}

void LedController::SetIdentifyLed(std::optional<X52LedId> led,
                                   X52LedColor previewColor,
                                   uint8_t previewBrightness) {
    if (m_identifyLed.has_value() && (!led.has_value() || *m_identifyLed != *led)) {
        m_device.SetLedColor(*m_identifyLed, m_identifyRestoreColor);
    }

    if (!led.has_value()) {
        if (m_identifyBoostedBrightness) {
            m_device.SetLedBrightness(m_identifySavedBrightness);
            m_identifyBoostedBrightness = false;
        }
        m_identifyLed.reset();
        m_identifyAccumSec = 0.0f;
        m_identifyPhaseOn = true;
        return;
    }

    const bool sameLed = m_identifyLed.has_value() && *m_identifyLed == *led;
    const X52LedColor restoreColor = SanitizeLedColorForId(*led, previewColor);
    X52LedColor flashColor = restoreColor;
    if (flashColor == X52LedColor::Off) {
        flashColor = IsSingleColorLed(*led) ? X52LedColor::On : X52LedColor::Green;
    }

    if (previewBrightness == 0) {
        m_identifySavedBrightness = 0;
        m_identifyBoostedBrightness = true;
        m_device.SetLedBrightness(kIdentifyBoostBrightness);
    } else if (m_identifyBoostedBrightness) {
        m_identifyBoostedBrightness = false;
        m_device.SetLedBrightness(previewBrightness);
    }

    if (!sameLed) {
        m_identifyAccumSec = 0.0f;
        m_identifyPhaseOn = true;
    }

    m_identifyLed = *led;
    m_identifyFlashColor = flashColor;
    m_identifyRestoreColor = restoreColor;

    m_device.SetLedColor(*m_identifyLed, m_identifyPhaseOn ? m_identifyFlashColor : X52LedColor::Off);
}

void LedController::ClearIdentifyLed() {
    SetIdentifyLed(std::nullopt);
}

std::optional<X52LedId> LedController::IdentifiedLed() const {
    return m_identifyLed;
}

void LedController::UpdateIdentify(float elapsedSec) {
    if (!m_identifyLed.has_value()) {
        return;
    }

    const float dt = std::max(0.0f, elapsedSec);
    m_identifyAccumSec += dt;

    bool changed = false;
    while (m_identifyAccumSec >= kIdentifyHalfPeriodSec) {
        m_identifyAccumSec -= kIdentifyHalfPeriodSec;
        m_identifyPhaseOn = !m_identifyPhaseOn;
        changed = true;
    }

    if (changed) {
        m_device.SetLedColor(*m_identifyLed, m_identifyPhaseOn ? m_identifyFlashColor : X52LedColor::Off);
    }
}

} // namespace x52::engine
