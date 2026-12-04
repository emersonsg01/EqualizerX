#pragma once

#include "eqx/audio/device_chain.hpp"
#include "eqx/audio/settings_store.hpp"
#include "eqx/backends/audio_backend.hpp"
#include "eqx/media/player.hpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>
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
//   click:<bpm>        metronome clicks, simultaneous on every output (for lining
//                      outputs up by ear with each device's sync.delay)
//   capture:<device>   microphone / line input
//   loopback:<device>  what a render device is playing
//   system             every program's audio except the EqualizerX itself
//   app:<pid|exe|title> one program (and its child processes), e.g. app:spotify.exe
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
        double sourceRate = 0.0; // rate this output converts from (device sources)
        int sourceChannels = 0;
        double driftPpm = 0.0;   // clock-drift correction currently applied
        double fillErrorMs = 0.0; // smoothed buffer level minus its target
        double syncDelayMs = 0.0; // per-device alignment delay (sync.delay)
        double latencyMs = 0.0;   // estimated latency the EqualizerX path adds, incl. syncDelayMs
        float outputGainDb = 0.0f; // device volume (output.gain)
        bool outputMute = false;
        std::vector<float> channelGainDb; // channels.ch<N>.gain, one per device channel (max 8)
        std::vector<bool> channelMute;
        std::vector<float> peakDb;
        bool running = false;
        std::string error;
    };

    struct RouteStatus {
        bool active = false;
        float masterGainDb = 0.0f; // reported even without a route
        bool masterMute = false;
        std::string source;
        std::string sourceName; // human-readable (device, program or "Sistema")
        bool sourceConnected = true;
        std::string sourceError;
        std::uint64_t sourceFrames = 0;  // captured so far (device sources)
        // click source: beat k leaves the EqualizerX at clickStartNs + k * 60/clickBpm s
        // (steady clock, nanoseconds; QPC-based and shared by all processes on Windows).
        std::int64_t clickStartNs = 0;
        int clickBpm = 0;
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

    // Programs that play audio or own a window (sources "app:<pid|exe>").
    [[nodiscard]] std::vector<backends::AudioApplication> applications();

    bool startRoute(const std::string& source, const std::vector<std::string>& outputs,
                    std::string& error);
    void stopRoute();
    [[nodiscard]] RouteStatus routeStatus();

    // deviceRef as above, "all" for every render device, or "master" for the
    // engine-wide volume ("gain" in dB, -60..+12, and "mute").
    bool setParameter(const std::string& deviceRef, std::string_view path, float value,
                      std::string& error);
    [[nodiscard]] std::optional<float> getParameter(const std::string& deviceRef,
                                                    std::string_view path, std::string& error);
    [[nodiscard]] std::vector<DeviceChain::ParameterInfo> describeParameters(
        const std::string& deviceRef, std::string& error);

    // Persistence (spec section 14). Loads device profiles, master and the last
    // route from `path`, then saves every change (debounced ~1 s, and on exit).
    bool enablePersistence(const std::filesystem::path& path, std::string& error);
    // Restarts the route that was playing when the settings were last saved.
    bool restoreSavedRoute(std::string& error);

    // Acoustic latency of one output measured through a microphone (~2.5 s,
    // blocking). Values are relative: compare outputs measured with the same
    // microphone. Refused while a route is playing (it would mask the probe).
    // ---- Plug-ins (VST3 inserts "plugin1" / "plugin2" of each device chain)
    struct PluginSlotStatus {
        std::string slot;
        bool enabled = true;
        float mix = 1.0f;
        plugins::PluginSlot::Info info;
    };
    // Cached after the first scan; rescan = look at the folders again.
    [[nodiscard]] std::vector<plugins::PluginDescription> plugins(bool rescan, std::vector<std::string>& errors);
    bool loadPlugin(const std::string& deviceRef, const std::string& slot, const std::string& path,
                    const std::string& cid, std::string& error);
    bool unloadPlugin(const std::string& deviceRef, const std::string& slot, std::string& error);
    bool openPluginEditor(const std::string& deviceRef, const std::string& slot, std::string& error);
    [[nodiscard]] std::optional<std::vector<PluginSlotStatus>> pluginStatus(const std::string& deviceRef,
                                                                            std::string& error);

    // What a device is playing right now (after all processing), for the visualizer.
    [[nodiscard]] std::optional<dsp::SpectrumTap::Snapshot> spectrum(const std::string& deviceRef, std::string& error);

    // ---- Tesseract Player: its music is the route source "player".
    [[nodiscard]] media::Player& player() noexcept { return player_; }
    // Plays (index -1 = resume), switching the route source to the player first
    // if needed (same outputs; the default output if no route is active).
    bool playerPlay(int index, std::string& error);
    // Puts back the source the route had before the player took over.
    bool playerRelease(std::string& error);

    // ---- Presets (named sound profiles: effects, EQ and plug-ins; not volumes or sync)
    [[nodiscard]] std::vector<std::string> presetNames();
    bool savePreset(const std::string& deviceRef, const std::string& name, std::string& error);
    bool applyPreset(const std::string& deviceRef, const std::string& name, std::string& error);
    bool deletePreset(const std::string& name, std::string& error);
    [[nodiscard]] std::optional<std::string> exportPreset(const std::string& name, std::string& error);
    bool importPreset(const std::string& name, const std::string& text, std::string& error);

    [[nodiscard]] std::optional<double> measureLatency(const std::string& outputRef,
                                                       const std::string& microphoneRef,
                                                       std::string& error, double* confidence = nullptr);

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
    static void configureConversion(Output& output, const backends::StreamFormat& capture);
    std::unique_ptr<backends::AudioStream> openSourceStream(Route& route, std::string& error);
    std::optional<backends::AudioApplication> resolveApplication(const std::string& ref, std::string& error);
    void ensureDevices();
    std::optional<backends::DeviceInfo> resolve(const std::string& ref, backends::Direction direction,
                                                std::string& error);
    DeviceChain& chainFor(const std::string& deviceId);
    DeviceChain* chainForRef(const std::string& deviceRef, std::string& error);
    void applyPluginsLocked(DeviceChain& chain, const std::map<std::string, SavedPlugin>& plugins);
    void supervisePlugins(std::unique_lock<std::mutex>& lock);

    std::mutex mutex_;
    std::unique_ptr<backends::AudioBackend> backend_;
    std::vector<backends::DeviceInfo> devices_;
    std::map<std::string, std::unique_ptr<DeviceChain>> chains_;
    std::unique_ptr<Route> route_;

    void markDirtyLocked();
    void saveSettingsLocked();

    // Persistence state (under mutex_)
    bool persistence_ = false;
    std::filesystem::path settingsPath_;
    bool dirty_ = false;
    std::chrono::steady_clock::time_point lastChange_{};
    SavedRoute savedRoute_;
    std::map<std::string, std::string> knownNames_; // device id -> last friendly name
    std::map<std::string, Preset> presets_;
    media::Player player_;
    std::string sourceBeforePlayer_;
    std::vector<plugins::PluginDescription> pluginCache_;
    bool pluginsScanned_ = false;
    std::map<const plugins::PluginSlot*, std::string> pluginStates_; // last seen state (change detection)
    int pluginStateTick_ = 0;

    // Master volume ("master.gain" dB, "master.mute"), applied by every output.
    float masterGainDb_ = 0.0f;
    bool masterMute_ = false;
    std::atomic<float> masterLinear_{1.0f};

    std::condition_variable supervisorCv_;
    bool stopSupervisor_ = false;
    std::thread supervisor_;
};

} // namespace eqx::audio
