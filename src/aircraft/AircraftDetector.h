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

#include "xplane/IXPlaneApi.h"

#include <optional>
#include <string>

namespace x52::aircraft {

/**
 * @brief Canonical identity of the currently loaded user aircraft.
 */
struct AircraftIdentity {
    std::string relativePath;
    std::string uiName;
};

/**
 * @brief Detects user aircraft loads/switches via X-Plane datarefs.
 */
class AircraftDetector {
public:
    explicit AircraftDetector(xp::IXPlaneApi& xplane);

    /**
     * @brief Checks current aircraft datarefs and returns an updated identity
     *        when the loaded aircraft changes.
     */
    std::optional<AircraftIdentity> Poll();

    void Reset();

    const std::string& CurrentRelativePath() const { return m_currentRelativePath; }
    const std::string& CurrentUiName() const { return m_currentUiName; }

private:
    xp::IXPlaneApi& m_xplane;
    void* m_pathRef = nullptr;
    void* m_nameRef = nullptr;
    bool m_initialized = false;
    std::string m_currentRelativePath;
    std::string m_currentUiName;
};

} // namespace x52::aircraft
