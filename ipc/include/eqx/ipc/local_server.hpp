#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace eqx::ipc {

// Called for every request line; the returned string is sent back as one line.
// Invoked concurrently from one thread per client, so it must be thread-safe.
// It must NOT call LocalServer::stop() (that would join its own thread).
using RequestHandler = std::function<std::string(std::string_view request)>;

enum class StartResult { Ok, AlreadyRunning, Error };

// Local (same machine) line-based request/response server.
// Windows: named pipe. POSIX: Unix domain socket.
class LocalServer {
public:
    LocalServer(std::string name, RequestHandler handler);
    ~LocalServer();

    LocalServer(const LocalServer&) = delete;
    LocalServer& operator=(const LocalServer&) = delete;

    [[nodiscard]] StartResult start();
    void stop();

    [[nodiscard]] bool isRunning() const noexcept;
    [[nodiscard]] std::size_t clientCount() const noexcept;
    [[nodiscard]] const std::string& name() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace eqx::ipc
