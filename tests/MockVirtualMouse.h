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

#include "hardware/IVirtualMouse.h"

#include <gmock/gmock.h>

namespace x52::testing {

class MockVirtualMouse : public IVirtualMouse {
public:
    MOCK_METHOD(bool, Open, (), (override));
    MOCK_METHOD(void, Close, (), (override));
    MOCK_METHOD(bool, IsOpen, (), (const, override));
    MOCK_METHOD(std::string, LastError, (), (const, override));
    MOCK_METHOD(void, MoveRelative, (int dx, int dy), (override));
    MOCK_METHOD(void, ScrollWheel, (int delta), (override));
    MOCK_METHOD(void, SetLeftButton, (bool pressed), (override));
    MOCK_METHOD(void, SetRightButton, (bool pressed), (override));
};

} // namespace x52::testing
