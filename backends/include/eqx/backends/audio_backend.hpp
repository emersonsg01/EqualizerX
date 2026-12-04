#pragma once

// Platform audio backend abstraction (spec 2 / 9): device discovery and
// capture/render streams. Implementations: WASAPI (Windows), Null (tests and
// platforms whose native backend is not written yet).

#include "eqx/dsp/audio_block.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace eqx::backends {

enum class Direction { Render, Capture };

[[nodiscard]] constexpr std::string_view toString(Direction d) noexcept {
    return d == Direction::Render ? "render" : "capture";
}

struct DeviceInfo {
    std::string id;   // persistent native identifier
    std::string name; // friendly name shown to the user
    Direction direction = Direction::Render;
    bool isDefault = false;
    int channels = 0;
    double sampleRate = 0.0;
};

struct StreamFormat {
    double sampleRate = 0.0;
    int channels = 0;
    int bufferFrames = 0;  // maximum frames per callback (device buffer size)
    int periodFrames = 0;  // typical frames per callback (device period)
    int latencyFrames = 0; // device-reported latency of the stream (driver + buffer),
                           // excluding what the device itself adds (Bluetooth, TV processing)
};

// A program that plays (or could play) audio, for per-application capture.
struct AudioApplication {
    std::uint32_t processId = 0;
    std::string processName; // e.g. "chrome.exe"
    std::string windowTitle; // main window title, if any
    bool playing = false;    // has an active audio session right now
};

// Called on the stream's real-time thread: no allocation, locks or I/O.
using RenderCallback = std::function<void(dsp::AudioBlock& output)>;
using CaptureCallback = std::function<void(const dsp::AudioBlock& input)>;

class AudioStream {
public:
    virtual ~AudioStream() = default;

    // The stream is opened (format known) but silent until start().
    virtual bool start() = 0;
    virtual void stop() = 0;
    [[nodiscard]] virtual bool isRunning() const = 0;
    [[nodiscard]] virtual StreamFormat format() const = 0;
    // Non-empty after a runtime failure such as device removal.
    [[nodiscard]] virtual std::string lastError() const = 0;
};

class AudioBackend {
public:
    virtual ~AudioBackend() = default;

    [[nodiscard]] virtual std::string_view name() const = 0;
    [[nodiscard]] virtual std::vector<DeviceInfo> devices() = 0;

    [[nodiscard]] virtual std::unique_ptr<AudioStream>
    openRender(const std::string& deviceId, RenderCallback callback, std::string& error) = 0;

    // loopback = record what a render device is playing (deviceId is a render device).
    [[nodiscard]] virtual std::unique_ptr<AudioStream>
    openCapture(const std::string& deviceId, bool loopback, CaptureCallback callback,
                std::string& error) = 0;

    // Programs with audio sessions and visible windows (for choosing a source).
    [[nodiscard]] virtual std::vector<AudioApplication> applications() { return {}; }

    // Captures the audio a process tree plays, on whatever device it plays to.
    // includeTree = true: only that process and its children.
    // includeTree = false: every process EXCEPT that tree (e.g. "all system audio
    // but the EqualizerX itself").
    [[nodiscard]] virtual std::unique_ptr<AudioStream>
    openProcessCapture(std::uint32_t processId, bool includeTree, CaptureCallback callback,
                       std::string& error) {
        (void)processId, (void)includeTree, (void)callback;
        error = "captura por programa nao suportada neste sistema";
        return nullptr;
    }
};

// Native backend for this platform (WASAPI on Windows). Falls back to Null.
[[nodiscard]] std::unique_ptr<AudioBackend> createSystemBackend();

// Lets tests unplug and re-plug null devices. A disconnected device vanishes
// from devices(), its running streams fail and it cannot be opened.
class NullDeviceControl {
public:
    void setConnected(const std::string& deviceId, bool connected);
    [[nodiscard]] bool isConnected(const std::string& deviceId) const;

private:
    mutable std::mutex mutex_;
    std::vector<std::string> disconnected_;
};

// Virtual devices driven by timers. Devices (in this order):
//   0 null:render:0 / 1 null:render:1 (48 kHz stereo), 2 null:render:2 (44.1 kHz stereo),
//   3 null:capture:0 (48 kHz stereo, produces a 1 kHz sine at -6 dBFS),
//   4 null:render:3 (96 kHz 5.1), 5 null:render:4 (48 kHz stereo whose clock runs
//   0.1 % fast, to exercise drift correction).
[[nodiscard]] std::unique_ptr<AudioBackend>
createNullBackend(std::shared_ptr<NullDeviceControl> control = nullptr);

} // namespace eqx::backends
