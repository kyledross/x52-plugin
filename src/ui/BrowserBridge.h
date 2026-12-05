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
#include "aircraft/ConfigRepository.h"
#include "catalog/SimulatorCatalog.h"
#include "engine/LedController.h"
#include "engine/MappingEngine.h"
#include "engine/MfdPresenter.h"
#include "engine/MouseController.h"
#include "hardware/IX52Device.h"
#include "xplane/IXPlaneApi.h"

#include <string>
#include <string_view>
#include <unordered_map>

namespace x52::ui {

/**
 * @brief Pure JSON RPC bridge connecting the CEF browser frontend to the
 *        plugin's repository, catalog, mapping engine, and MFD/LED presenter.
 */
class BrowserBridge {
public:
    BrowserBridge(IX52Device& device,
                  aircraft::ConfigRepository& repository,
                  engine::MappingEngine& engine,
                  engine::MfdPresenter& presenter,
                  engine::LedController& ledController,
                  catalog::SimulatorCatalog& catalog,
                  xp::IXPlaneApi& xplane,
                  aircraft::GlobalSettings& globalSettings,
                  engine::MouseController* mouseController = nullptr);

    std::string HandleGetInitialState() const;
    std::string HandleSearchCommands(std::string_view jsonStr) const;
    std::string HandleSearchDataRefs(std::string_view jsonStr) const;
    std::string HandleReadDataRefs(std::string_view jsonStr) const;
    std::string HandleIdentifyLed(std::string_view jsonStr);
    std::string HandlePreviewHardware(std::string_view jsonStr);
    std::string HandleCopyFromAircraft(std::string_view jsonStr) const;
    std::string HandleSaveConfig(std::string_view jsonStr);
    std::string HandleDiscardConfig();
    std::string HandleGetLegalText() const;

    void RestoreSavedHardware();

    std::string BuildStatusEventJson() const;
    std::string BuildInitialStateEventJson() const;
    std::string BuildAircraftChangedEventJson() const;
    std::string BuildWindowVisibilityEventJson(bool visible) const;

    static std::string PathToFileUrl(std::string_view path);
    static bool IsAllowedExternalUrl(std::string_view url);

private:
    struct CachedDataRef {
        void* handle = nullptr;
        int types = 0;
    };

    nlohmann::json BuildInitialStatePayloadJson() const;
    nlohmann::json BuildSavedAircraftJson() const;
    nlohmann::json BuildMouseStatusJson() const;
    static nlohmann::json BuildButtonMetadataJson();
    static nlohmann::json BuildLedMetadataJson();

    IX52Device& m_device;
    aircraft::ConfigRepository& m_repository;
    engine::MappingEngine& m_engine;
    engine::MfdPresenter& m_presenter;
    engine::LedController& m_ledController;
    catalog::SimulatorCatalog& m_catalog;
    xp::IXPlaneApi& m_xplane;
    aircraft::GlobalSettings& m_globalSettings;
    engine::MouseController* m_mouseController = nullptr;
    mutable std::unordered_map<std::string, CachedDataRef> m_readDataRefCache;
};

} // namespace x52::ui
