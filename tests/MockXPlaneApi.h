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

#include <gmock/gmock.h>

namespace x52::testing {

class MockXPlaneApi : public xp::IXPlaneApi {
public:
    MOCK_METHOD(void, LogInfo, (const std::string& message), (override));
    MOCK_METHOD(void, LogError, (const std::string& message), (override));

    MOCK_METHOD(void*, FindCommand, (const std::string& name), (override));
    MOCK_METHOD(void, CommandOnce, (void* commandRef), (override));
    MOCK_METHOD(void, CommandBegin, (void* commandRef), (override));
    MOCK_METHOD(void, CommandEnd, (void* commandRef), (override));

    MOCK_METHOD(void*, FindDataRef, (const std::string& name), (override));
    MOCK_METHOD(int, GetDataRefTypes, (void* dataRef), (override));
    MOCK_METHOD(bool, CanWriteDataRef, (void* dataRef), (override));

    MOCK_METHOD(int, GetDatai, (void* dataRef), (override));
    MOCK_METHOD(void, SetDatai, (void* dataRef, int value), (override));

    MOCK_METHOD(float, GetDataf, (void* dataRef), (override));
    MOCK_METHOD(void, SetDataf, (void* dataRef, float value), (override));

    MOCK_METHOD(double, GetDatad, (void* dataRef), (override));
    MOCK_METHOD(void, SetDatad, (void* dataRef, double value), (override));

    MOCK_METHOD(int, GetDataiArray, (void* dataRef, int index), (override));
    MOCK_METHOD(void, SetDataiArray, (void* dataRef, int value, int index), (override));

    MOCK_METHOD(float, GetDatafArray, (void* dataRef, int index), (override));
    MOCK_METHOD(void, SetDatafArray, (void* dataRef, float value, int index), (override));

    MOCK_METHOD(std::string, GetDatabString, (void* dataRef, std::size_t maxLen), (override));

    MOCK_METHOD(std::string, GetSystemPath, (), (override));
    MOCK_METHOD(std::vector<catalog::CatalogEntry>, EnumerateLiveDataRefs, (), (override));
};

} // namespace x52::testing
