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

namespace x52::engine {

/**
 * @brief Tracks Button Info (i) button safe-mode state in momentary or latched mode.
 */
class ButtonInfoController {
public:
    void Configure(bool enabled, bool latched);

    /**
     * @brief Processes a Button Info button press/release edge.
     * @return true if IsEngaged() changed as a result of this event.
     */
    bool HandleButtonInfoEvent(bool pressed);

    bool IsEnabled() const { return m_enabled; }
    bool IsLatched() const { return m_latched; }
    bool IsEngaged() const { return m_engaged; }

private:
    bool m_enabled = true;
    bool m_latched = false;
    bool m_pressed = false;
    bool m_engaged = false;
};

} // namespace x52::engine
