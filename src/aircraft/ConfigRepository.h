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
#include "xplane/IXPlaneApi.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace x52::aircraft {

/**
 * @brief Lightweight metadata for listing saved aircraft mapping files.
 */
struct AircraftSummary {
    std::string aircraftRelativePath;
    std::string aircraftName;
    std::string filename;
};

/**
 * @brief Persists per-aircraft mapping JSON files under <pluginRoot>/mappings/
 *        and global preferences in <pluginRoot>/settings.json.
 */
class ConfigRepository {
public:
    explicit ConfigRepository(std::filesystem::path pluginRoot,
                              xp::IXPlaneApi* logger = nullptr);

    const std::filesystem::path& PluginRoot() const { return m_pluginRoot; }
    const std::filesystem::path& MappingsDir() const { return m_mappingsDir; }
    const std::filesystem::path& SettingsPath() const { return m_settingsPath; }

    /**
     * @brief Loads an existing mapping file matching relativePath, or creates
     *        and persists a blank stubbed AircraftConfig if none exists.
     */
    AircraftConfig LoadOrCreateAircraft(const std::string& relativePath,
                                        const std::string& uiName);

    /**
     * @brief Saves an AircraftConfig atomically to mappings/.
     */
    bool SaveAircraft(const AircraftConfig& config);

    /**
     * @brief Lists all saved aircraft mapping files sorted by display name.
     */
    std::vector<AircraftSummary> ListSavedAircraft() const;

    /**
     * @brief Copies button mappings (and optionally MFD/LED lighting) from an
     *        existing saved aircraft into dest without altering dest's identity.
     */
    bool CopyMappingsFrom(const std::string& sourceRelativePath,
                          AircraftConfig& dest,
                          bool includeLighting = false) const;

    GlobalSettings LoadGlobalSettings();
    bool SaveGlobalSettings(const GlobalSettings& settings);

private:
    std::optional<std::filesystem::path> FindFileForAircraft(const std::string& relativePath) const;
    std::filesystem::path AllocateFilenameForAircraft(const std::string& relativePath,
                                                      const std::string& uiName) const;
    static bool WriteJsonAtomic(const std::filesystem::path& targetPath,
                                const nlohmann::json& payload,
                                xp::IXPlaneApi* logger = nullptr);
    static std::optional<nlohmann::json> ReadJsonFile(const std::filesystem::path& filePath,
                                                      xp::IXPlaneApi* logger = nullptr);

    std::filesystem::path m_pluginRoot;
    std::filesystem::path m_mappingsDir;
    std::filesystem::path m_settingsPath;
    xp::IXPlaneApi* m_logger = nullptr;
};

} // namespace x52::aircraft
