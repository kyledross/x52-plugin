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

#include <mutex>
#include <string>

namespace x52 {

/**
 * @brief Linux /dev/uinput virtual mouse implementation supporting both
 *        Wayland and X11 desktop sessions.
 */
class UinputVirtualMouse final : public IVirtualMouse {
public:
    UinputVirtualMouse() = default;
    ~UinputVirtualMouse() override;

    UinputVirtualMouse(const UinputVirtualMouse&) = delete;
    UinputVirtualMouse& operator=(const UinputVirtualMouse&) = delete;

    bool Open() override;
    void Close() override;
    bool IsOpen() const override;
    std::string LastError() const override;

    void MoveRelative(int dx, int dy) override;
    void ScrollWheel(int delta) override;
    void SetLeftButton(bool pressed) override;
    void SetRightButton(bool pressed) override;

private:
    bool WriteEventLocked(unsigned short type, unsigned short code, int value);

    mutable std::mutex m_mutex;
    int m_fd = -1;
    bool m_leftButtonDown = false;
    bool m_rightButtonDown = false;
    std::string m_lastError;
};

} // namespace x52
