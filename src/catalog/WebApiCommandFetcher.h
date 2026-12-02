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

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace x52::catalog {

/**
 * @brief Queries X-Plane 12's Local Web API (GET /api/v2/commands) on a
 *        background thread to enumerate live simulator and third-party plugin
 *        commands without blocking X-Plane's flight loop.
 */
class WebApiCommandFetcher {
public:
    static constexpr std::uint16_t kDefaultPort = 8086;

    explicit WebApiCommandFetcher(std::uint16_t port = DetectWebApiPort());
    ~WebApiCommandFetcher();

    WebApiCommandFetcher(const WebApiCommandFetcher&) = delete;
    WebApiCommandFetcher& operator=(const WebApiCommandFetcher&) = delete;

    /** @brief Starts the background worker thread if not already running. */
    void Start();

    /** @brief Stops and joins the background worker thread. */
    void Stop();

    /** @brief Requests an asynchronous refresh from the Local Web API. */
    void RequestRefresh();

    /**
     * @brief Returns and clears the most recently fetched command list, if any.
     *        Safe to call from X-Plane's main thread / flight loop.
     */
    std::optional<std::vector<CatalogEntry>> TakePendingCommands();

    std::uint16_t Port() const { return m_port; }

    /**
     * @brief Detects the Local Web API port from /proc/self/cmdline
     *        (--web_server_port), falling back to kDefaultPort (8086).
     */
    static std::uint16_t DetectWebApiPort();

    /**
     * @brief Parses --web_server_port from an argument vector.
     */
    static std::uint16_t ParseWebServerPortFromArgs(const std::vector<std::string>& args);

    /**
     * @brief Extracts the HTTP response body for a 200 OK response, handling
     *        both standard and chunked transfer encodings.
     */
    static std::optional<std::string> ParseHttpResponseBody(std::string_view rawResponse);

    /**
     * @brief Parses the JSON payload returned by GET /api/v2/commands.
     */
    static std::optional<std::vector<CatalogEntry>> ParseCommandsJson(std::string_view jsonText);

    /**
     * @brief Performs a synchronous loopback HTTP GET /api/v2/commands.
     */
    static std::optional<std::vector<CatalogEntry>> FetchCommandsSync(
        std::uint16_t port,
        const std::atomic<bool>* cancelFlag = nullptr,
        int timeoutMs = 2000);

private:
    void WorkerLoop();

    std::uint16_t m_port = kDefaultPort;
    std::atomic<bool> m_stopping{false};
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_refreshRequested = false;
    std::optional<std::vector<CatalogEntry>> m_pendingCommands;
    std::thread m_worker;
};

} // namespace x52::catalog
