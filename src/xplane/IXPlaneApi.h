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

#include "catalog/SimulatorCatalog.h"

#include <cstddef>
#include <string>
#include <vector>

namespace x52::xp {

/**
 * @brief Bitmask matching XPLMDataTypeID values in XPLMDataAccess.h.
 */
enum class DataRefType : int {
    Unknown = 0,
    Int = 1,
    Float = 2,
    Double = 4,
    FloatArray = 8,
    IntArray = 16,
    Data = 32
};

/**
 * @brief Mockable X-Plane SDK abstraction for commands, datarefs, and logging.
 */
class IXPlaneApi {
public:
    virtual ~IXPlaneApi() = default;

    virtual void LogInfo(const std::string& message) = 0;
    virtual void LogError(const std::string& message) = 0;

    virtual void* FindCommand(const std::string& name) = 0;
    virtual void CommandOnce(void* commandRef) = 0;
    virtual void CommandBegin(void* commandRef) = 0;
    virtual void CommandEnd(void* commandRef) = 0;

    virtual void* FindDataRef(const std::string& name) = 0;
    virtual int GetDataRefTypes(void* dataRef) = 0;
    virtual bool CanWriteDataRef(void* dataRef) = 0;

    virtual int GetDatai(void* dataRef) = 0;
    virtual void SetDatai(void* dataRef, int value) = 0;

    virtual float GetDataf(void* dataRef) = 0;
    virtual void SetDataf(void* dataRef, float value) = 0;

    virtual double GetDatad(void* dataRef) = 0;
    virtual void SetDatad(void* dataRef, double value) = 0;

    virtual int GetDataiArray(void* dataRef, int index) = 0;
    virtual void SetDataiArray(void* dataRef, int value, int index) = 0;

    virtual float GetDatafArray(void* dataRef, int index) = 0;
    virtual void SetDatafArray(void* dataRef, float value, int index) = 0;

    virtual std::string GetDatabString(void* dataRef, std::size_t maxLen) = 0;

    virtual std::string GetSystemPath() = 0;
    virtual std::vector<catalog::CatalogEntry> EnumerateLiveDataRefs() = 0;
};

} // namespace x52::xp
