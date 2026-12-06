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
#include "engine/ButtonInfoController.h"
#include "hardware/IX52Device.h"
#include "xplane/IXPlaneApi.h"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace x52::engine {

/**
 * @brief Outcome of handling a single controller button event.
 */
struct ButtonActionResult {
    bool matched = false;
    bool buttonInfoStateChanged = false;
    std::string mfdDescription;
};

/**
 * @brief Evaluates controller button events against the active aircraft mapping
 *        matrix and dispatches X-Plane commands or dataref updates.
 */
class MappingEngine {
public:
    explicit MappingEngine(xp::IXPlaneApi& xplane);

    void SetAircraftConfig(aircraft::AircraftConfig config, bool resetModeState = true);
    const aircraft::AircraftConfig& ActiveAircraftConfig() const { return m_config; }
    void NotifyDataRefsAdded();

    void SetGlobalSettings(const aircraft::GlobalSettings& settings);
    void SetUiSuppressed(bool suppressed);
    void SyncMode(int mode);

    bool IsUiSuppressed() const { return m_uiSuppressed; }
    bool IsButtonInfoEngaged() const { return m_buttonInfo.IsEngaged(); }

    ButtonActionResult HandleButtonEvent(const X52ButtonEvent& event);
    void ReleaseAllHeldCommands();

private:
    struct CachedDataRef {
        void* handle = nullptr;
        int types = 0;
        bool writable = false;
    };

    void* ResolveCommand(const std::string& path);
    const CachedDataRef& ResolveDataRef(const std::string& baseName);

    bool ExecuteCommandOnceByPath(std::string_view path);
    bool ExecuteMapping(const aircraft::ButtonMapping& mapping);
    bool ExecuteSetDataRef(const aircraft::ButtonMapping& mapping);
    bool ExecuteAdjustDataRef(const aircraft::ButtonMapping& mapping, bool wrap);

    xp::IXPlaneApi& m_xplane;
    aircraft::AircraftConfig m_config;
    ButtonInfoController m_buttonInfo;
    bool m_uiSuppressed = false;
    bool m_mouseEmulationEnabled = true;
    bool m_scrollClickRightClick = true;
    std::optional<int> m_activeMode;
    std::unordered_map<int, void*> m_activeHoldCommands;
    std::unordered_map<std::string, void*> m_commandCache;
    std::unordered_map<std::string, CachedDataRef> m_dataRefCache;
};

} // namespace x52::engine
