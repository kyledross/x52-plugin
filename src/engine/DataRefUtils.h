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

#include <charconv>
#include <string>
#include <string_view>

namespace x52::engine {

/**
 * @brief Result of parsing a dataref identifier that may specify an array element.
 *
 * Scalar datarefs have index == -1; indexed array datarefs ("sim/foo/bar[2]")
 * have name == "sim/foo/bar" and index == 2.
 */
struct ParsedDataRef {
    std::string name;
    int index = -1;
};

/**
 * @brief Parses "dataref_name[N]" into {name, N}, or returns {rawName, -1} for scalars
 *        or malformed bracket expressions.
 */
inline ParsedDataRef ParseDataRef(std::string_view rawName) {
    const std::size_t openBracket = rawName.find('[');
    if (openBracket != std::string_view::npos && !rawName.empty() && rawName.back() == ']') {
        const std::string_view base = rawName.substr(0, openBracket);
        const std::string_view idxView =
            rawName.substr(openBracket + 1, rawName.size() - openBracket - 2);
        if (!base.empty() && !idxView.empty()) {
            int parsedIdx = -1;
            const char* begin = idxView.data();
            const char* end = idxView.data() + idxView.size();
            const auto [ptr, ec] = std::from_chars(begin, end, parsedIdx);
            if (ec == std::errc{} && ptr == end && parsedIdx >= 0) {
                return {std::string(base), parsedIdx};
            }
        }
    }
    return {std::string(rawName), -1};
}

} // namespace x52::engine
