#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace eqx::ipc {

// Blocking client for LocalServer. Not thread-safe; use one per thread.
class LocalClient {
public:
    LocalClient();
    ~LocalClient();

    LocalClient(const LocalClient&) = delete;
    LocalClient& operator=(const LocalClient&) = delete;

    // Retries until the endpoint accepts the connection or the timeout expires.
    [[nodiscard]] bool connect(std::string_view name,
                               std::chrono::milliseconds timeout = std::chrono::milliseconds{1000});
    void disconnect() noexcept;
    [[nodiscard]] bool isConnected() const noexcept;

    // Sends one request line and waits for one response line. On timeout or
    // I/O failure the connection is closed and std::nullopt is returned.
    [[nodiscard]] std::optional<std::string>
    request(std::string_view line,
            std::chrono::milliseconds timeout = std::chrono::milliseconds{2000});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace eqx::ipc
