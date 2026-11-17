#pragma once

#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/local_server.hpp"

#include <atomic>
#include <chrono>
#include <string>
#include <string_view>

namespace eqx::service {

// EqualizerX background service. Owns the control endpoint (and, from phase
// 02 on, the audio engine). Keeps running while UI clients come and go.
class Service {
public:
    explicit Service(std::string endpointName = std::string(ipc::kServiceEndpoint));

    [[nodiscard]] ipc::StartResult start();
    void stop();

    // True after a client sent SHUTDOWN; the owner should then call stop().
    [[nodiscard]] bool shutdownRequested() const noexcept { return shutdownRequested_.load(); }

    // Handles one control command. Thread-safe.
    [[nodiscard]] std::string handleCommand(std::string_view line);

    [[nodiscard]] const std::string& endpointName() const noexcept { return server_.name(); }

private:
    std::chrono::steady_clock::time_point startedAt_;
    std::atomic<bool> shutdownRequested_{false};
    ipc::LocalServer server_;
};

} // namespace eqx::service
