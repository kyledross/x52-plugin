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

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace x52::catalog {

/**
 * @brief Entry in the X-Plane Commands or DataRefs catalog.
 */
struct CatalogEntry {
    std::string path;
    std::string type;
    std::string description;
    bool writable = false;
};

/**
 * @brief Indexes Commands.txt, DataRefs.txt, live runtime XPLM400 datarefs,
 *        and live commands from X-Plane's Local Web API for fast autocomplete
 *        search in the configuration UI.
 */
class SimulatorCatalog {
public:
    bool LoadCommandsFile(const std::filesystem::path& path);
    bool LoadDataRefsFile(const std::filesystem::path& path);
    std::size_t MergeLiveCommands(const std::vector<CatalogEntry>& liveEntries);
    void MergeLiveDataRefs(const std::vector<CatalogEntry>& liveEntries);

    std::vector<CatalogEntry> SearchCommands(std::string_view query,
                                             std::size_t limit = 50) const;

    std::vector<CatalogEntry> SearchDataRefs(std::string_view query,
                                             std::size_t limit = 50,
                                             bool writableOnly = true) const;

    std::size_t CommandCount() const { return m_commands.size(); }
    std::size_t DataRefCount() const { return m_dataRefs.size(); }

private:
    void RebuildCommandIndex();

    std::vector<CatalogEntry> m_commands;
    std::unordered_map<std::string, std::size_t> m_commandIndex;
    std::vector<CatalogEntry> m_dataRefs;
    std::unordered_map<std::string, std::size_t> m_dataRefIndex;
};

} // namespace x52::catalog
