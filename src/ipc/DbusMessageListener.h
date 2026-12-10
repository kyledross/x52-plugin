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

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace x52::ipc {

/**
 * @brief Background D-Bus session-bus listener for IFR-1 mode display signals.
 */
class DbusMessageListener {
public:
    static constexpr const char* kIfr1ObjectPath = "/com/kyleross/ifr1flex";
    static constexpr const char* kIfr1Interface = "com.kyleross.ifr1flex.ModeDisplay";
    static constexpr const char* kIfr1SignalName = "ModeMessage";
    static constexpr std::size_t kMaxQueueSize = 32;

    DbusMessageListener() = default;
    ~DbusMessageListener();

    DbusMessageListener(const DbusMessageListener&) = delete;
    DbusMessageListener& operator=(const DbusMessageListener&) = delete;

    void Start();
    void Stop();

    std::vector<std::string> DrainMessages();
    void EnqueueMessageForTest(std::string message);

private:
    void PushMessage(std::string message);
    void WorkerLoop();

    std::mutex m_queueMutex;
    std::deque<std::string> m_queue;

    std::mutex m_wakeupMutex;
    std::condition_variable m_wakeupCv;
    std::atomic<bool> m_running{false};
    std::thread m_worker;
};

} // namespace x52::ipc
