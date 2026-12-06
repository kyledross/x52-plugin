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

#include "engine/MappingEngine.h"

#include "engine/DataRefUtils.h"
#include "hardware/X52Protocol.h"

#include <algorithm>
#include <cmath>

namespace x52::engine {

namespace {

bool HasType(int types, xp::DataRefType flag) {
    return (types & static_cast<int>(flag)) != 0;
}

std::string DisplayLabelForMapping(const aircraft::ButtonMapping& m) {
    if (!m.description.empty()) {
        return m.description;
    }
    return m.target;
}

double ApplyBounds(double val,
                   const std::optional<double>& minVal,
                   const std::optional<double>& maxVal,
                   bool wrap) {
    if (wrap && minVal.has_value() && maxVal.has_value() && *minVal < *maxVal) {
        constexpr double kEps = 1e-6;
        if (val > *maxVal + kEps) {
            return *minVal;
        }
        if (val < *minVal - kEps) {
            return *maxVal;
        }
        return std::clamp(val, *minVal, *maxVal);
    }

    if (minVal.has_value() && val < *minVal) {
        val = *minVal;
    }
    if (maxVal.has_value() && val > *maxVal) {
        val = *maxVal;
    }
    return val;
}

} // namespace

MappingEngine::MappingEngine(xp::IXPlaneApi& xplane)
    : m_xplane(xplane) {}

void MappingEngine::SetAircraftConfig(aircraft::AircraftConfig config, bool resetModeState) {
    ReleaseAllHeldCommands();
    m_commandCache.clear();
    m_dataRefCache.clear();
    m_config = std::move(config);
    if (resetModeState) {
        m_activeMode.reset();
    }
}

void MappingEngine::NotifyDataRefsAdded() {
    for (auto it = m_commandCache.begin(); it != m_commandCache.end();) {
        if (it->second == nullptr) {
            it = m_commandCache.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = m_dataRefCache.begin(); it != m_dataRefCache.end();) {
        if (it->second.handle == nullptr) {
            it = m_dataRefCache.erase(it);
        } else {
            ++it;
        }
    }
}

void* MappingEngine::ResolveCommand(const std::string& path) {
    const auto it = m_commandCache.find(path);
    if (it != m_commandCache.end() && it->second != nullptr) {
        return it->second;
    }
    void* handle = m_xplane.FindCommand(path);
    if (handle != nullptr) {
        m_commandCache[path] = handle;
    }
    return handle;
}

const MappingEngine::CachedDataRef& MappingEngine::ResolveDataRef(const std::string& baseName) {
    auto it = m_dataRefCache.find(baseName);
    if (it != m_dataRefCache.end() && it->second.handle != nullptr) {
        return it->second;
    }

    CachedDataRef entry{};
    entry.handle = m_xplane.FindDataRef(baseName);
    if (entry.handle != nullptr) {
        entry.writable = m_xplane.CanWriteDataRef(entry.handle);
        entry.types = m_xplane.GetDataRefTypes(entry.handle);
    }

    if (it != m_dataRefCache.end()) {
        it->second = entry;
        return it->second;
    }
    auto [insertedIt, _] = m_dataRefCache.emplace(baseName, entry);
    return insertedIt->second;
}

void MappingEngine::SetGlobalSettings(const aircraft::GlobalSettings& settings) {
    const bool wasEngaged = m_buttonInfo.IsEngaged();
    m_buttonInfo.Configure(settings.buttonInfoEnabled, settings.buttonInfoLatched);
    m_mouseEmulationEnabled = settings.mouse.enabled;
    m_scrollClickRightClick = settings.mouse.scrollClickRightClick;
    if (!wasEngaged && m_buttonInfo.IsEngaged()) {
        ReleaseAllHeldCommands();
    } else if (m_mouseEmulationEnabled) {
        auto releaseButton = [this](X52Button btn) {
            const auto it = m_activeHoldCommands.find(static_cast<int>(btn));
            if (it != m_activeHoldCommands.end()) {
                if (it->second) {
                    m_xplane.CommandEnd(it->second);
                }
                m_activeHoldCommands.erase(it);
            }
        };
        releaseButton(X52Button::MouseClick);
        releaseButton(X52Button::ScrollDn);
        releaseButton(X52Button::ScrollUp);
        if (m_scrollClickRightClick) {
            releaseButton(X52Button::ScrollPress);
        }
    }
}

void MappingEngine::SetUiSuppressed(bool suppressed) {
    if (m_uiSuppressed == suppressed) {
        return;
    }
    m_uiSuppressed = suppressed;
    if (m_uiSuppressed) {
        ReleaseAllHeldCommands();
    }
}

void MappingEngine::SyncMode(int mode) {
    const int clampedMode = std::clamp(mode, 1, kModeCount);
    if (m_activeMode.has_value() && *m_activeMode == clampedMode) {
        return;
    }

    const std::optional<int> previousMode = m_activeMode;
    m_activeMode = clampedMode;

    if (m_uiSuppressed || m_buttonInfo.IsEngaged()) {
        return;
    }

    if (previousMode.has_value()) {
        ExecuteCommandOnceByPath(m_config.ModeAction(*previousMode).leaveCommand);
    }
    ExecuteCommandOnceByPath(m_config.ModeAction(clampedMode).enterCommand);
}

bool MappingEngine::ExecuteCommandOnceByPath(std::string_view path) {
    auto isSpace = [](unsigned char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!path.empty() && isSpace(static_cast<unsigned char>(path.front()))) {
        path.remove_prefix(1);
    }
    while (!path.empty() && isSpace(static_cast<unsigned char>(path.back()))) {
        path.remove_suffix(1);
    }
    if (path.empty()) {
        return false;
    }

    const std::string trimmed(path);
    void* cmdRef = ResolveCommand(trimmed);
    if (!cmdRef) {
        m_xplane.LogError("Command not found: " + trimmed);
        return false;
    }
    m_xplane.CommandOnce(cmdRef);
    return true;
}

void MappingEngine::ReleaseAllHeldCommands() {
    for (const auto& [buttonId, cmdRef] : m_activeHoldCommands) {
        (void)buttonId;
        if (cmdRef) {
            m_xplane.CommandEnd(cmdRef);
        }
    }
    m_activeHoldCommands.clear();
}

ButtonActionResult MappingEngine::HandleButtonEvent(const X52ButtonEvent& event) {
    ButtonActionResult result{};

    if (m_uiSuppressed) {
        return result;
    }

    if (event.button == static_cast<int>(X52Button::ButtonInfo)) {
        result.buttonInfoStateChanged = m_buttonInfo.HandleButtonInfoEvent(event.pressed);
        if (m_buttonInfo.IsEngaged()) {
            ReleaseAllHeldCommands();
        }
        return result;
    }

    if (IsModifierButton(event.button) || IsFirmwareReservedButton(event.button)) {
        return result;
    }

    if (m_mouseEmulationEnabled &&
        (event.button == static_cast<int>(X52Button::MouseClick) ||
         event.button == static_cast<int>(X52Button::ScrollDn) ||
         event.button == static_cast<int>(X52Button::ScrollUp) ||
         (m_scrollClickRightClick && event.button == static_cast<int>(X52Button::ScrollPress)))) {
        return result;
    }

    if (!event.pressed) {
        const auto it = m_activeHoldCommands.find(event.button);
        if (it != m_activeHoldCommands.end()) {
            if (it->second) {
                m_xplane.CommandEnd(it->second);
            }
            m_activeHoldCommands.erase(it);
        }
        return result;
    }

    const aircraft::ButtonMapping* mapping =
        m_config.FindMapping(event.button, event.mode, event.shifted);

    if (m_buttonInfo.IsEngaged()) {
        if (mapping) {
            result.matched = true;
            result.mfdDescription = DisplayLabelForMapping(*mapping);
        } else {
            result.mfdDescription = "Unmapped";
        }
        return result;
    }

    if (!mapping) {
        result.mfdDescription = "Unmapped";
        return result;
    }

    result.matched = true;
    result.mfdDescription = DisplayLabelForMapping(*mapping);
    ExecuteMapping(*mapping);
    return result;
}

bool MappingEngine::ExecuteMapping(const aircraft::ButtonMapping& mapping) {
    if (mapping.target.empty()) {
        return false;
    }

    switch (mapping.type) {
    case aircraft::MappingBehavior::CommandOnce: {
        void* cmdRef = ResolveCommand(mapping.target);
        if (!cmdRef) {
            m_xplane.LogError("Command not found: " + mapping.target);
            return false;
        }
        m_xplane.CommandOnce(cmdRef);
        return true;
    }

    case aircraft::MappingBehavior::CommandHold: {
        void* cmdRef = ResolveCommand(mapping.target);
        if (!cmdRef) {
            m_xplane.LogError("Command not found: " + mapping.target);
            return false;
        }
        if (const auto existing = m_activeHoldCommands.find(mapping.button);
            existing != m_activeHoldCommands.end() && existing->second) {
            m_xplane.CommandEnd(existing->second);
        }
        m_xplane.CommandBegin(cmdRef);
        m_activeHoldCommands[mapping.button] = cmdRef;
        return true;
    }

    case aircraft::MappingBehavior::SetDataRef:
        return ExecuteSetDataRef(mapping);

    case aircraft::MappingBehavior::AdjustDataRef:
        return ExecuteAdjustDataRef(mapping, false);

    case aircraft::MappingBehavior::AdjustDataRefWrap:
        return ExecuteAdjustDataRef(mapping, true);
    }

    return false;
}

bool MappingEngine::ExecuteSetDataRef(const aircraft::ButtonMapping& mapping) {
    if (!mapping.value.has_value()) {
        m_xplane.LogError("Missing value for set_dataref: " + mapping.target);
        return false;
    }

    const ParsedDataRef parsed = ParseDataRef(mapping.target);
    const CachedDataRef& cached = ResolveDataRef(parsed.name);
    if (!cached.handle) {
        m_xplane.LogError("DataRef not found: " + parsed.name);
        return false;
    }
    if (!cached.writable) {
        m_xplane.LogError("DataRef is read-only: " + parsed.name);
        return false;
    }

    void* drRef = cached.handle;
    const int types = cached.types;
    const double val = *mapping.value;

    if (parsed.index >= 0) {
        if (HasType(types, xp::DataRefType::FloatArray)) {
            m_xplane.SetDatafArray(drRef, static_cast<float>(val), parsed.index);
            return true;
        }
        if (HasType(types, xp::DataRefType::IntArray)) {
            m_xplane.SetDataiArray(drRef, static_cast<int>(std::lround(val)), parsed.index);
            return true;
        }
        m_xplane.LogError("DataRef is not an array type: " + mapping.target);
        return false;
    }

    if (HasType(types, xp::DataRefType::Double)) {
        m_xplane.SetDatad(drRef, val);
        return true;
    }
    if (HasType(types, xp::DataRefType::Float)) {
        m_xplane.SetDataf(drRef, static_cast<float>(val));
        return true;
    }
    if (HasType(types, xp::DataRefType::Int)) {
        m_xplane.SetDatai(drRef, static_cast<int>(std::lround(val)));
        return true;
    }

    m_xplane.LogError("Unsupported scalar DataRef type for: " + mapping.target);
    return false;
}

bool MappingEngine::ExecuteAdjustDataRef(const aircraft::ButtonMapping& mapping, bool wrap) {
    if (!mapping.value.has_value()) {
        m_xplane.LogError("Missing delta value for adjust_dataref: " + mapping.target);
        return false;
    }

    const ParsedDataRef parsed = ParseDataRef(mapping.target);
    const CachedDataRef& cached = ResolveDataRef(parsed.name);
    if (!cached.handle) {
        m_xplane.LogError("DataRef not found: " + parsed.name);
        return false;
    }
    if (!cached.writable) {
        m_xplane.LogError("DataRef is read-only: " + parsed.name);
        return false;
    }

    void* drRef = cached.handle;
    const int types = cached.types;
    const double delta = *mapping.value;

    if (parsed.index >= 0) {
        if (HasType(types, xp::DataRefType::FloatArray)) {
            const double next = ApplyBounds(
                static_cast<double>(m_xplane.GetDatafArray(drRef, parsed.index)) + delta,
                mapping.min,
                mapping.max,
                wrap);
            m_xplane.SetDatafArray(drRef, static_cast<float>(next), parsed.index);
            return true;
        }
        if (HasType(types, xp::DataRefType::IntArray)) {
            const double next = ApplyBounds(
                static_cast<double>(m_xplane.GetDataiArray(drRef, parsed.index)) + delta,
                mapping.min,
                mapping.max,
                wrap);
            m_xplane.SetDataiArray(drRef, static_cast<int>(std::lround(next)), parsed.index);
            return true;
        }
        m_xplane.LogError("DataRef is not an array type: " + mapping.target);
        return false;
    }

    if (HasType(types, xp::DataRefType::Double)) {
        const double next = ApplyBounds(m_xplane.GetDatad(drRef) + delta, mapping.min, mapping.max, wrap);
        m_xplane.SetDatad(drRef, next);
        return true;
    }
    if (HasType(types, xp::DataRefType::Float)) {
        const double next = ApplyBounds(
            static_cast<double>(m_xplane.GetDataf(drRef)) + delta,
            mapping.min,
            mapping.max,
            wrap);
        m_xplane.SetDataf(drRef, static_cast<float>(next));
        return true;
    }
    if (HasType(types, xp::DataRefType::Int)) {
        const double next = ApplyBounds(
            static_cast<double>(m_xplane.GetDatai(drRef)) + delta,
            mapping.min,
            mapping.max,
            wrap);
        m_xplane.SetDatai(drRef, static_cast<int>(std::lround(next)));
        return true;
    }

    m_xplane.LogError("Unsupported scalar DataRef type for: " + mapping.target);
    return false;
}

} // namespace x52::engine
