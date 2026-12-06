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

#include "engine/ButtonInfoController.h"

namespace x52::engine {

void ButtonInfoController::Configure(bool enabled, bool latched) {
    m_enabled = enabled;
    m_latched = latched;
    if (!m_enabled) {
        m_pressed = false;
        m_engaged = false;
    } else if (!m_latched) {
        m_engaged = m_pressed;
    }
}

bool ButtonInfoController::HandleButtonInfoEvent(bool pressed) {
    if (!m_enabled) {
        m_pressed = pressed;
        return false;
    }

    const bool prevEngaged = m_engaged;
    if (!m_latched) {
        m_pressed = pressed;
        m_engaged = pressed;
    } else {
        if (pressed && !m_pressed) {
            m_engaged = !m_engaged;
        }
        m_pressed = pressed;
    }
    return m_engaged != prevEngaged;
}

} // namespace x52::engine
