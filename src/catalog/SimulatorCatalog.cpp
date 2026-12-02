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

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace x52::catalog {

namespace {

void StripCr(std::string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

std::string Trim(std::string_view sv) {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

std::string ToLower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

std::vector<std::string> SplitTokensLower(std::string_view query) {
    std::vector<std::string> tokens;
    std::istringstream iss(ToLower(query));
    std::string tok;
    while (iss >> tok) {
        tokens.push_back(std::move(tok));
    }
    return tokens;
}

struct RankedMatch {
    int rank = 0;
    std::size_t index = 0;
};

std::vector<CatalogEntry> SearchEntries(const std::vector<CatalogEntry>& entries,
                                        std::string_view query,
                                        std::size_t limit,
                                        bool requireWritable) {
    const std::vector<std::string> tokens = SplitTokensLower(query);
    std::vector<RankedMatch> matches;
    matches.reserve(std::min<std::size_t>(entries.size(), limit * 4));

    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        if (requireWritable && !entry.writable) {
            continue;
        }

        if (tokens.empty()) {
            matches.push_back({0, i});
            if (matches.size() >= limit) {
                break;
            }
            continue;
        }

        const std::string lowerPath = ToLower(entry.path);
        const std::string lowerDesc = ToLower(entry.description);

        bool allMatched = true;
        bool allInPath = true;
        bool prefixMatch = false;

        for (std::size_t t = 0; t < tokens.size(); ++t) {
            const auto posPath = lowerPath.find(tokens[t]);
            const bool inPath = (posPath != std::string::npos);
            const bool inDesc = (lowerDesc.find(tokens[t]) != std::string::npos);
            if (!inPath && !inDesc) {
                allMatched = false;
                break;
            }
            if (!inPath) {
                allInPath = false;
            }
            if (t == 0 && posPath == 0) {
                prefixMatch = true;
            }
        }

        if (!allMatched) {
            continue;
        }

        int rank = 2;
        if (prefixMatch) {
            rank = 0;
        } else if (allInPath) {
            rank = 1;
        }
        matches.push_back({rank, i});
    }

    if (!tokens.empty()) {
        std::stable_sort(matches.begin(), matches.end(),
                         [&](const RankedMatch& a, const RankedMatch& b) {
                             if (a.rank != b.rank) {
                                 return a.rank < b.rank;
                             }
                             return entries[a.index].path < entries[b.index].path;
                         });
    }

    std::vector<CatalogEntry> results;
    const std::size_t count = std::min(limit, matches.size());
    results.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        results.push_back(entries[matches[i].index]);
    }
    return results;
}

} // namespace

bool SimulatorCatalog::LoadCommandsFile(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        return false;
    }

    m_commands.clear();
    m_commandIndex.clear();
    std::string line;
    while (std::getline(in, line)) {
        StripCr(line);
        const std::string trimmed = Trim(line);
        if (trimmed.empty()) {
            continue;
        }

        std::size_t splitPos = 0;
        while (splitPos < trimmed.size() &&
               !std::isspace(static_cast<unsigned char>(trimmed[splitPos]))) {
            ++splitPos;
        }

        std::string cmdPath = trimmed.substr(0, splitPos);
        std::string desc = (splitPos < trimmed.size())
            ? Trim(std::string_view(trimmed).substr(splitPos))
            : std::string{};

        if (m_commandIndex.find(cmdPath) == m_commandIndex.end()) {
            m_commandIndex[cmdPath] = m_commands.size();
            m_commands.push_back(CatalogEntry{
                .path = std::move(cmdPath),
                .type = "command",
                .description = std::move(desc),
                .writable = true,
            });
        }
    }

    std::sort(m_commands.begin(), m_commands.end(),
              [](const CatalogEntry& a, const CatalogEntry& b) { return a.path < b.path; });
    RebuildCommandIndex();
    return true;
}

void SimulatorCatalog::RebuildCommandIndex() {
    m_commandIndex.clear();
    m_commandIndex.reserve(m_commands.size());
    for (std::size_t i = 0; i < m_commands.size(); ++i) {
        m_commandIndex[m_commands[i].path] = i;
    }
}

std::size_t SimulatorCatalog::MergeLiveCommands(const std::vector<CatalogEntry>& liveEntries) {
    std::size_t added = 0;
    for (const auto& entry : liveEntries) {
        if (entry.path.empty()) {
            continue;
        }
        const auto it = m_commandIndex.find(entry.path);
        if (it == m_commandIndex.end()) {
            m_commandIndex[entry.path] = m_commands.size();
            m_commands.push_back(CatalogEntry{
                .path = entry.path,
                .type = "command",
                .description = entry.description,
                .writable = true,
            });
            ++added;
        } else {
            auto& existing = m_commands[it->second];
            if (existing.description.empty() && !entry.description.empty()) {
                existing.description = entry.description;
            }
        }
    }

    if (added > 0) {
        std::sort(m_commands.begin(), m_commands.end(),
                  [](const CatalogEntry& a, const CatalogEntry& b) { return a.path < b.path; });
        RebuildCommandIndex();
    }
    return added;
}

bool SimulatorCatalog::LoadDataRefsFile(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        return false;
    }

    m_dataRefs.clear();
    m_dataRefIndex.clear();

    std::string line;
    bool firstLine = true;
    while (std::getline(in, line)) {
        StripCr(line);
        if (firstLine) {
            firstLine = false;
            // DataRefs.txt begins with a version header line such as "2 1210 ..."
            if (!line.empty() && std::isdigit(static_cast<unsigned char>(line[0]))) {
                continue;
            }
        }
        if (line.empty()) {
            continue;
        }

        std::vector<std::string> cols;
        std::size_t start = 0;
        while (start <= line.size()) {
            const std::size_t tab = line.find('\t', start);
            if (tab == std::string::npos) {
                cols.push_back(line.substr(start));
                break;
            }
            cols.push_back(line.substr(start, tab - start));
            start = tab + 1;
        }

        if (cols.empty() || cols[0].empty()) {
            continue;
        }

        const std::string& drPath = cols[0];
        const std::string drType = (cols.size() > 1) ? Trim(cols[1]) : std::string{};
        const bool writable = (cols.size() > 2) && (Trim(cols[2]) == "y");
        const std::string drDesc = (cols.size() > 4) ? Trim(cols[4]) : std::string{};

        const auto it = m_dataRefIndex.find(drPath);
        if (it == m_dataRefIndex.end()) {
            m_dataRefIndex[drPath] = m_dataRefs.size();
            m_dataRefs.push_back(CatalogEntry{
                .path = drPath,
                .type = drType,
                .description = drDesc,
                .writable = writable,
            });
        }
    }

    return true;
}

void SimulatorCatalog::MergeLiveDataRefs(const std::vector<CatalogEntry>& liveEntries) {
    for (const auto& entry : liveEntries) {
        if (entry.path.empty()) {
            continue;
        }
        const auto it = m_dataRefIndex.find(entry.path);
        if (it == m_dataRefIndex.end()) {
            m_dataRefIndex[entry.path] = m_dataRefs.size();
            m_dataRefs.push_back(entry);
        } else {
            auto& existing = m_dataRefs[it->second];
            if (!entry.type.empty()) {
                existing.type = entry.type;
            }
            existing.writable = entry.writable;
            if (existing.description.empty() && !entry.description.empty()) {
                existing.description = entry.description;
            }
        }
    }
}

std::vector<CatalogEntry> SimulatorCatalog::SearchCommands(std::string_view query,
                                                           std::size_t limit) const {
    return SearchEntries(m_commands, query, limit, false);
}

std::vector<CatalogEntry> SimulatorCatalog::SearchDataRefs(std::string_view query,
                                                           std::size_t limit,
                                                           bool writableOnly) const {
    return SearchEntries(m_dataRefs, query, limit, writableOnly);
}

} // namespace x52::catalog
