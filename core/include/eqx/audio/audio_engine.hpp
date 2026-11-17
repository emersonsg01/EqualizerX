#pragma once

#include "eqx/audio/device_chain.hpp"
#include "eqx/backends/audio_backend.hpp"

#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace eqx::audio {

// Audio Engine (spec CORE-001). Owns the backend, one persistent DeviceChain
// per device, and the active route: one source played simultaneously on
// several outputs, each with its own independent processing.
//
// Sources:
//   tone:<hz>          test tone generated per output (-12 dBFS)
//   capture:<device>   microphone / line input
//   loopback:<device>  what a render device is playing
// <device> may be a device id, its index in devices(), "default" or a unique
// part of its name.
//
// Recovery (spec 5.2 / CORE-010): a supervisor checks the route every 500 ms.
// When a device disappears only its stream stops (the other outputs keep
// playing); when it comes back it is reopened with the same chain and settings.
//
// Control methods are thread-safe (serialized by a mutex); audio threads never lock.
class AudioEngine {
public:
    struct OutputStatus {
        std::string deviceId;
        std::string deviceName;
        double sampleRate = 0.0;
        int channels = 0;
        std::uint64_t frames = 0;
        std::uint64_t underruns = 0;
        std::uint64_t overruns = 0;
        double bufferMs = 0.0; // adaptive capture->render buffering (device sources)
        std::vector<float> peakDb;
        bool running = false;
        std::string error;
    };

    struct RouteStatus {
        bool active = false;
        std::string source;
        bool sourceConnected = true;
        std::string sourceError;
        std::uint64_t sourceFrames = 0;  // captured so far (device sources)
        std::vector<float> sourcePeakDb; // input level before any processing
        std::vector<OutputStatus> outputs;
    };

    explicit AudioEngine(std::unique_ptr<backends::AudioBackend> backend);
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    [[nodiscard]] std::string_view backendName() const;

    // Re-enumerates devices.
    [[nodiscard]] std::vector<backends::DeviceInfo> devices();

    bool startRoute(const std::string& source, const std::vector<std::string>& outputs,
                    std::string& error);
    void stopRoute();
    [[nodiscard]] RouteStatus routeStatus();

    // deviceRef as above, or "all" for every render device.
    bool setParameter(const std::string& deviceRef, std::string_view path, float value,
                      std::string& error);
    [[nodiscard]] std::optional<float> getParameter(const std::string& deviceRef,
                                                    std::string_view path, std::string& error);
    [[nodiscard]] std::vector<DeviceChain::ParameterInfo> describeParameters(
        const std::string& deviceRef, std::string& error);

private:
    struct Source;
    struct Output;
    struct Route;

    static void renderOutput(Output& output, const Source& source, dsp::AudioBlock& block) noexcept;
    static void distributeCapture(Route& route, const dsp::AudioBlock& block) noexcept;

    void stopRouteLocked();
    void superviseLocked();
    void recoverCaptureLocked();
    void recoverOutputLocked(Output& output);
    void ensureDevices();
    std::optional<backends::DeviceInfo> resolve(const std::string& ref, backends::Direction direction,
                                                std::string& error);
    DeviceChain& chainFor(const std::string& deviceId);

    std::mutex mutex_;
    std::unique_ptr<backends::AudioBackend> backend_;
    std::vector<backends::DeviceInfo> devices_;
    std::map<std::string, std::unique_ptr<DeviceChain>> chains_;
    std::unique_ptr<Route> route_;

    std::condition_variable supervisorCv_;
    bool stopSupervisor_ = false;
    std::thread supervisor_;
};

} // namespace eqx::audio
