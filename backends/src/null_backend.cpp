#include "eqx/backends/audio_backend.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

namespace eqx::backends {

void NullDeviceControl::setConnected(const std::string& deviceId, bool connected) {
    std::lock_guard lock(mutex_);
    std::erase(disconnected_, deviceId);
    if (!connected)
        disconnected_.push_back(deviceId);
}

bool NullDeviceControl::isConnected(const std::string& deviceId) const {
    std::lock_guard lock(mutex_);
    return std::find(disconnected_.begin(), disconnected_.end(), deviceId) == disconnected_.end();
}

namespace {

const std::vector<DeviceInfo>& nullDevices() {
    static const std::vector<DeviceInfo> devices = {
        {"null:render:0", "Null Output A", Direction::Render, true, 2, 48000.0},
        {"null:render:1", "Null Output B", Direction::Render, false, 2, 48000.0},
        {"null:render:2", "Null Output 44k", Direction::Render, false, 2, 44100.0},
        {"null:capture:0", "Null Input (1 kHz)", Direction::Capture, true, 2, 48000.0},
        {"null:render:3", "Null 5.1 96k", Direction::Render, false, 6, 96000.0},
        {"null:render:4", "Null Drift +1000 ppm", Direction::Render, false, 2, 48000.0},
    };
    return devices;
}

// Real devices never run at exactly their nominal rate. This one consumes audio
// 0.1 % faster than it claims, to exercise clock-drift correction.
double clockFactor(const std::string& id) { return id == "null:render:4" ? 1.001 : 1.0; }

const DeviceInfo* findDevice(const std::string& id) {
    for (const auto& d : nullDevices()) {
        if (d.id == id)
            return &d;
    }
    return nullptr;
}

// Calls the callback every 10 ms from its own thread, like a real device.
// (The connection check locks a mutex: acceptable for a test backend only.)
class NullStream final : public AudioStream {
public:
    NullStream(const DeviceInfo& device, bool generateTone, RenderCallback render,
               CaptureCallback capture, std::shared_ptr<NullDeviceControl> control)
        : deviceId_(device.id), generateTone_(generateTone), render_(std::move(render)),
          capture_(std::move(capture)), control_(std::move(control)) {
        format_.sampleRate = device.sampleRate;
        format_.channels = device.channels;
        format_.bufferFrames = static_cast<int>(device.sampleRate / 100.0);
        format_.periodFrames = format_.bufferFrames;
        format_.latencyFrames = format_.bufferFrames;
        buffer_.setSize(format_.channels, format_.bufferFrames);
    }

    ~NullStream() override { stop(); }

    bool start() override {
        if (running_.exchange(true))
            return true;
        if (thread_.joinable())
            thread_.join(); // previous run ended on its own
        thread_ = std::thread([this] { run(); });
        return true;
    }

    void stop() override {
        running_.store(false);
        if (thread_.joinable()) // also joins a thread that ended on its own
            thread_.join();
    }

    bool isRunning() const override { return running_.load(); }
    StreamFormat format() const override { return format_; }

    std::string lastError() const override {
        std::lock_guard lock(errorMutex_);
        return lastError_;
    }

private:
    void run() {
#ifdef _WIN32
        // 1 ms timer resolution while streaming, like real audio apps; the default
        // ~15.6 ms granularity would make these virtual devices far jitterier than
        // real hardware.
        timeBeginPeriod(1);
        struct TimerPeriodGuard {
            ~TimerPeriodGuard() { timeEndPeriod(1); }
        } guard;
#endif
        using clock = std::chrono::steady_clock;
        auto next = clock::now();
        const auto period = std::chrono::duration_cast<clock::duration>(
            std::chrono::duration<double, std::micro>(10000.0 / clockFactor(deviceId_)));
        const double increment = 2.0 * dsp::kPi * 1000.0 / format_.sampleRate;

        while (running_.load()) {
            if (control_ && !control_->isConnected(deviceId_)) {
                {
                    std::lock_guard lock(errorMutex_);
                    lastError_ = "dispositivo removido ou desativado";
                }
                running_.store(false);
                return;
            }

            dsp::AudioBlock block = buffer_.block();
            if (render_) {
                block.clear();
                render_(block);
            } else {
                for (int i = 0; i < block.numSamples(); ++i) {
                    const float s = generateTone_ ? 0.5f * static_cast<float>(std::sin(phase_)) : 0.0f;
                    phase_ = std::fmod(phase_ + increment, 2.0 * dsp::kPi);
                    for (int c = 0; c < block.numChannels(); ++c)
                        block.channel(c)[i] = s;
                }
                capture_(block);
            }
            next += period;
            std::this_thread::sleep_until(next);
        }
    }

    std::string deviceId_;
    bool generateTone_;
    RenderCallback render_;
    CaptureCallback capture_;
    std::shared_ptr<NullDeviceControl> control_;
    StreamFormat format_;
    dsp::AudioBuffer buffer_;
    double phase_ = 0.0;
    std::atomic<bool> running_{false};
    std::thread thread_;
    mutable std::mutex errorMutex_;
    std::string lastError_;
};

class NullBackend final : public AudioBackend {
public:
    explicit NullBackend(std::shared_ptr<NullDeviceControl> control) : control_(std::move(control)) {}

    std::string_view name() const override { return "null"; }

    std::vector<DeviceInfo> devices() override {
        std::vector<DeviceInfo> result;
        for (const auto& d : nullDevices())
            if (connected(d.id))
                result.push_back(d);
        return result;
    }

    std::unique_ptr<AudioStream> openRender(const std::string& deviceId, RenderCallback callback,
                                            std::string& error) override {
        const DeviceInfo* device = findDevice(deviceId);
        if (device == nullptr || device->direction != Direction::Render || !connected(deviceId)) {
            error = std::format("dispositivo de saida indisponivel: {}", deviceId);
            return nullptr;
        }
        return std::make_unique<NullStream>(*device, false, std::move(callback), nullptr, control_);
    }

    std::unique_ptr<AudioStream> openCapture(const std::string& deviceId, bool loopback,
                                             CaptureCallback callback,
                                             std::string& error) override {
        const DeviceInfo* device = findDevice(deviceId);
        const Direction expected = loopback ? Direction::Render : Direction::Capture;
        if (device == nullptr || device->direction != expected || !connected(deviceId)) {
            error = std::format("dispositivo de captura indisponivel: {}", deviceId);
            return nullptr;
        }
        return std::make_unique<NullStream>(*device, !loopback, nullptr, std::move(callback),
                                            control_);
    }

    // Simulated programs: pid 4242 plays a 1 kHz tone (like null:capture:0).
    std::vector<AudioApplication> applications() override {
        return {{4242, "NullPlayer.exe", "Null Player - Musica", true},
                {4343, "NullEditor.exe", "Null Editor", false}};
    }

    std::unique_ptr<AudioStream> openProcessCapture(std::uint32_t processId, bool includeTree,
                                                    CaptureCallback callback,
                                                    std::string& error) override {
        if (includeTree && processId != 4242 && processId != 4343) {
            error = std::format("programa nao encontrado (pid {})", processId);
            return nullptr;
        }
        static const DeviceInfo process{"null:process", "Null process", Direction::Capture, false, 2, 48000.0};
        // "system" (exclude tree) and the player produce the tone; the editor is silent.
        const bool tone = !includeTree || processId == 4242;
        return std::make_unique<NullStream>(process, tone, nullptr, std::move(callback), nullptr);
    }

private:
    bool connected(const std::string& id) const { return !control_ || control_->isConnected(id); }

    std::shared_ptr<NullDeviceControl> control_;
};

} // namespace

std::unique_ptr<AudioBackend> createNullBackend(std::shared_ptr<NullDeviceControl> control) {
    return std::make_unique<NullBackend>(std::move(control));
}

} // namespace eqx::backends
