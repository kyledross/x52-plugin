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

namespace x52::xp {

/**
 * @brief Concrete XPLM implementation of IXPlaneApi.
 *
 * Must be invoked only on X-Plane's main thread.
 */
class XPlaneApiImpl final : public IXPlaneApi {
public:
    void LogInfo(const std::string& message) override;
    void LogError(const std::string& message) override;

    void* FindCommand(const std::string& name) override;
    void CommandOnce(void* commandRef) override;
    void CommandBegin(void* commandRef) override;
    void CommandEnd(void* commandRef) override;

    void* FindDataRef(const std::string& name) override;
    int GetDataRefTypes(void* dataRef) override;
    bool CanWriteDataRef(void* dataRef) override;

    int GetDatai(void* dataRef) override;
    void SetDatai(void* dataRef, int value) override;

    float GetDataf(void* dataRef) override;
    void SetDataf(void* dataRef, float value) override;

    double GetDatad(void* dataRef) override;
    void SetDatad(void* dataRef, double value) override;

    int GetDataiArray(void* dataRef, int index) override;
    void SetDataiArray(void* dataRef, int value, int index) override;

    float GetDatafArray(void* dataRef, int index) override;
    void SetDatafArray(void* dataRef, float value, int index) override;

    std::string GetDatabString(void* dataRef, std::size_t maxLen) override;

    std::string GetSystemPath() override;
    std::vector<catalog::CatalogEntry> EnumerateLiveDataRefs() override;
};

} // namespace x52::xp
