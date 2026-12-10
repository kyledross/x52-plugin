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

#include "ipc/DbusMessageListener.h"

#include <dbus/dbus.h>

#include <chrono>

namespace x52::ipc {

namespace {

constexpr auto kReconnectBackoff = std::chrono::seconds(5);
constexpr int kReadTimeoutMs = 100;
constexpr const char* kMatchRule =
    "type='signal',interface='com.kyleross.ifr1flex.ModeDisplay',member='ModeMessage',path='/com/kyleross/ifr1flex'";

std::once_flag gDbusThreadsInitFlag;

void EnsureDbusThreadsInit() {
    std::call_once(gDbusThreadsInitFlag, []() { dbus_threads_init_default(); });
}

void CloseConnection(DBusConnection*& conn) {
    if (conn) {
        dbus_connection_close(conn);
        dbus_connection_unref(conn);
        conn = nullptr;
    }
}

DBusConnection* TryConnectAndSubscribe() {
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* conn = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
    }
    if (!conn) {
        return nullptr;
    }

    dbus_connection_set_exit_on_disconnect(conn, FALSE);
    dbus_bus_add_match(conn, kMatchRule, &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        CloseConnection(conn);
        return nullptr;
    }
    dbus_connection_flush(conn);
    return conn;
}

} // namespace

DbusMessageListener::~DbusMessageListener() {
    Stop();
}

void DbusMessageListener::Start() {
    if (m_running.exchange(true)) {
        return;
    }
    m_worker = std::thread([this]() { WorkerLoop(); });
}

void DbusMessageListener::Stop() {
    if (!m_running.exchange(false)) {
        return;
    }
    m_wakeupCv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
    std::lock_guard<std::mutex> lock(m_queueMutex);
    m_queue.clear();
}

std::vector<std::string> DbusMessageListener::DrainMessages() {
    std::lock_guard<std::mutex> lock(m_queueMutex);
    std::vector<std::string> out(
        std::make_move_iterator(m_queue.begin()),
        std::make_move_iterator(m_queue.end()));
    m_queue.clear();
    return out;
}

void DbusMessageListener::EnqueueMessageForTest(std::string message) {
    PushMessage(std::move(message));
}

void DbusMessageListener::PushMessage(std::string message) {
    if (message.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_queueMutex);
    if (m_queue.size() >= kMaxQueueSize) {
        m_queue.pop_front();
    }
    m_queue.push_back(std::move(message));
}

void DbusMessageListener::WorkerLoop() {
    EnsureDbusThreadsInit();

    DBusConnection* conn = nullptr;
    while (m_running.load()) {
        if (!conn) {
            conn = TryConnectAndSubscribe();
            if (!conn) {
                std::unique_lock<std::mutex> lock(m_wakeupMutex);
                m_wakeupCv.wait_for(lock, kReconnectBackoff, [this]() { return !m_running.load(); });
                continue;
            }
        }

        if (!dbus_connection_read_write(conn, kReadTimeoutMs) ||
            !dbus_connection_get_is_connected(conn)) {
            CloseConnection(conn);
            std::unique_lock<std::mutex> lock(m_wakeupMutex);
            m_wakeupCv.wait_for(lock, kReconnectBackoff, [this]() { return !m_running.load(); });
            continue;
        }

        while (m_running.load()) {
            DBusMessage* msg = dbus_connection_pop_message(conn);
            if (!msg) {
                break;
            }
            if (dbus_message_is_signal(msg, kIfr1Interface, kIfr1SignalName) &&
                dbus_message_has_path(msg, kIfr1ObjectPath)) {
                const char* text = nullptr;
                DBusError err;
                dbus_error_init(&err);
                if (dbus_message_get_args(
                        msg, &err, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID) &&
                    text && *text != '\0') {
                    PushMessage(std::string(text));
                }
                if (dbus_error_is_set(&err)) {
                    dbus_error_free(&err);
                }
            }
            dbus_message_unref(msg);
        }
    }

    CloseConnection(conn);
}

} // namespace x52::ipc
