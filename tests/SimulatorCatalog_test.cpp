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

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>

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
}

} // namespace
} // namespace x52::catalog
