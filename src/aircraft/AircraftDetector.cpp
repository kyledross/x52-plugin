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

#include "aircraft/AircraftDetector.h"

#include <filesystem>

namespace x52::aircraft {

AircraftDetector::AircraftDetector(xp::IXPlaneApi& xplane)
    : m_xplane(xplane) {}

std::optional<AircraftIdentity> AircraftDetector::Poll() {
    if (!m_pathRef) {
        m_pathRef = m_xplane.FindDataRef("sim/aircraft/view/acf_relative_path");
    }
    if (!m_nameRef) {
        m_nameRef = m_xplane.FindDataRef("sim/aircraft/view/acf_ui_name");
    }

    if (!m_pathRef) {
        return std::nullopt;
    }

    std::string relPath = m_xplane.GetDatabString(m_pathRef, 512);
    std::string uiName = m_nameRef ? m_xplane.GetDatabString(m_nameRef, 256) : std::string{};

    if (uiName.empty() && !relPath.empty()) {
        uiName = std::filesystem::path(relPath).stem().string();
    }

    if (m_initialized && relPath == m_currentRelativePath && uiName == m_currentUiName) {
        return std::nullopt;
    }

    m_initialized = true;
    m_currentRelativePath = std::move(relPath);
    m_currentUiName = std::move(uiName);
    return AircraftIdentity{m_currentRelativePath, m_currentUiName};
}

void AircraftDetector::Reset() {
    m_initialized = false;
    m_currentRelativePath.clear();
    m_currentUiName.clear();
}

} // namespace x52::aircraft
