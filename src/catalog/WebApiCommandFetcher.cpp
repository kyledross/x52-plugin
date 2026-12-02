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

#include "catalog/WebApiCommandFetcher.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <nlohmann/json.hpp>

namespace x52::catalog {

namespace {

constexpr std::size_t kMaxResponseBytes = 16u * 1024u * 1024u;
constexpr int kPollSliceMs = 100;

std::string ToLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

std::optional<std::uint16_t> ParsePortValue(std::string_view value) {
    if (value.empty() || value.size() > 5) {
        return std::nullopt;
    }
    unsigned int port = 0;
    for (unsigned char ch : value) {
        if (!std::isdigit(ch)) {
            return std::nullopt;
        }
        port = port * 10u + static_cast<unsigned int>(ch - '0');
    }
    if (port == 0 || port > 65535u) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(port);
}

std::optional<std::string> DecodeChunkedBody(std::string_view body) {
    std::string decoded;
    std::size_t pos = 0;
    while (pos < body.size()) {
        const std::size_t lineEnd = body.find("\r\n", pos);
        if (lineEnd == std::string_view::npos) {
            return std::nullopt;
        }
        std::string_view sizeToken = body.substr(pos, lineEnd - pos);
        const std::size_t semi = sizeToken.find(';');
        if (semi != std::string_view::npos) {
            sizeToken = sizeToken.substr(0, semi);
        }
        while (!sizeToken.empty() && std::isspace(static_cast<unsigned char>(sizeToken.front()))) {
            sizeToken.remove_prefix(1);
        }
        while (!sizeToken.empty() && std::isspace(static_cast<unsigned char>(sizeToken.back()))) {
            sizeToken.remove_suffix(1);
        }
        if (sizeToken.empty()) {
            return std::nullopt;
        }

        std::size_t chunkSize = 0;
        for (unsigned char ch : sizeToken) {
            if (!std::isxdigit(ch)) {
                return std::nullopt;
            }
            const std::size_t digit = std::isdigit(ch)
                ? static_cast<std::size_t>(ch - '0')
                : static_cast<std::size_t>(std::tolower(ch) - 'a' + 10);
            if (chunkSize > (kMaxResponseBytes - digit) / 16u) {
                return std::nullopt;
            }
            chunkSize = chunkSize * 16u + digit;
        }

        pos = lineEnd + 2;
        if (chunkSize == 0) {
            return decoded;
        }
        if (pos + chunkSize + 2 > body.size()) {
            return std::nullopt;
        }
        if (decoded.size() + chunkSize > kMaxResponseBytes) {
            return std::nullopt;
        }
        decoded.append(body.substr(pos, chunkSize));
        pos += chunkSize;
        if (body.substr(pos, 2) != "\r\n") {
            return std::nullopt;
        }
        pos += 2;
    }
    return std::nullopt;
}

class ScopedFd {
public:
    explicit ScopedFd(int fd) : m_fd(fd) {}
    ~ScopedFd() {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
    }
    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;

    int Get() const { return m_fd; }

private:
    int m_fd = -1;
};

bool WaitForSocketEvent(int fd,
                        short events,
                        const std::chrono::steady_clock::time_point& deadline,
                        const std::atomic<bool>* cancelFlag) {
    while (true) {
        if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) {
            return false;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            return false;
        }
        const auto remainingMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        const int sliceMs = static_cast<int>(std::min<long long>(remainingMs, kPollSliceMs));

        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = events;
        const int rc = ::poll(&pfd, 1, std::max(1, sliceMs));
        if (rc > 0) {
            return (pfd.revents & (events | POLLERR | POLLHUP)) != 0;
        }
        if (rc < 0 && errno != EINTR) {
            return false;
        }
    }
}

} // namespace

WebApiCommandFetcher::WebApiCommandFetcher(std::uint16_t port)
    : m_port(port == 0 ? kDefaultPort : port) {}

WebApiCommandFetcher::~WebApiCommandFetcher() {
    Stop();
}

void WebApiCommandFetcher::Start() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_worker.joinable()) {
        return;
    }
    m_stopping.store(false, std::memory_order_release);
    m_worker = std::thread(&WebApiCommandFetcher::WorkerLoop, this);
}

void WebApiCommandFetcher::Stop() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping.store(true, std::memory_order_release);
    }
    m_cv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void WebApiCommandFetcher::RequestRefresh() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_worker.joinable() && !m_stopping.load(std::memory_order_acquire)) {
            m_worker = std::thread(&WebApiCommandFetcher::WorkerLoop, this);
        }
        m_refreshRequested = true;
    }
    m_cv.notify_one();
}

std::optional<std::vector<CatalogEntry>> WebApiCommandFetcher::TakePendingCommands() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_pendingCommands.has_value()) {
        return std::nullopt;
    }
    auto result = std::move(*m_pendingCommands);
    m_pendingCommands.reset();
    return result;
}

std::uint16_t WebApiCommandFetcher::ParseWebServerPortFromArgs(
    const std::vector<std::string>& args) {
    constexpr std::string_view kFlag = "--web_server_port";
    constexpr std::string_view kFlagEq = "--web_server_port=";

    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg(args[i]);
        if (arg.starts_with(kFlagEq)) {
            if (const auto parsed = ParsePortValue(arg.substr(kFlagEq.size()))) {
                return *parsed;
            }
        } else if (arg == kFlag && i + 1 < args.size()) {
            if (const auto parsed = ParsePortValue(args[i + 1])) {
                return *parsed;
            }
        }
    }
    return kDefaultPort;
}

std::uint16_t WebApiCommandFetcher::DetectWebApiPort() {
    std::ifstream in("/proc/self/cmdline", std::ios::binary);
    if (!in.is_open()) {
        return kDefaultPort;
    }
    std::vector<std::string> args;
    std::string token;
    while (std::getline(in, token, '\0')) {
        if (!token.empty()) {
            args.push_back(std::move(token));
        }
    }
    return ParseWebServerPortFromArgs(args);
}

std::optional<std::string> WebApiCommandFetcher::ParseHttpResponseBody(
    std::string_view rawResponse) {
    const std::size_t headerEnd = rawResponse.find("\r\n\r\n");
    if (headerEnd == std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view headerBlock = rawResponse.substr(0, headerEnd);
    const std::size_t statusEnd = headerBlock.find("\r\n");
    const std::string_view statusLine = (statusEnd == std::string_view::npos)
        ? headerBlock
        : headerBlock.substr(0, statusEnd);

    // Expect "HTTP/1.x 200 ..."
    const std::size_t firstSpace = statusLine.find(' ');
    if (firstSpace == std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view rest = statusLine.substr(firstSpace + 1);
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    if (!rest.starts_with("200")) {
        return std::nullopt;
    }

    const std::string_view body = rawResponse.substr(headerEnd + 4);
    const std::string lowerHeaders = ToLowerAscii(headerBlock);
    if (lowerHeaders.find("transfer-encoding:") != std::string::npos &&
        lowerHeaders.find("chunked") != std::string::npos) {
        return DecodeChunkedBody(body);
    }

    return std::string(body);
}

std::optional<std::vector<CatalogEntry>> WebApiCommandFetcher::ParseCommandsJson(
    std::string_view jsonText) {
    const auto parsed = nlohmann::json::parse(jsonText.begin(), jsonText.end(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return std::nullopt;
    }

    const auto dataIt = parsed.find("data");
    if (dataIt == parsed.end() || !dataIt->is_array()) {
        return std::nullopt;
    }

    std::vector<CatalogEntry> entries;
    entries.reserve(dataIt->size());

    for (const auto& item : *dataIt) {
        if (!item.is_object()) {
            continue;
        }
        const auto nameIt = item.find("name");
        if (nameIt == item.end() || !nameIt->is_string()) {
            continue;
        }
        const std::string cmdPath = nameIt->get<std::string>();
        if (cmdPath.empty()) {
            continue;
        }

        std::string desc;
        const auto descIt = item.find("description");
        if (descIt != item.end() && descIt->is_string()) {
            desc = descIt->get<std::string>();
        }

        entries.push_back(CatalogEntry{
            .path = cmdPath,
            .type = "command",
            .description = std::move(desc),
            .writable = true,
        });
    }

    return entries;
}

std::optional<std::vector<CatalogEntry>> WebApiCommandFetcher::FetchCommandsSync(
    std::uint16_t port,
    const std::atomic<bool>* cancelFlag,
    int timeoutMs) {
    if (port == 0) {
        return std::nullopt;
    }

    const ScopedFd sock(::socket(AF_INET, SOCK_STREAM, 0));
    if (sock.Get() < 0) {
        return std::nullopt;
    }

    const int flags = ::fcntl(sock.Get(), F_GETFL, 0);
    if (flags < 0 || ::fcntl(sock.Get(), F_SETFL, flags | O_NONBLOCK) < 0) {
        return std::nullopt;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) != 1) {
        return std::nullopt;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

    const int connectRc = ::connect(sock.Get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if (connectRc < 0) {
        if (errno != EINPROGRESS) {
            return std::nullopt;
        }
        if (!WaitForSocketEvent(sock.Get(), POLLOUT, deadline, cancelFlag)) {
            return std::nullopt;
        }
        int soError = 0;
        socklen_t len = sizeof(soError);
        if (::getsockopt(sock.Get(), SOL_SOCKET, SO_ERROR, &soError, &len) < 0 || soError != 0) {
            return std::nullopt;
        }
    }

    const std::string request =
        "GET /api/v2/commands HTTP/1.1\r\n"
        "Host: localhost:" + std::to_string(port) + "\r\n"
        "Accept: application/json\r\n"
        "Connection: close\r\n"
        "\r\n";

    std::size_t totalSent = 0;
    while (totalSent < request.size()) {
        if (!WaitForSocketEvent(sock.Get(), POLLOUT, deadline, cancelFlag)) {
            return std::nullopt;
        }
        const ssize_t sent = ::send(sock.Get(),
                                    request.data() + totalSent,
                                    request.size() - totalSent,
                                    MSG_NOSIGNAL);
        if (sent > 0) {
            totalSent += static_cast<std::size_t>(sent);
        } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            continue;
        } else {
            return std::nullopt;
        }
    }

    std::string rawResponse;
    rawResponse.reserve(64u * 1024u);
    char buf[8192];

    while (true) {
        if (!WaitForSocketEvent(sock.Get(), POLLIN, deadline, cancelFlag)) {
            return std::nullopt;
        }
        const ssize_t received = ::recv(sock.Get(), buf, sizeof(buf), 0);
        if (received > 0) {
            if (rawResponse.size() + static_cast<std::size_t>(received) > kMaxResponseBytes) {
                return std::nullopt;
            }
            rawResponse.append(buf, static_cast<std::size_t>(received));
        } else if (received == 0) {
            break;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            continue;
        } else {
            return std::nullopt;
        }
    }

    const auto body = ParseHttpResponseBody(rawResponse);
    if (!body.has_value()) {
        return std::nullopt;
    }
    return ParseCommandsJson(*body);
}

void WebApiCommandFetcher::WorkerLoop() {
    while (true) {
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this]() {
                return m_stopping.load(std::memory_order_acquire) || m_refreshRequested;
            });
            if (m_stopping.load(std::memory_order_acquire)) {
                break;
            }
            m_refreshRequested = false;
        }

        auto fetched = FetchCommandsSync(m_port, &m_stopping);
        if (fetched.has_value() && !fetched->empty()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_pendingCommands = std::move(*fetched);
        }
    }
}

} // namespace x52::catalog
