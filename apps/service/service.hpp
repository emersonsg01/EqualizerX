#pragma once

#include "eqx/audio/audio_engine.hpp"
#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/local_server.hpp"
#include "remote_server.hpp"

#include <atomic>
#include <filesystem>
#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace eqx::service {

// EqualizerX background service: owns the audio engine and the control
// endpoint. Keeps running while UI clients come and go.
class Service {
public:
    // backend == nullptr selects the platform's native backend.
    explicit Service(std::string endpointName = std::string(ipc::kServiceEndpoint),
                     std::unique_ptr<backends::AudioBackend> backend = nullptr);

    [[nodiscard]] ipc::StartResult start();
    void stop();

    // True after a client sent SHUTDOWN; the owner should then call stop().
    [[nodiscard]] bool shutdownRequested() const noexcept { return shutdownRequested_.load(); }

    // Handles one control command (see documentation/ipc-protocol.md). Thread-safe.
    [[nodiscard]] std::string handleCommand(std::string_view line);

    [[nodiscard]] const std::string& endpointName() const noexcept { return server_.name(); }
    [[nodiscard]] audio::AudioEngine& engine() noexcept { return engine_; }

    // Network remote control (off until enabled with REMOTE ENABLE on); config in configFile.
    void enableRemote(const std::filesystem::path& configFile);

private:
    std::string commandStatus();
    std::string commandDevices(bool json);
    std::string commandRoute(const std::vector<std::string_view>& args);
    std::string commandSet(const std::vector<std::string_view>& args);
    std::string commandGet(const std::vector<std::string_view>& args);
    std::string commandParams(const std::vector<std::string_view>& args);
    std::string commandPlugins(const std::vector<std::string_view>& args);
    std::string commandPlugin(std::string_view line, const std::vector<std::string_view>& args);
    std::string commandPreset(std::string_view line, const std::vector<std::string_view>& args);
    std::string commandPlayer(std::string_view line, const std::vector<std::string_view>& args);
    std::string commandRemote(const std::vector<std::string_view>& args);

    std::chrono::steady_clock::time_point startedAt_;
    std::atomic<bool> shutdownRequested_{false};
    audio::AudioEngine engine_;
    ipc::LocalServer server_;
    std::unique_ptr<RemoteServer> remote_;
};

} // namespace eqx::service
