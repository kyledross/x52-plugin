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

#include "aircraft/ConfigRepository.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace x52::aircraft {

namespace {

uint32_t Fnv1a32(std::string_view input) {
    uint32_t hash = 2166136261u;
    for (unsigned char ch : input) {
        hash ^= ch;
        hash *= 16777619u;
    }
    return hash;
}

std::string HexHash8(std::string_view input) {
    std::ostringstream oss;
    oss << std::hex << std::nouppercase << std::setw(8) << std::setfill('0') << Fnv1a32(input);
    return oss.str();
}

std::string SanitizeStem(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool lastUnderscore = false;
    for (unsigned char ch : raw) {
        if (std::isalnum(ch) || ch == '-' || ch == '_') {
            out.push_back(static_cast<char>(ch));
            lastUnderscore = false;
        } else if (!lastUnderscore) {
            out.push_back('_');
            lastUnderscore = true;
        }
    }
    while (!out.empty() && out.front() == '_') {
        out.erase(out.begin());
    }
    while (!out.empty() && out.back() == '_') {
        out.pop_back();
    }
    if (out.empty()) {
        out = "aircraft";
    }
    if (out.size() > 64) {
        out.resize(64);
    }
    return out;
}

} // namespace

ConfigRepository::ConfigRepository(std::filesystem::path pluginRoot,
                                   xp::IXPlaneApi* logger)
    : m_pluginRoot(std::move(pluginRoot)),
      m_mappingsDir(m_pluginRoot / "mappings"),
      m_settingsPath(m_pluginRoot / "settings.json"),
      m_logger(logger) {}

AircraftConfig ConfigRepository::LoadOrCreateAircraft(const std::string& relativePath,
                                                      const std::string& uiName) {
    std::error_code ec;
    std::filesystem::create_directories(m_mappingsDir, ec);

    if (const auto existing = FindFileForAircraft(relativePath)) {
        if (const auto jsonOpt = ReadJsonFile(*existing, m_logger)) {
            AircraftConfig cfg = AircraftConfig::FromJson(*jsonOpt);
            if (!uiName.empty() && cfg.aircraftName != uiName) {
                cfg.aircraftName = uiName;
                SaveAircraft(cfg);
            }
            return cfg;
        }
    }

    AircraftConfig stub;
    stub.aircraftRelativePath = relativePath;
    stub.aircraftName = uiName.empty()
        ? std::filesystem::path(relativePath).stem().string()
        : uiName;

    // Avoid creating a duplicate hashed stub if the primary candidate file already
    // exists on disk with a JSON syntax error that the user may want to repair.
    const std::string base = stub.aircraftName.empty()
        ? SanitizeStem(std::filesystem::path(relativePath).stem().string())
        : SanitizeStem(stub.aircraftName);
    const std::filesystem::path primaryCandidate = m_mappingsDir / (base + ".json");
    if (std::filesystem::exists(primaryCandidate, ec) && !ReadJsonFile(primaryCandidate, nullptr)) {
        if (m_logger) {
            m_logger->LogError("Skipping stub creation because existing mapping file has invalid JSON: " +
                               primaryCandidate.string());
        }
        return stub;
    }

    SaveAircraft(stub);
    return stub;
}

bool ConfigRepository::SaveAircraft(const AircraftConfig& config) {
    if (config.aircraftRelativePath.empty()) {
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(m_mappingsDir, ec);

    std::filesystem::path targetPath;
    if (const auto existing = FindFileForAircraft(config.aircraftRelativePath)) {
        targetPath = *existing;
    } else {
        targetPath = AllocateFilenameForAircraft(config.aircraftRelativePath, config.aircraftName);
    }

    return WriteJsonAtomic(targetPath, config.ToJson(), m_logger);
}

std::vector<AircraftSummary> ConfigRepository::ListSavedAircraft() const {
    std::vector<AircraftSummary> list;
    std::error_code ec;
    if (!std::filesystem::exists(m_mappingsDir, ec)) {
        return list;
    }

    for (const auto& entry : std::filesystem::directory_iterator(m_mappingsDir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        const auto jsonOpt = ReadJsonFile(entry.path(), m_logger);
        if (!jsonOpt) {
            continue;
        }
        const std::string relPath = jsonOpt->value("aircraft_relative_path", std::string{});
        if (relPath.empty()) {
            continue;
        }
        std::string name = jsonOpt->value("aircraft_name", std::string{});
        if (name.empty()) {
            name = std::filesystem::path(relPath).stem().string();
        }
        list.push_back(AircraftSummary{
            .aircraftRelativePath = relPath,
            .aircraftName = std::move(name),
            .filename = entry.path().filename().string(),
        });
    }

    std::sort(list.begin(), list.end(), [](const AircraftSummary& a, const AircraftSummary& b) {
        if (a.aircraftName != b.aircraftName) {
            return a.aircraftName < b.aircraftName;
        }
        return a.aircraftRelativePath < b.aircraftRelativePath;
    });
    return list;
}

bool ConfigRepository::CopyMappingsFrom(const std::string& sourceRelativePath,
                                        AircraftConfig& dest,
                                        bool includeLighting) const {
    const auto srcPath = FindFileForAircraft(sourceRelativePath);
    if (!srcPath) {
        return false;
    }
    const auto jsonOpt = ReadJsonFile(*srcPath, m_logger);
    if (!jsonOpt) {
        return false;
    }

    const AircraftConfig source = AircraftConfig::FromJson(*jsonOpt);
    dest.mappings = source.mappings;
    dest.modeActions = source.modeActions;
    if (includeLighting) {
        dest.mfdBrightness = source.mfdBrightness;
        dest.ledBrightness = source.ledBrightness;
        dest.ledModes = source.ledModes;
    }
    return true;
}

GlobalSettings ConfigRepository::LoadGlobalSettings() {
    std::error_code ec;
    if (std::filesystem::exists(m_settingsPath, ec)) {
        if (const auto jsonOpt = ReadJsonFile(m_settingsPath, m_logger)) {
            return GlobalSettings::FromJson(*jsonOpt);
        }
        return GlobalSettings{};
    }
    GlobalSettings defaults;
    SaveGlobalSettings(defaults);
    return defaults;
}

bool ConfigRepository::SaveGlobalSettings(const GlobalSettings& settings) {
    std::error_code ec;
    std::filesystem::create_directories(m_pluginRoot, ec);
    return WriteJsonAtomic(m_settingsPath, settings.ToJson(), m_logger);
}

std::optional<std::filesystem::path> ConfigRepository::FindFileForAircraft(
    const std::string& relativePath) const {
    std::error_code ec;
    if (!std::filesystem::exists(m_mappingsDir, ec)) {
        return std::nullopt;
    }

    for (const auto& entry : std::filesystem::directory_iterator(m_mappingsDir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        const auto jsonOpt = ReadJsonFile(entry.path(), m_logger);
        if (!jsonOpt) {
            continue;
        }
        if (jsonOpt->value("aircraft_relative_path", std::string{}) == relativePath) {
            return entry.path();
        }
    }
    return std::nullopt;
}

std::filesystem::path ConfigRepository::AllocateFilenameForAircraft(
    const std::string& relativePath,
    const std::string& uiName) const {
    const std::string base = uiName.empty()
        ? SanitizeStem(std::filesystem::path(relativePath).stem().string())
        : SanitizeStem(uiName);
    const std::filesystem::path candidate = m_mappingsDir / (base + ".json");

    std::error_code ec;
    if (!std::filesystem::exists(candidate, ec)) {
        return candidate;
    }

    return m_mappingsDir / (base + "_" + HexHash8(relativePath) + ".json");
}

bool ConfigRepository::WriteJsonAtomic(const std::filesystem::path& targetPath,
                                       const nlohmann::json& payload,
                                       xp::IXPlaneApi* logger) {
    const std::filesystem::path tempPath = targetPath.string() + ".tmp";
    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            if (logger) {
                logger->LogError("Failed to open config file for writing: " + tempPath.string());
            }
            return false;
        }
        out << payload.dump(2) << '\n';
        out.flush();
        if (!out.good()) {
            out.close();
            std::error_code ec;
            std::filesystem::remove(tempPath, ec);
            if (logger) {
                logger->LogError("Failed while writing config file: " + tempPath.string());
            }
            return false;
        }
    }

    std::error_code ec;
    std::filesystem::rename(tempPath, targetPath, ec);
    if (ec) {
        std::filesystem::remove(tempPath, ec);
        if (logger) {
            logger->LogError("Failed to rename temporary config file to: " + targetPath.string());
        }
        return false;
    }
    return true;
}

std::optional<nlohmann::json> ConfigRepository::ReadJsonFile(
    const std::filesystem::path& filePath,
    xp::IXPlaneApi* logger) {
    std::ifstream in(filePath, std::ios::binary);
    if (!in.is_open()) {
        return std::nullopt;
    }
    try {
        nlohmann::json j;
        in >> j;
        if (!j.is_object()) {
            if (logger) {
                logger->LogError("JSON root must be an object in config file: " + filePath.string());
            }
            return std::nullopt;
        }
        return j;
    } catch (const std::exception& ex) {
        if (logger) {
            logger->LogError("Failed to parse JSON config file " + filePath.string() + ": " + ex.what());
        }
        return std::nullopt;
    } catch (...) {
        if (logger) {
            logger->LogError("Failed to parse JSON config file: " + filePath.string());
        }
        return std::nullopt;
    }
}

} // namespace x52::aircraft
