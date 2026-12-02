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

#include "catalog/SimulatorCatalog.h"
#include "catalog/WebApiCommandFetcher.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

namespace x52::catalog {
namespace {

class SimulatorCatalogTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        m_tempDir = std::filesystem::temp_directory_path() /
                    ("x52_catalog_test_" + std::to_string(unique));
        std::filesystem::create_directories(m_tempDir);
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(m_tempDir, ec);
    }

    std::filesystem::path WriteFile(const std::string& name, const std::string& content) {
        const auto p = m_tempDir / name;
        std::ofstream out(p, std::ios::binary);
        out << content;
        return p;
    }

    std::filesystem::path m_tempDir;
};

TEST_F(SimulatorCatalogTest, ParsesCommandsAndDataRefsAndMergesLiveEntries) {
    const auto cmdFile = WriteFile("Commands.txt",
        "sim/flight_controls/landing_gear_up   Raise landing gear.\n"
        "sim/flight_controls/flaps_down        Flaps down one notch.\r\n"
        "sim/autopilot/heading_sync            Sync heading bug.\n");

    const auto drFile = WriteFile("DataRefs.txt",
        "2 1210 Mon Nov 9 16:33:29 2026\n"
        "\n"
        "sim/cockpit/autopilot/heading_mag\tfloat\ty\tdegrees\tAutopilot heading bug\n"
        "sim/flightmodel/position/indicated_airspeed\tfloat\tn\tkias\tIndicated airspeed\n"
        "sim/cockpit2/switches/generic_lights_switch\tfloat[128]\ty\tboolean\tGeneric lights\n");

    SimulatorCatalog catalog;
    ASSERT_TRUE(catalog.LoadCommandsFile(cmdFile));
    ASSERT_TRUE(catalog.LoadDataRefsFile(drFile));

    EXPECT_EQ(catalog.CommandCount(), 3u);
    EXPECT_EQ(catalog.DataRefCount(), 3u);

    // Search commands by multi-token query
    const auto cmdMatches = catalog.SearchCommands("gear raise", 10);
    ASSERT_EQ(cmdMatches.size(), 1u);
    EXPECT_EQ(cmdMatches[0].path, "sim/flight_controls/landing_gear_up");

    // Writable-only filter excludes read-only airspeed dataref
    const auto writableMatches = catalog.SearchDataRefs("", 10, true);
    ASSERT_EQ(writableMatches.size(), 2u);

    const auto allMatches = catalog.SearchDataRefs("airspeed", 10, false);
    ASSERT_EQ(allMatches.size(), 1u);
    EXPECT_FALSE(allMatches[0].writable);

    // Merge custom live aircraft dataref and verify it becomes searchable
    catalog.MergeLiveDataRefs({
        CatalogEntry{
            .path = "custom/f16/master_arm",
            .type = "int",
            .description = "Live registered dataref",
            .writable = true,
        },
        CatalogEntry{
            .path = "sim/cockpit/autopilot/heading_mag",
            .type = "float",
            .description = "Live registered dataref",
            .writable = true,
        },
    });

    EXPECT_EQ(catalog.DataRefCount(), 4u);
    const auto customSearch = catalog.SearchDataRefs("f16 master", 10, true);
    ASSERT_EQ(customSearch.size(), 1u);
    EXPECT_EQ(customSearch[0].path, "custom/f16/master_arm");

    // Existing DataRefs.txt description is preserved across live merge
    const auto hdgSearch = catalog.SearchDataRefs("heading_mag", 10, true);
    ASSERT_EQ(hdgSearch.size(), 1u);
    EXPECT_EQ(hdgSearch[0].description, "Autopilot heading bug");

    // Merge custom live plugin commands and verify deduplication & searchability
    const std::size_t added = catalog.MergeLiveCommands({
        CatalogEntry{
            .path = "diffbrakeplugin/braking/hold_brakes_progressive_abs",
            .type = "command",
            .description = "Hold Brakes (Progressive with ABS)",
            .writable = true,
        },
        CatalogEntry{
            .path = "sim/flight_controls/landing_gear_up",
            .type = "command",
            .description = "Overwritten description should be ignored",
            .writable = true,
        },
    });
    EXPECT_EQ(added, 1u);
    EXPECT_EQ(catalog.CommandCount(), 4u);

    const auto pluginCmd = catalog.SearchCommands("diffbrake abs", 10);
    ASSERT_EQ(pluginCmd.size(), 1u);
    EXPECT_EQ(pluginCmd[0].path, "diffbrakeplugin/braking/hold_brakes_progressive_abs");
    EXPECT_EQ(pluginCmd[0].description, "Hold Brakes (Progressive with ABS)");

    const auto existingCmd = catalog.SearchCommands("landing_gear_up", 10);
    ASSERT_EQ(existingCmd.size(), 1u);
    EXPECT_EQ(existingCmd[0].description, "Raise landing gear.");
}

TEST(WebApiCommandFetcherTest, ParsesWebServerPortFlag) {
    EXPECT_EQ(WebApiCommandFetcher::ParseWebServerPortFromArgs({"X-Plane-x86_64"}), 8086u);
    EXPECT_EQ(WebApiCommandFetcher::ParseWebServerPortFromArgs(
                  {"X-Plane-x86_64", "--web_server_port=9090"}),
              9090u);
    EXPECT_EQ(WebApiCommandFetcher::ParseWebServerPortFromArgs(
                  {"X-Plane-x86_64", "--web_server_port", "9091"}),
              9091u);
    EXPECT_EQ(WebApiCommandFetcher::ParseWebServerPortFromArgs(
                  {"X-Plane-x86_64", "--web_server_port=99999"}),
              8086u);
    EXPECT_EQ(WebApiCommandFetcher::ParseWebServerPortFromArgs(
                  {"X-Plane-x86_64", "--web_server_port=abc"}),
              8086u);
}

TEST(WebApiCommandFetcherTest, ParsesHttpResponseAndChunkedEncoding) {
    const std::string standardResp =
        "HTTP/1.1 200 OK\r\n"
        "content-type: application/json\r\n"
        "content-length: 11\r\n"
        "\r\n"
        "{\"data\":[]}";
    const auto body = WebApiCommandFetcher::ParseHttpResponseBody(standardResp);
    ASSERT_TRUE(body.has_value());
    EXPECT_EQ(*body, "{\"data\":[]}");

    const std::string chunkedResp =
        "HTTP/1.1 200 OK\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "5\r\n{\"dat\r\n"
        "6\r\na\":[]}\r\n"
        "0\r\n\r\n";
    const auto chunkedBody = WebApiCommandFetcher::ParseHttpResponseBody(chunkedResp);
    ASSERT_TRUE(chunkedBody.has_value());
    EXPECT_EQ(*chunkedBody, "{\"data\":[]}");

    EXPECT_FALSE(WebApiCommandFetcher::ParseHttpResponseBody(
                     "HTTP/1.1 404 Not Found\r\n\r\n{}")
                     .has_value());
    EXPECT_FALSE(WebApiCommandFetcher::ParseHttpResponseBody("malformed").has_value());
}

TEST(WebApiCommandFetcherTest, ParsesCommandsJsonPayload) {
    const std::string payload = R"json({
        "data": [
            {"id": 0, "name": "sim/none/none", "description": "Do nothing."},
            {"id": 3170, "name": "diffbrakeplugin/braking/hold_brakes_progressive_abs", "description": "Hold Brakes (Progressive with ABS)"},
            {"id": 9999, "name": "", "description": "Empty name skipped"},
            "not-an-object"
        ]
    })json";

    const auto parsed = WebApiCommandFetcher::ParseCommandsJson(payload);
    ASSERT_TRUE(parsed.has_value());
    ASSERT_EQ(parsed->size(), 2u);
    EXPECT_EQ((*parsed)[0].path, "sim/none/none");
    EXPECT_EQ((*parsed)[0].description, "Do nothing.");
    EXPECT_EQ((*parsed)[1].path, "diffbrakeplugin/braking/hold_brakes_progressive_abs");
    EXPECT_EQ((*parsed)[1].description, "Hold Brakes (Progressive with ABS)");

    EXPECT_FALSE(WebApiCommandFetcher::ParseCommandsJson("not json").has_value());
    EXPECT_FALSE(WebApiCommandFetcher::ParseCommandsJson("{\"other\":[]}").has_value());
}

TEST(WebApiCommandFetcherTest, FetchesCommandsAsyncFromLoopbackServer) {
    const int serverFd = ::socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GE(serverFd, 0);

    int opt = 1;
    ::setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = 0;
    ASSERT_EQ(::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr), 1);
    ASSERT_EQ(::bind(serverFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)), 0);
    ASSERT_EQ(::listen(serverFd, 1), 0);

    sockaddr_in boundAddr{};
    socklen_t boundLen = sizeof(boundAddr);
    ASSERT_EQ(::getsockname(serverFd, reinterpret_cast<sockaddr*>(&boundAddr), &boundLen), 0);
    const std::uint16_t port = ntohs(boundAddr.sin_port);

    const std::string jsonBody =
        R"json({"data":[{"id":3170,"name":"diffbrakeplugin/braking/hold_brakes_progressive_abs","description":"Hold Brakes (Progressive with ABS)"}]})json";
    const std::string httpResp =
        "HTTP/1.1 200 OK\r\n"
        "content-type: application/json; charset=utf-8\r\n"
        "content-length: " + std::to_string(jsonBody.size()) + "\r\n"
        "connection: close\r\n\r\n" + jsonBody;

    std::thread serverThread([serverFd, httpResp]() {
        const int clientFd = ::accept(serverFd, nullptr, nullptr);
        if (clientFd >= 0) {
            char reqBuf[1024];
            (void)::recv(clientFd, reqBuf, sizeof(reqBuf), 0);
            (void)::send(clientFd, httpResp.data(), httpResp.size(), MSG_NOSIGNAL);
            ::close(clientFd);
        }
        ::close(serverFd);
    });

    WebApiCommandFetcher fetcher(port);
    fetcher.Start();
    fetcher.RequestRefresh();

    std::optional<std::vector<CatalogEntry>> received;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < deadline) {
        received = fetcher.TakePendingCommands();
        if (received.has_value()) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    fetcher.Stop();
    serverThread.join();

    ASSERT_TRUE(received.has_value());
    ASSERT_EQ(received->size(), 1u);
    EXPECT_EQ((*received)[0].path, "diffbrakeplugin/braking/hold_brakes_progressive_abs");
    EXPECT_EQ((*received)[0].description, "Hold Brakes (Progressive with ABS)");
}

} // namespace
} // namespace x52::catalog
