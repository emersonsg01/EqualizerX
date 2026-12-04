#include "eqx/audio/audio_engine.hpp"

#include "eqx/audio/latency_probe.hpp"
#include "eqx/audio/spsc_ring_buffer.hpp"
#include "eqx/common/log.hpp"
#include "eqx/dsp/channel_mapper.hpp"
#include "eqx/dsp/math.hpp"
#include "eqx/dsp/resampler.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <set>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace eqx::audio {
namespace {

using backends::DeviceInfo;
using backends::Direction;

constexpr float kToneAmplitude = 0.25f;        // -12 dBFS
constexpr double kTargetLatencySeconds = 0.005; // initial jitter margin, and adaptive step
constexpr double kMaxLatencySeconds = 0.05;     // adaptive margin never exceeds this
constexpr std::uint64_t kJitterWindowCallbacks = 10; // ~100 ms at 10 ms periods
constexpr double kRingSeconds = 0.5;
// Drift control: PI loop on the ring fill error measured in seconds. The ring
// integrates the rate error, so the closed loop is s^2 + Kp*s + Ki = 0:
// Kp = 0.72, Ki = 0.16 -> natural frequency 0.4 rad/s, damping 0.9 (no
// oscillation, settles in ~10 s). The fill is smoothed over 0.5 s so the
// block-size sawtooth does not modulate the pitch. +-0.5 % covers any real
// crystal mismatch (typically < 0.01 %).
constexpr double kFillSmoothingSeconds = 0.5;
constexpr double kDriftKp = 0.72;
constexpr double kDriftKi = 0.16;
constexpr double kMaxRateAdjust = 0.005;

std::string toLower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

// "Fones de ouvido (3- H510-PRO Wireless headset)" -> "fones de ouvido (h510-pro wireless headset)":
// drops the "N- " instance prefix Windows adds per USB port, and ignores case.
std::string normalizedDeviceName(std::string_view name) {
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const bool atStart = i == 0 || name[i - 1] == '(' || name[i - 1] == ' ';
        if (atStart && std::isdigit(static_cast<unsigned char>(name[i]))) {
            std::size_t j = i;
            while (j < name.size() && std::isdigit(static_cast<unsigned char>(name[j])))
                ++j;
            if (j + 1 < name.size() && name[j] == '-' && name[j + 1] == ' ') {
                i = j + 1; // skip "N- "
                continue;
            }
        }
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(name[i]))));
    }
    return out;
}

std::uint32_t currentProcessId() {
#ifdef _WIN32
    return static_cast<std::uint32_t>(_getpid());
#else
    return static_cast<std::uint32_t>(getpid());
#endif
}

std::optional<int> parseInt(std::string_view text) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc() || ptr != text.data() + text.size())
        return std::nullopt;
    return value;
}

} // namespace

struct AudioEngine::Source {
    enum class Kind { Tone, Click, Capture, Loopback, System, Application, Player } kind = Kind::Tone;
    // Captured sources (as opposed to generated ones) go through ring + conversion.
    [[nodiscard]] bool isDevice() const noexcept { return kind != Kind::Tone && kind != Kind::Click; }
    [[nodiscard]] bool isProcess() const noexcept { return kind == Kind::System || kind == Kind::Application; }
    std::uint32_t processId = 0; // Application: target; System: the EqualizerX itself (excluded)
    std::string appName;         // Application: executable, to find it again after a restart
    int clickBpm = 60;
    std::int64_t startNs = 0; // click: shared time origin, so all outputs click together
    double toneHz = 440.0;
    DeviceInfo device; // Capture / Loopback
    std::string description;
};

struct AudioEngine::Output {
    DeviceInfo device;
    DeviceChain* chain = nullptr;
    const std::atomic<float>* masterGain = nullptr; // engine-wide volume (linear)
    std::unique_ptr<backends::AudioStream> stream;
    backends::StreamFormat format;

    // Device sources: capture thread -> this output's render thread, then
    // sample-rate conversion (ASRC) and channel mapping to this device's format.
    SpscRingBuffer ring;
    std::vector<float> readScratch; // source frames read from the ring (interleaved)
    std::vector<float> resampled;   // converted to the output rate, source channel count
    dsp::Resampler resampler;       // render thread only once started
    dsp::ChannelMapper mapper;
    int sourceChannels = 0;
    double sourceRate = 0.0;
    // Clock-drift control: the resampler ratio is nudged so the ring fill stays at
    // its target instead of dropping or repeating samples (render thread only).
    double fillAverage = 0.0;
    double driftIntegral = 0.0;
    std::atomic<double> rateAdjust{1.0};       // published for status
    std::atomic<double> fillPublished{0.0};    // smoothed fill minus reference, samples
    // When the capture thread last delivered a block (steady clock, ns). Lets the
    // render thread see the fill as a continuous ramp instead of 10 ms steps.
    std::atomic<std::int64_t> lastWriteNs{0};
    std::atomic<std::size_t> lastWriteSamples{0}; // size of the capture blocks
    // Samples buffered before playback (re)starts. Grows by fillStep (up to maxFill)
    // when underruns show the system needs more margin. Written by the render thread.
    std::atomic<std::size_t> targetFill{0};
    std::size_t fillStep = 0;
    std::size_t maxFill = 0;
    // Render thread only:
    std::size_t lastSeenWritten = 0;
    std::uint64_t callbackCount = 0;
    std::uint64_t underrunCallback = 0;
    bool growthPending = false;
    bool primed = false;

    double tonePhase = 0.0;          // render thread only
    std::int64_t clickPosition = -1; // render thread only: samples since the click origin

    // Recovery state (control side, under the engine mutex).
    bool disconnected = false;
    std::string lastError;

    std::atomic<std::uint64_t> frames{0};
    std::atomic<std::uint64_t> underruns{0};
    std::atomic<std::uint64_t> overruns{0};
};

struct AudioEngine::Route {
    Source source;
    std::vector<std::unique_ptr<Output>> outputs;
    std::unique_ptr<backends::AudioStream> capture;
    backends::StreamFormat captureFormat;
    std::vector<float> captureScratch;
    LevelMeter sourceMeter;                     // capture thread writes, status reads
    std::atomic<std::uint64_t> captureFrames{0};
    bool sourceDisconnected = false;
    std::string sourceError;

    // Stop every audio thread before any buffer they touch is destroyed.
    ~Route() {
        if (capture)
            capture->stop();
        for (auto& output : outputs)
            if (output->stream)
                output->stream->stop();
    }
};

namespace {

// Factory presets: a default chain plus a few changes, so applying one always
// sets the whole sound (and not just the parameters it mentions).
std::map<std::string, Preset> factoryPresets() {
    using Changes = std::vector<std::pair<std::string_view, double>>;
    const std::vector<std::pair<std::string, Changes>> recipes = {
        {"Plano (original)", {}},
        {"Graves reforçados", {{"bass_boost.enabled", 1}, {"bass_boost.gain", 6}, {"bass_boost.frequency", 90},
                               {"limiter.enabled", 1}}},
        {"Voz clara", {{"treble_enhancer.enabled", 1}, {"treble_enhancer.frequency", 3000}, {"treble_enhancer.mix", 0.25f},
                       {"compressor.enabled", 1}, {"compressor.threshold", -22}, {"compressor.ratio", 3},
                       {"compressor.makeup", 4}}},
        {"Noite (volume baixo)", {{"loudness.enabled", 1}, {"compressor.enabled", 1}, {"compressor.threshold", -30},
                                  {"compressor.ratio", 6}, {"compressor.makeup", 8}, {"limiter.enabled", 1},
                                  {"limiter.ceiling", -3}}},
        {"Fones 3D", {{"spatial.enabled", 1}, {"spatial.binaural", 1}, {"spatial.width", 30}, {"spatial.room", 0.25f}}},
        {"Cinema", {{"bass_enhancer.enabled", 1}, {"surround.enabled", 1}, {"compressor.enabled", 1},
                    {"compressor.threshold", -24}, {"compressor.ratio", 2.5f}, {"limiter.enabled", 1}}},
    };
    std::map<std::string, Preset> presets;
    for (const auto& [name, changes] : recipes) {
        DeviceChain chain;
        std::string ignored;
        for (const auto& [path, value] : changes)
            chain.setParameter(path, static_cast<float>(value), ignored);
        Preset preset;
        for (const auto& p : chain.describeParameters())
            if (DeviceChain::isSoundParameter(p.path))
                preset.parameters[p.path] = p.value;
        presets[name] = std::move(preset);
    }
    return presets;
}

} // namespace

AudioEngine::AudioEngine(std::unique_ptr<backends::AudioBackend> backend)
    : backend_(std::move(backend)), presets_(factoryPresets()) {
    supervisor_ = std::thread([this] {
        std::unique_lock lock(mutex_);
        while (!stopSupervisor_) {
            supervisorCv_.wait_for(lock, std::chrono::milliseconds(500),
                                   [this] { return stopSupervisor_; });
            if (stopSupervisor_)
                break;
            superviseLocked();
            supervisePlugins(lock);
            // Debounced save: ~1 s after the last change (a fader drag = one write).
            if (persistence_ && dirty_ && std::chrono::steady_clock::now() - lastChange_ >= std::chrono::seconds(1))
                saveSettingsLocked();
        }
    });
}

AudioEngine::~AudioEngine() {
    {
        std::lock_guard lock(mutex_);
        stopSupervisor_ = true;
    }
    supervisorCv_.notify_all();
    supervisor_.join();

    std::lock_guard lock(mutex_);
    if (persistence_ && dirty_)
        saveSettingsLocked();
    // Not stopRoute(): shutting down must keep the route marked as playing so it
    // comes back on the next start.
    stopRouteLocked();
}

void AudioEngine::markDirtyLocked() {
    dirty_ = true;
    lastChange_ = std::chrono::steady_clock::now();
}

void AudioEngine::saveSettingsLocked() {
    Settings settings;
    settings.masterGainDb = masterGainDb_;
    settings.masterMute = masterMute_;
    settings.route = savedRoute_;
    for (const auto& d : devices_)
        knownNames_[d.id] = d.name;
    for (auto& [id, chain] : chains_) {
        DeviceProfile profile;
        if (const auto name = knownNames_.find(id); name != knownNames_.end())
            profile.name = name->second;
        for (const auto& p : chain->describeParameters())
            profile.parameters[p.path] = p.value;
        for (auto* slot : chain->pluginSlots()) {
            const auto info = slot->info();
            if (!info.loaded)
                continue;
            const auto state = slot->saveState();
            profile.plugins[std::string(slot->id())] = {info.path, info.cid, info.name, state.value_or("")};
            if (state)
                pluginStates_[slot] = *state;
        }
        settings.devices[id] = std::move(profile);
    }
    settings.presets = presets_;
    std::string error;
    if (saveSettings(settings, settingsPath_, error))
        dirty_ = false;
    else
        log::error("Falha ao salvar as configuracoes: {}", error);
}

bool AudioEngine::enablePersistence(const std::filesystem::path& path, std::string& error) {
    std::lock_guard lock(mutex_);
    settingsPath_ = path;
    persistence_ = true;

    const auto loaded = loadSettings(path, error);
    if (!loaded) {
        if (!error.empty())
            log::error("{} (usando valores padrao)", error);
        return error.empty();
    }
    masterGainDb_ = loaded->masterGainDb;
    masterMute_ = loaded->masterMute;
    masterLinear_.store(masterMute_ ? 0.0f : dsp::dbToGain(masterGainDb_));
    std::string ignored;
    for (const auto& [id, profile] : loaded->devices) {
        knownNames_[id] = profile.name;
        DeviceChain& chain = chainFor(id); // kept even if the device is unplugged now
        for (const auto& [key, value] : profile.parameters)
            chain.setParameter(key, value, ignored);
        applyPluginsLocked(chain, profile.plugins);
    }
    savedRoute_ = loaded->route;
    if (!loaded->presets.empty())
        presets_ = loaded->presets;
    log::info("Configuracoes carregadas de {} ({} dispositivo(s))", path.string(), loaded->devices.size());
    return true;
}

bool AudioEngine::restoreSavedRoute(std::string& error) {
    SavedRoute route;
    std::vector<std::string> savedOutputs;
    {
        std::lock_guard lock(mutex_);
        route = savedRoute_;
        if (!route.active || route.source.empty() || route.outputs.empty())
            return false;
        // Play on the outputs that are here now: a headset that is switched off
        // must not cancel the whole route. A device whose id changed (another USB
        // port) is found again by name.
        devices_ = backend_->devices();
        std::vector<std::string> present;
        for (const auto& id : route.outputs) {
            const auto byId = std::find_if(devices_.begin(), devices_.end(), [&](const DeviceInfo& d) {
                return d.id == id && d.direction == Direction::Render;
            });
            if (byId != devices_.end()) {
                present.push_back(id);
                continue;
            }
            const auto known = knownNames_.find(id);
            const auto byName = known == knownNames_.end() ? devices_.end()
                : std::find_if(devices_.begin(), devices_.end(), [&](const DeviceInfo& d) {
                      return d.direction == Direction::Render &&
                             normalizedDeviceName(d.name) == normalizedDeviceName(known->second);
                  });
            if (byName != devices_.end()) {
                present.push_back(byName->id);
                log::info("Saida '{}' reencontrada pelo nome", byName->name);
            } else {
                log::warn("Saida ausente ao restaurar a rota: {}", known != knownNames_.end() ? known->second : id);
            }
        }
        if (present.empty()) {
            error = "nenhuma das saidas da rota salva esta conectada";
            log::warn("Nao foi possivel restaurar a rota {}: {}", route.source, error);
            return false;
        }
        savedOutputs = route.outputs;
        route.outputs = present;
    }
    if (!startRoute(route.source, route.outputs, error)) {
        log::warn("Nao foi possivel restaurar a rota {}: {}", route.source, error);
        return false;
    }
    {
        // Keep remembering the absent outputs for the next start.
        std::lock_guard lock(mutex_);
        for (const auto& id : savedOutputs)
            if (std::find(savedRoute_.outputs.begin(), savedRoute_.outputs.end(), id) == savedRoute_.outputs.end())
                savedRoute_.outputs.push_back(id);
    }
    log::info("Rota restaurada: {}", route.source);
    return true;
}

// Sets up rate conversion and channel mapping from the capture format to this
// output's format, plus the adaptive buffering targets (in source samples).
// Must run while the output's render thread is not running.
void AudioEngine::configureConversion(Output& o, const backends::StreamFormat& capture) {
    const auto& out = o.format;
    const int srcCh = std::max(capture.channels, 1);
    const int maxBlock = std::max(out.bufferFrames, 1);

    o.sourceChannels = srcCh;
    o.sourceRate = capture.sampleRate;
    o.resampler.prepare(srcCh, capture.sampleRate, out.sampleRate, maxBlock);
    o.mapper.configure(srcCh, out.channels);
    o.readScratch.assign(static_cast<std::size_t>(o.resampler.maxInputFrames(maxBlock)) *
                             static_cast<std::size_t>(srcCh), 0.0f);
    o.resampled.assign(static_cast<std::size_t>(maxBlock) * static_cast<std::size_t>(srcCh), 0.0f);

    // One render callback (in source frames, plus the converter's look-ahead) must
    // always be available even right before the next capture block lands, plus a
    // jitter margin. Anything more is pure added latency (heard as echo against
    // the source device).
    // Sized from the device *periods* (what each callback really moves, ~10 ms), not
    // the full device buffers (~22 ms): the buffers only matter on rare hiccups,
    // which the adaptive margin absorbs.
    const auto marginFrames = static_cast<std::size_t>(capture.sampleRate * kTargetLatencySeconds);
    const int renderPeriod = out.periodFrames > 0 ? out.periodFrames : maxBlock;
    const auto renderBlockInSource =
        static_cast<std::size_t>(std::ceil(renderPeriod * capture.sampleRate / out.sampleRate)) +
        static_cast<std::size_t>(dsp::Resampler::kHalfTaps);
    const auto captureBlock = static_cast<std::size_t>(
        std::max(capture.periodFrames > 0 ? capture.periodFrames : capture.bufferFrames, 1));
    const auto blocks = renderBlockInSource + captureBlock;
    const auto ch = static_cast<std::size_t>(srcCh);
    o.targetFill = (marginFrames + blocks) * ch;
    o.fillStep = marginFrames * ch;
    o.maxFill = (static_cast<std::size_t>(capture.sampleRate * kMaxLatencySeconds) + blocks) * ch;

    o.primed = false;
    o.fillAverage = static_cast<double>(o.targetFill.load());
    o.driftIntegral = 0.0;
    o.rateAdjust.store(1.0);
}

std::unique_ptr<backends::AudioStream> AudioEngine::openSourceStream(Route& route, std::string& error) {
    Route* raw = &route;
    auto callback = [raw](const dsp::AudioBlock& block) { distributeCapture(*raw, block); };
    switch (route.source.kind) {
    case Source::Kind::System:
        return backend_->openProcessCapture(route.source.processId, false, callback, error);
    case Source::Kind::Application:
        return backend_->openProcessCapture(route.source.processId, true, callback, error);
    case Source::Kind::Player:
        return std::make_unique<media::PlayerStream>(player_, callback);
    default:
        return backend_->openCapture(route.source.device.id, route.source.kind == Source::Kind::Loopback,
                                     callback, error);
    }
}

std::optional<backends::AudioApplication> AudioEngine::resolveApplication(const std::string& ref,
                                                                         std::string& error) {
    const auto apps = backend_->applications();
    if (const auto pid = parseInt(ref)) {
        for (const auto& a : apps)
            if (static_cast<int>(a.processId) == *pid)
                return a;
        // Not listed (no window, no session yet) but may still be a valid process.
        return backends::AudioApplication{static_cast<std::uint32_t>(*pid), std::format("pid {}", *pid), "", false};
    }
    const std::string needle = toLower(ref);
    const backends::AudioApplication* best = nullptr;
    for (const auto& a : apps) {
        if (toLower(a.processName) == needle || toLower(a.windowTitle).find(needle) != std::string::npos) {
            if (best == nullptr || (a.playing && !best->playing))
                best = &a;
        }
    }
    if (best == nullptr) {
        error = std::format("programa nao encontrado: {}", ref);
        return std::nullopt;
    }
    return *best;
}

std::vector<backends::AudioApplication> AudioEngine::applications() {
    std::lock_guard lock(mutex_);
    return backend_->applications();
}

void AudioEngine::superviseLocked() {
    if (!route_)
        return;

    bool failure = route_->capture && !route_->capture->isRunning();
    for (const auto& o : route_->outputs)
        failure = failure || !o->stream->isRunning();
    if (!failure)
        return;

    devices_ = backend_->devices(); // see what is plugged in now
    if (route_->capture && !route_->capture->isRunning())
        recoverCaptureLocked();
    for (auto& o : route_->outputs)
        if (!o->stream->isRunning())
            recoverOutputLocked(*o);
}

void AudioEngine::recoverCaptureLocked() {
    Route& route = *route_;
    const DeviceInfo& device = route.source.device;

    if (!route.sourceDisconnected) {
        route.sourceDisconnected = true;
        route.sourceError = route.capture->lastError();
        log::warn("Fonte desconectada: {} ({}); as saidas continuam ativas", device.name,
                  route.sourceError);
    }

    if (route.source.kind == Source::Kind::Application) {
        // The program may have been closed and reopened with a new process id.
        const auto apps = backend_->applications();
        const bool alive = std::any_of(apps.begin(), apps.end(),
                                       [&](const auto& a) { return a.processId == route.source.processId; });
        if (!alive) {
            std::string ignored;
            const auto again = resolveApplication(route.source.appName, ignored);
            if (!again)
                return;
            route.source.processId = again->processId;
        }
    } else if (!route.source.isProcess()) {
        const bool present = std::any_of(devices_.begin(), devices_.end(),
                                         [&](const DeviceInfo& d) { return d.id == device.id; });
        if (!present)
            return;
    }

    std::string error;
    auto stream = openSourceStream(route, error);
    if (!stream)
        return; // try again on the next tick

    const auto format = stream->format();
    if (format.sampleRate != route.captureFormat.sampleRate ||
        format.channels != route.captureFormat.channels) {
        route.sourceError = "o formato do dispositivo mudou; reinicie a rota";
        return;
    }
    // The old capture thread has ended, so the scratch buffer is free to resize.
    route.captureFormat.bufferFrames = format.bufferFrames;
    route.captureScratch.resize(static_cast<std::size_t>(format.bufferFrames) *
                                static_cast<std::size_t>(format.channels));
    route.capture = std::move(stream);
    if (route.capture->start()) {
        route.sourceDisconnected = false;
        route.sourceError.clear();
        log::info("Fonte reconectada: {}", device.name);
    }
}

void AudioEngine::recoverOutputLocked(Output& o) {
    if (!o.disconnected) {
        o.disconnected = true;
        o.lastError = o.stream->lastError();
        log::warn("Saida desconectada: {} ({}); as demais continuam ativas", o.device.name,
                  o.lastError);
    }

    const bool present = std::any_of(devices_.begin(), devices_.end(),
                                     [&](const DeviceInfo& d) { return d.id == o.device.id; });
    if (!present)
        return;

    std::string error;
    Output* raw = &o;
    const Source* src = &route_->source;
    auto stream = backend_->openRender(
        o.device.id, [raw, src](dsp::AudioBlock& block) { renderOutput(*raw, *src, block); }, error);
    if (!stream)
        return;

    const auto format = stream->format();
    const bool deviceSource = route_->source.isDevice();

    // The old render thread has ended: buffers, converter and chain are safe to
    // touch (the ring keeps receiving from the capture thread). The device may
    // come back with another rate or layout: conversion is simply reconfigured.
    o.format = format;
    if (deviceSource)
        configureConversion(o, route_->captureFormat);
    o.chain->prepare({format.sampleRate, std::max(format.bufferFrames, 1), format.channels});
    o.primed = false;
    o.clickPosition = -1; // re-anchor the metronome to the shared origin
    o.stream = std::move(stream);
    if (o.stream->start()) {
        o.disconnected = false;
        o.lastError.clear();
        log::info("Saida reconectada: {}", o.device.name);
    }
}

std::string_view AudioEngine::backendName() const { return backend_->name(); }

std::vector<DeviceInfo> AudioEngine::devices() {
    std::lock_guard lock(mutex_);
    devices_ = backend_->devices();
    return devices_;
}

void AudioEngine::ensureDevices() {
    if (devices_.empty())
        devices_ = backend_->devices();
}

std::optional<DeviceInfo> AudioEngine::resolve(const std::string& ref, Direction direction,
                                               std::string& error) {
    ensureDevices();
    const auto matches = [direction](const DeviceInfo& d) { return d.direction == direction; };

    if (ref == "default") {
        for (const auto& d : devices_)
            if (matches(d) && d.isDefault)
                return d;
        error = std::format("nenhum dispositivo padrao de {}", backends::toString(direction));
        return std::nullopt;
    }
    if (const auto index = parseInt(ref)) {
        if (*index >= 0 && *index < static_cast<int>(devices_.size()) &&
            matches(devices_[static_cast<std::size_t>(*index)]))
            return devices_[static_cast<std::size_t>(*index)];
        error = std::format("indice {} nao e um dispositivo de {}", *index,
                            backends::toString(direction));
        return std::nullopt;
    }
    for (const auto& d : devices_)
        if (matches(d) && d.id == ref)
            return d;

    const std::string needle = toLower(ref);
    const DeviceInfo* found = nullptr;
    for (const auto& d : devices_) {
        if (matches(d) && toLower(d.name).find(needle) != std::string::npos) {
            if (found != nullptr) {
                error = std::format("'{}' corresponde a mais de um dispositivo; use o indice", ref);
                return std::nullopt;
            }
            found = &d;
        }
    }
    if (found != nullptr)
        return *found;
    error = std::format("dispositivo de {} nao encontrado: {}", backends::toString(direction), ref);
    return std::nullopt;
}

DeviceChain& AudioEngine::chainFor(const std::string& deviceId) {
    auto& slot = chains_[deviceId];
    if (slot)
        return *slot;
    slot = std::make_unique<DeviceChain>();
    DeviceChain& chain = *slot;

    // Same device, new identity: Windows creates a new endpoint id (and a new "N-"
    // prefix in the name) when a USB receiver moves to another port. Adopt the saved
    // profile of a device with the same name that is not present any more.
    const auto self = std::find_if(devices_.begin(), devices_.end(),
                                   [&](const DeviceInfo& d) { return d.id == deviceId; });
    if (self == devices_.end())
        return chain;
    const std::string name = normalizedDeviceName(self->name);
    for (const auto& [otherId, other] : chains_) {
        if (otherId == deviceId || !other)
            continue;
        const auto known = knownNames_.find(otherId);
        if (known == knownNames_.end() || normalizedDeviceName(known->second) != name)
            continue;
        const bool present = std::any_of(devices_.begin(), devices_.end(),
                                         [&](const DeviceInfo& d) { return d.id == otherId; });
        if (present)
            continue;
        std::string ignored;
        for (const auto& p : other->describeParameters())
            chain.setParameter(p.path, p.value, ignored);
        log::info("Perfil de '{}' herdado pelo novo identificador do mesmo aparelho", self->name);
        markDirtyLocked();
        break;
    }
    return chain;
}

void AudioEngine::renderOutput(Output& o, const Source& source, dsp::AudioBlock& block) noexcept {
    const int n = block.numSamples();
    const int channels = block.numChannels();

    if (source.kind == Source::Kind::Tone) {
        const double increment = 2.0 * dsp::kPi * source.toneHz / o.format.sampleRate;
        for (int i = 0; i < n; ++i) {
            const float s = kToneAmplitude * static_cast<float>(std::sin(o.tonePhase));
            o.tonePhase = std::fmod(o.tonePhase + increment, 2.0 * dsp::kPi);
            for (int c = 0; c < channels; ++c)
                block.channel(c)[i] = s;
        }
    } else if (source.kind == Source::Kind::Click) {
        // Metronome for lining outputs up by ear: a short 1.5 kHz blip on every beat.
        // Every output counts from the same wall-clock origin, so the clicks leave
        // the EqualizerX at the same instant on all devices; what you hear apart is
        // the latency each device adds.
        const double rate = o.format.sampleRate;
        if (o.clickPosition < 0) {
            const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch())
                                 .count();
            const double seconds = static_cast<double>(now - source.startNs) * 1e-9;
            o.clickPosition = static_cast<std::int64_t>(std::max(seconds, 0.0) * rate);
        }
        const auto interval = static_cast<std::int64_t>(rate * 60.0 / source.clickBpm);
        const auto length = static_cast<std::int64_t>(rate * 0.012); // 12 ms blip
        for (int i = 0; i < n; ++i) {
            const std::int64_t inBeat = o.clickPosition % interval;
            float s = 0.0f;
            if (inBeat < length) {
                const double t = static_cast<double>(inBeat) / rate;
                const double envelope = 0.5 - 0.5 * std::cos(2.0 * dsp::kPi * static_cast<double>(inBeat) / length);
                s = 0.5f * static_cast<float>(envelope * std::sin(2.0 * dsp::kPi * 1500.0 * t));
            }
            ++o.clickPosition;
            for (int c = 0; c < channels; ++c)
                block.channel(c)[i] = s;
        }
    } else {
        const auto srcCh = static_cast<std::size_t>(std::max(o.sourceChannels, 1));
        const int frames = std::min(n, static_cast<int>(o.resampled.size() / srcCh));
        const std::size_t available = o.ring.availableToRead();

        // Adaptive latency: after an underrun, if the source delivers again shortly,
        // the dropout was jitter and the margin grows one step. If it only comes back
        // much later (a paused player feeding a loopback), it was a pause: no growth.
        ++o.callbackCount;
        const std::size_t written = o.ring.totalWritten();
        if (written != o.lastSeenWritten) {
            o.lastSeenWritten = written;
            if (o.growthPending && o.callbackCount - o.underrunCallback <= kJitterWindowCallbacks)
                o.targetFill.store(std::min(o.targetFill.load(std::memory_order_relaxed) + o.fillStep,
                                            o.maxFill),
                                   std::memory_order_relaxed);
            o.growthPending = false;
        }

        const std::size_t targetFill = o.targetFill.load(std::memory_order_relaxed);
        // The continuous measure below averages half a capture block above `available`;
        // the loop's reference includes that offset so it aims at the real target.
        const double blockOffset = 0.5 * static_cast<double>(o.lastWriteSamples.load(std::memory_order_relaxed));
        const double reference = static_cast<double>(targetFill) + blockOffset;

        // The source delivers in blocks, so `available` moves in steps. Add what the
        // source has produced since its last block to get a continuous measure;
        // otherwise slow drift shows up as rare large steps and the loop pulses.
        const double samplesPerSecond = static_cast<double>(srcCh) * o.sourceRate;
        double measured = static_cast<double>(available);
        const std::int64_t lastWrite = o.lastWriteNs.load(std::memory_order_acquire);
        if (lastWrite > 0) {
            const double elapsed =
                static_cast<double>(std::chrono::steady_clock::now().time_since_epoch().count() - lastWrite) *
                std::chrono::steady_clock::period::num / std::chrono::steady_clock::period::den;
            // Never extrapolate beyond one capture block (a stalled source adds nothing).
            measured += std::min(std::max(elapsed, 0.0) * samplesPerSecond, 2.0 * blockOffset);
        }

        if (!o.primed && available >= targetFill) {
            o.primed = true;
            o.fillAverage = measured; // same measure as the loop uses: no jump at restart
        }

        // Clock-drift control: a device whose clock runs slightly faster or slower
        // than the source slowly fills or drains the ring. Nudge the conversion ratio
        // so the fill stays at its target - no dropped or repeated samples.
        if (o.primed) {
            const double dt = n / o.format.sampleRate;
            o.fillAverage += (measured - o.fillAverage) * (1.0 - std::exp(-dt / kFillSmoothingSeconds));
            const double errorSeconds = (o.fillAverage - reference) / samplesPerSecond;
            o.driftIntegral = std::clamp(o.driftIntegral + kDriftKi * errorSeconds * dt, -kMaxRateAdjust,
                                         kMaxRateAdjust);
            const double adjust = 1.0 + std::clamp(kDriftKp * errorSeconds + o.driftIntegral,
                                                   -kMaxRateAdjust, kMaxRateAdjust);
            o.resampler.setRateAdjust(adjust);
            o.rateAdjust.store(adjust, std::memory_order_relaxed);
            o.fillPublished.store(o.fillAverage - reference, std::memory_order_relaxed);
        }

        const int neededFrames = o.resampler.inputFramesNeeded(frames);
        const std::size_t needed = static_cast<std::size_t>(neededFrames) * srcCh;

        if (!o.primed || available < needed || needed > o.readScratch.size()) {
            if (o.primed) {
                o.underruns.fetch_add(1, std::memory_order_relaxed);
                o.primed = false;
                o.growthPending = true;
                o.underrunCallback = o.callbackCount;
            }
            block.clear();
        } else {
            if (available > targetFill * 4) { // after a stall: jump back to the target
                std::size_t excess = available - targetFill;
                excess -= excess % srcCh;
                o.ring.skip(excess);
                o.fillAverage = reference;
            }
            o.ring.read(o.readScratch.data(), needed);
            o.resampler.process(o.readScratch.data(), neededFrames, o.resampled.data(), frames);

            // Channel layout of this device (mono / stereo / 5.1 / 7.1 ...).
            // Multichannel source on stereo headphones with spatial audio on:
            // binaural virtual speakers instead of the plain downmix.
            if (channels == 2 && srcCh > 2 && o.chain->spatial.wantsMultichannel())
                o.chain->spatial.renderMultichannel(o.resampled.data(), frames, static_cast<int>(srcCh), block);
            else
                o.mapper.apply(o.resampled.data(), frames, block);
            if (frames < n)
                for (int c = 0; c < channels; ++c)
                    std::fill(block.channel(c) + frames, block.channel(c) + n, 0.0f);
        }
    }

    o.chain->process(block, o.masterGain->load(std::memory_order_relaxed));
    o.frames.fetch_add(static_cast<std::uint64_t>(n), std::memory_order_relaxed);
}

void AudioEngine::distributeCapture(Route& route, const dsp::AudioBlock& block) noexcept {
    const int channels = block.numChannels();
    const int frames = std::min(block.numSamples(),
                                static_cast<int>(route.captureScratch.size()) / std::max(channels, 1));
    const auto samples = static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels);

    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c)
            route.captureScratch[static_cast<std::size_t>(i * channels + c)] = block.channel(c)[i];

    route.sourceMeter.process(block);
    route.captureFrames.fetch_add(static_cast<std::uint64_t>(frames), std::memory_order_relaxed);

    const std::int64_t now = std::chrono::steady_clock::now().time_since_epoch().count();
    for (auto& output : route.outputs) {
        if (output->ring.availableToWrite() >= samples) {
            output->ring.write(route.captureScratch.data(), samples);
            output->lastWriteSamples.store(samples, std::memory_order_relaxed);
            output->lastWriteNs.store(now, std::memory_order_release);
        } else {
            output->overruns.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

bool AudioEngine::startRoute(const std::string& sourceSpec, const std::vector<std::string>& outputRefs,
                             std::string& error) {
    std::lock_guard lock(mutex_);
    stopRouteLocked();
    devices_ = backend_->devices();

    auto route = std::make_unique<Route>();
    Source& source = route->source;
    source.description = sourceSpec;

    // --- Parse the source.
    const auto colon = sourceSpec.find(':');
    const std::string kind = toLower(sourceSpec.substr(0, colon));
    const std::string argument = colon == std::string::npos ? "" : sourceSpec.substr(colon + 1);
    if (kind == "tone") {
        source.kind = Source::Kind::Tone;
        const auto hz = argument.empty() ? std::optional<int>(440) : parseInt(argument);
        if (!hz || *hz < 20 || *hz > 20000) {
            error = "frequencia do tom invalida (20-20000 Hz)";
            return false;
        }
        source.toneHz = *hz;
    } else if (kind == "click") {
        source.kind = Source::Kind::Click;
        const auto bpm = argument.empty() ? std::optional<int>(60) : parseInt(argument);
        if (!bpm || *bpm < 20 || *bpm > 300) {
            error = "andamento dos cliques invalido (20-300 bpm)";
            return false;
        }
        source.clickBpm = *bpm;
        source.startNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
    } else if (kind == "capture" || kind == "loopback") {
        const bool loopback = kind == "loopback";
        source.kind = loopback ? Source::Kind::Loopback : Source::Kind::Capture;
        auto device = resolve(argument.empty() ? "default" : argument,
                              loopback ? Direction::Render : Direction::Capture, error);
        if (!device)
            return false;
        source.device = *device;
    } else if (kind == "system") {
        // Every program's audio except the EqualizerX's own (no feedback, even when
        // playing on the device the audio comes from).
        source.kind = Source::Kind::System;
        source.processId = currentProcessId();
        source.device = DeviceInfo{"process:system", "Sistema (todos os programas)", Direction::Capture,
                                   false, 2, 48000.0};
    } else if (kind == "player") {
        source.kind = Source::Kind::Player;
        source.device = DeviceInfo{"player", "Tesseract Player", Direction::Capture, false, 2, media::Player::kRate};
    } else if (kind == "app") {
        source.kind = Source::Kind::Application;
        auto app = resolveApplication(argument, error);
        if (!app)
            return false;
        source.processId = app->processId;
        source.appName = app->processName;
        source.device = DeviceInfo{std::format("process:{}", app->processId),
                                   app->windowTitle.empty() ? app->processName
                                                            : app->processName + " - " + app->windowTitle,
                                   Direction::Capture, false, 2, 48000.0};
    } else {
        error = "fonte invalida; use tone:<hz>, click:<bpm>, capture:<disp>, loopback:<disp>, "
                "system, app:<programa> ou player";
        return false;
    }

    // --- Resolve and validate outputs.
    if (outputRefs.empty()) {
        error = "nenhuma saida informada";
        return false;
    }
    std::vector<DeviceInfo> outputDevices;
    std::set<std::string> seen;
    for (const auto& ref : outputRefs) {
        auto device = resolve(ref, Direction::Render, error);
        if (!device)
            return false;
        if (!seen.insert(device->id).second) {
            error = std::format("saida repetida: {}", device->name);
            return false;
        }
        if (source.kind == Source::Kind::Loopback && device->id == source.device.id) {
            error = std::format("realimentacao bloqueada: '{}' nao pode tocar o proprio loopback",
                                device->name);
            return false;
        }
        outputDevices.push_back(*device);
    }

    const bool deviceSource = source.isDevice();

    // --- Open the capture stream first (outputs need its format).
    if (deviceSource) {
        Route* raw = route.get();
        route->capture = openSourceStream(*raw, error);
        if (!route->capture)
            return false;
        route->captureFormat = route->capture->format();
        route->captureScratch.resize(static_cast<std::size_t>(route->captureFormat.bufferFrames) *
                                     static_cast<std::size_t>(route->captureFormat.channels));
        route->sourceMeter.prepare(route->captureFormat.sampleRate, route->captureFormat.channels);
    }

    // --- Open outputs and prepare their chains.
    for (const auto& device : outputDevices) {
        auto output = std::make_unique<Output>();
        output->device = device;
        output->chain = &chainFor(device.id);
        output->masterGain = &masterLinear_;

        Output* raw = output.get();
        const Source* src = &route->source;
        output->stream = backend_->openRender(
            device.id, [raw, src](dsp::AudioBlock& block) { renderOutput(*raw, *src, block); }, error);
        if (!output->stream)
            return false;

        output->format = output->stream->format();
        const auto& fmt = output->format;

        if (deviceSource) {
            // Any rate / channel layout: the output converts from the source format.
            output->ring.reset(static_cast<std::size_t>(route->captureFormat.sampleRate * kRingSeconds) *
                               static_cast<std::size_t>(route->captureFormat.channels));
            configureConversion(*output, route->captureFormat);
            if (route->captureFormat.sampleRate != fmt.sampleRate)
                log::info("{}: conversao {} Hz -> {} Hz", device.name, route->captureFormat.sampleRate,
                          fmt.sampleRate);
        }

        output->chain->prepare({fmt.sampleRate, std::max(fmt.bufferFrames, 1), fmt.channels});
        route->outputs.push_back(std::move(output));
    }

    // --- Start: outputs first so no captured audio is dropped, then the source.
    for (auto& output : route->outputs) {
        if (!output->stream->start()) {
            error = std::format("nao foi possivel iniciar '{}'", output->device.name);
            return false;
        }
    }
    if (route->capture && !route->capture->start()) {
        error = std::format("nao foi possivel iniciar a captura de '{}'", source.device.name);
        return false;
    }

    log::info("Rota iniciada: {} -> {} saida(s)", source.description, route->outputs.size());
    // Remember it (sync-click sessions are temporary and never replace the real route).
    if (source.kind != Source::Kind::Click) {
        savedRoute_.source = sourceSpec;
        savedRoute_.outputs.clear();
        for (const auto& o : route->outputs)
            savedRoute_.outputs.push_back(o->device.id);
        savedRoute_.active = true;
        markDirtyLocked();
    }
    route_ = std::move(route);
    return true;
}

void AudioEngine::stopRoute() {
    std::lock_guard lock(mutex_);
    stopRouteLocked();
    if (savedRoute_.active) { // the user stopped it: don't bring it back on restart
        savedRoute_.active = false;
        markDirtyLocked();
    }
}

void AudioEngine::stopRouteLocked() {
    if (!route_)
        return;
    log::info("Rota encerrada: {}", route_->source.description);
    route_.reset(); // ~Route stops the streams
}

AudioEngine::RouteStatus AudioEngine::routeStatus() {
    std::lock_guard lock(mutex_);
    RouteStatus status;
    status.masterGainDb = masterGainDb_;
    status.masterMute = masterMute_;
    if (!route_)
        return status;

    status.active = true;
    status.source = route_->source.description;
    status.sourceName = route_->source.device.name;
    if (route_->source.kind == Source::Kind::Click) {
        status.clickStartNs = route_->source.startNs;
        status.clickBpm = route_->source.clickBpm;
    }
    status.sourceConnected = !route_->sourceDisconnected;
    status.sourceError = route_->sourceError;
    if (route_->capture) {
        status.sourceFrames = route_->captureFrames.load();
        for (int c = 0; c < route_->sourceMeter.channels(); ++c)
            status.sourcePeakDb.push_back(route_->sourceMeter.peakDb(c));
    }
    for (const auto& o : route_->outputs) {
        OutputStatus s;
        s.deviceId = o->device.id;
        s.deviceName = o->device.name;
        s.sampleRate = o->format.sampleRate;
        s.channels = o->format.channels;
        s.frames = o->frames.load();
        s.underruns = o->underruns.load();
        s.overruns = o->overruns.load();
        if (o->sourceChannels > 0 && o->sourceRate > 0) {
            s.bufferMs = 1000.0 * static_cast<double>(o->targetFill.load()) /
                         (o->sourceChannels * o->sourceRate);
            s.sourceRate = o->sourceRate;
            s.sourceChannels = o->sourceChannels;
            s.driftPpm = (o->rateAdjust.load() - 1.0) * 1e6;
            s.fillErrorMs = 1000.0 * o->fillPublished.load() / (o->sourceChannels * o->sourceRate);
        }
        // Latency the EqualizerX path adds (excluding what the device itself adds,
        // e.g. Bluetooth or TV processing, which Windows does not report).
        s.syncDelayMs = o->chain->sync.delay.get();
        s.outputGainDb = o->chain->output.gain.get();
        s.outputMute = o->chain->output.mute.get() >= 0.5f;
        for (int c = 0; c < std::min(o->format.channels, effects::ChannelGains::kChannels); ++c) {
            s.channelGainDb.push_back(o->chain->channels.channel(c).gain.get());
            s.channelMute.push_back(o->chain->channels.channel(c).mute.get() >= 0.5f);
        }
        s.latencyMs = s.syncDelayMs;
        if (o->format.sampleRate > 0)
            s.latencyMs += 1000.0 * o->format.bufferFrames / o->format.sampleRate;
        if (route_->source.isDevice() && o->sourceRate > 0) {
            s.latencyMs += s.bufferMs + 1000.0 * dsp::Resampler::latencyFrames() / o->sourceRate;
            if (route_->captureFormat.sampleRate > 0)
                s.latencyMs += 1000.0 * route_->captureFormat.periodFrames / route_->captureFormat.sampleRate;
        }
        s.running = o->stream->isRunning();
        s.error = o->disconnected ? o->lastError : o->stream->lastError();
        const auto& meter = o->chain->meter();
        for (int c = 0; c < meter.channels(); ++c)
            s.peakDb.push_back(meter.peakDb(c));
        status.outputs.push_back(std::move(s));
    }
    return status;
}

bool AudioEngine::setParameter(const std::string& deviceRef, std::string_view path, float value,
                               std::string& error) {
    std::lock_guard lock(mutex_);
    if (deviceRef == "master") {
        if (path == "gain")
            masterGainDb_ = std::clamp(value, -60.0f, 12.0f);
        else if (path == "mute")
            masterMute_ = value >= 0.5f;
        else {
            error = std::format("parametro do master desconhecido '{}' (use gain ou mute)", path);
            return false;
        }
        masterLinear_.store(masterMute_ ? 0.0f : dsp::dbToGain(masterGainDb_));
        markDirtyLocked();
        return true;
    }
    if (deviceRef == "all") {
        ensureDevices();
        bool any = false;
        for (const auto& d : devices_) {
            if (d.direction != Direction::Render)
                continue;
            if (!chainFor(d.id).setParameter(path, value, error))
                return false;
            any = true;
        }
        if (!any)
            error = "nenhum dispositivo de saida";
        if (any)
            markDirtyLocked();
        return any;
    }
    auto device = resolve(deviceRef, Direction::Render, error);
    if (!device || !chainFor(device->id).setParameter(path, value, error))
        return false;
    markDirtyLocked();
    return true;
}

std::optional<float> AudioEngine::getParameter(const std::string& deviceRef, std::string_view path,
                                               std::string& error) {
    std::lock_guard lock(mutex_);
    if (deviceRef == "master") {
        if (path == "gain")
            return masterGainDb_;
        if (path == "mute")
            return masterMute_ ? 1.0f : 0.0f;
        error = std::format("parametro do master desconhecido '{}'", path);
        return std::nullopt;
    }
    auto device = resolve(deviceRef, Direction::Render, error);
    if (!device)
        return std::nullopt;
    auto value = chainFor(device->id).getParameter(path);
    if (!value)
        error = std::format("parametro desconhecido '{}'", path);
    return value;
}

std::optional<double> AudioEngine::measureLatency(const std::string& outputRef,
                                                  const std::string& microphoneRef, std::string& error,
                                                  double* confidence) {
    std::optional<DeviceInfo> output, microphone;
    {
        std::lock_guard lock(mutex_);
        if (route_) {
            error = "pare a rota antes de medir (o som da rota atrapalharia a medicao)";
            return std::nullopt;
        }
        devices_ = backend_->devices();
        output = resolve(outputRef, Direction::Render, error);
        if (!output)
            return std::nullopt;
        microphone = resolve(microphoneRef, Direction::Capture, error);
        if (!microphone)
            return std::nullopt;
    }
    // The probe opens its own streams; the engine lock is not held meanwhile.
    const auto result = probeOutputLatency(*backend_, *output, *microphone, error);
    if (!result)
        return std::nullopt;
    if (confidence != nullptr)
        *confidence = result->confidence;
    return result->latencyMs;
}

std::vector<DeviceChain::ParameterInfo> AudioEngine::describeParameters(const std::string& deviceRef,
                                                                       std::string& error) {
    std::lock_guard lock(mutex_);
    auto device = resolve(deviceRef, Direction::Render, error);
    if (!device)
        return {};
    return chainFor(device->id).describeParameters();
}

// ---------------------------------------------------------------- plug-ins

DeviceChain* AudioEngine::chainForRef(const std::string& deviceRef, std::string& error) {
    auto device = resolve(deviceRef, Direction::Render, error);
    if (!device)
        return nullptr;
    return &chainFor(device->id);
}

void AudioEngine::applyPluginsLocked(DeviceChain& chain, const std::map<std::string, SavedPlugin>& saved) {
    for (auto* slot : chain.pluginSlots()) {
        const auto it = saved.find(std::string(slot->id()));
        if (it == saved.end()) {
            slot->unload();
            pluginStates_.erase(slot);
            continue;
        }
        std::string error;
        if (!slot->load(it->second.path, it->second.cid, error, it->second.state))
            log::warn("Plugin {} nao carregou em {}: {}", it->second.name, slot->id(), error);
        else
            pluginStates_[slot] = it->second.state;
    }
}

void AudioEngine::supervisePlugins(std::unique_lock<std::mutex>& lock) {
    std::vector<plugins::PluginSlot*> slots;
    for (auto& [id, chain] : chains_)
        for (auto* slot : chain->pluginSlots())
            if (slot->info().loaded)
                slots.push_back(slot);
    if (slots.empty())
        return;
    const bool checkState = persistence_ && ++pluginStateTick_ % 20 == 0; // ~10 s
    // Restarts and state queries talk to other processes: never under the engine
    // lock. Chains are never destroyed, so the pointers stay valid.
    lock.unlock();
    std::vector<std::pair<plugins::PluginSlot*, std::string>> states;
    for (auto* slot : slots) {
        slot->supervise();
        if (checkState)
            if (auto state = slot->saveState())
                states.emplace_back(slot, std::move(*state));
    }
    lock.lock();
    for (auto& [slot, state] : states) { // edited in its own window: save it
        auto& known = pluginStates_[slot];
        if (known != state) {
            known = std::move(state);
            markDirtyLocked();
        }
    }
}

std::vector<plugins::PluginDescription> AudioEngine::plugins(bool rescan, std::vector<std::string>& errors) {
    {
        std::lock_guard lock(mutex_);
        if (pluginsScanned_ && !rescan)
            return pluginCache_;
    }
    auto found = plugins::scanPlugins(plugins::defaultPluginFolders(), errors); // slow: outside the lock
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    std::lock_guard lock(mutex_);
    pluginCache_ = found;
    pluginsScanned_ = true;
    log::info("Plugins VST3 encontrados: {}", found.size());
    return found;
}

bool AudioEngine::loadPlugin(const std::string& deviceRef, const std::string& slotId, const std::string& path,
                             const std::string& cid, std::string& error) {
    plugins::PluginSlot* slot = nullptr;
    {
        std::lock_guard lock(mutex_);
        DeviceChain* chain = chainForRef(deviceRef, error);
        if (!chain)
            return false;
        slot = chain->pluginSlot(slotId);
        if (!slot) {
            error = std::format("slot de plugin desconhecido '{}' (use plugin1 ou plugin2)", slotId);
            return false;
        }
    }
    if (!slot->load(path, cid, error)) // starts a process: outside the lock
        return false;
    std::lock_guard lock(mutex_);
    pluginStates_.erase(slot);
    markDirtyLocked();
    return true;
}

bool AudioEngine::unloadPlugin(const std::string& deviceRef, const std::string& slotId, std::string& error) {
    std::lock_guard lock(mutex_);
    DeviceChain* chain = chainForRef(deviceRef, error);
    if (!chain)
        return false;
    auto* slot = chain->pluginSlot(slotId);
    if (!slot) {
        error = std::format("slot de plugin desconhecido '{}'", slotId);
        return false;
    }
    slot->unload();
    pluginStates_.erase(slot);
    markDirtyLocked();
    return true;
}

bool AudioEngine::openPluginEditor(const std::string& deviceRef, const std::string& slotId, std::string& error) {
    plugins::PluginSlot* slot = nullptr;
    {
        std::lock_guard lock(mutex_);
        DeviceChain* chain = chainForRef(deviceRef, error);
        if (!chain)
            return false;
        slot = chain->pluginSlot(slotId);
        if (!slot) {
            error = std::format("slot de plugin desconhecido '{}'", slotId);
            return false;
        }
    }
    return slot->openEditor(error);
}

std::optional<std::vector<AudioEngine::PluginSlotStatus>> AudioEngine::pluginStatus(const std::string& deviceRef,
                                                                                    std::string& error) {
    std::lock_guard lock(mutex_);
    DeviceChain* chain = chainForRef(deviceRef, error);
    if (!chain)
        return std::nullopt;
    std::vector<PluginSlotStatus> result;
    for (auto* slot : chain->pluginSlots())
        result.push_back({std::string(slot->id()), !slot->isBypassed(), slot->mix.get(), slot->info()});
    return result;
}

// ---------------------------------------------------------------- presets

std::vector<std::string> AudioEngine::presetNames() {
    std::lock_guard lock(mutex_);
    std::vector<std::string> names;
    for (const auto& [name, preset] : presets_)
        names.push_back(name);
    return names;
}

bool AudioEngine::savePreset(const std::string& deviceRef, const std::string& name, std::string& error) {
    if (name.empty()) {
        error = "informe um nome para o preset";
        return false;
    }
    std::lock_guard lock(mutex_);
    DeviceChain* chain = chainForRef(deviceRef, error);
    if (!chain)
        return false;
    Preset preset;
    for (const auto& p : chain->describeParameters())
        if (DeviceChain::isSoundParameter(p.path))
            preset.parameters[p.path] = p.value;
    for (auto* slot : chain->pluginSlots()) {
        const auto info = slot->info();
        if (info.loaded)
            preset.plugins[std::string(slot->id())] = {info.path, info.cid, info.name, slot->saveState().value_or("")};
    }
    presets_[name] = std::move(preset);
    markDirtyLocked();
    return true;
}

bool AudioEngine::applyPreset(const std::string& deviceRef, const std::string& name, std::string& error) {
    std::lock_guard lock(mutex_);
    const auto it = presets_.find(name);
    if (it == presets_.end()) {
        error = std::format("preset '{}' nao existe", name);
        return false;
    }
    DeviceChain* chain = chainForRef(deviceRef, error);
    if (!chain)
        return false;
    std::string ignored;
    for (const auto& [path, value] : it->second.parameters) // smoothed: no clicks while playing
        chain->setParameter(path, value, ignored);
    applyPluginsLocked(*chain, it->second.plugins);
    markDirtyLocked();
    return true;
}

bool AudioEngine::deletePreset(const std::string& name, std::string& error) {
    std::lock_guard lock(mutex_);
    if (presets_.erase(name) == 0) {
        error = std::format("preset '{}' nao existe", name);
        return false;
    }
    markDirtyLocked();
    return true;
}

std::optional<std::string> AudioEngine::exportPreset(const std::string& name, std::string& error) {
    std::lock_guard lock(mutex_);
    const auto it = presets_.find(name);
    if (it == presets_.end()) {
        error = std::format("preset '{}' nao existe", name);
        return std::nullopt;
    }
    return audio::exportPreset(name, it->second);
}

bool AudioEngine::importPreset(const std::string& name, const std::string& text, std::string& error) {
    auto preset = audio::importPreset(text, error);
    if (!preset)
        return false;
    std::lock_guard lock(mutex_);
    presets_[name] = std::move(*preset);
    markDirtyLocked();
    return true;
}

std::optional<dsp::SpectrumTap::Snapshot> AudioEngine::spectrum(const std::string& deviceRef, std::string& error) {
    std::lock_guard lock(mutex_);
    DeviceChain* chain = chainForRef(deviceRef, error);
    if (!chain)
        return std::nullopt;
    return chain->spectrum().analyze();
}

bool AudioEngine::playerPlay(int index, std::string& error) {
    std::string source;
    std::vector<std::string> outputs;
    {
        std::lock_guard lock(mutex_);
        const bool usingPlayer = route_ && route_->source.kind == Source::Kind::Player;
        if (!usingPlayer) {
            if (route_) {
                source = route_->source.description;
                for (const auto& o : route_->outputs)
                    outputs.push_back(o->device.id);
            } else {
                outputs.push_back("default");
            }
        }
    }
    if (!outputs.empty()) {
        if (!startRoute("player", outputs, error))
            return false;
        std::lock_guard lock(mutex_);
        sourceBeforePlayer_ = source;
    }
    if (!player_.play(index)) {
        error = player_.status().error.empty() ? "nada para tocar" : player_.status().error;
        return false;
    }
    return true;
}

bool AudioEngine::playerRelease(std::string& error) {
    std::string source;
    std::vector<std::string> outputs;
    {
        std::lock_guard lock(mutex_);
        if (!route_ || route_->source.kind != Source::Kind::Player || sourceBeforePlayer_.empty()) {
            error = "nao ha fonte anterior para voltar";
            return false;
        }
        source = sourceBeforePlayer_;
        for (const auto& o : route_->outputs)
            outputs.push_back(o->device.id);
    }
    player_.pause();
    if (!startRoute(source, outputs, error))
        return false;
    std::lock_guard lock(mutex_);
    sourceBeforePlayer_.clear();
    return true;
}

} // namespace eqx::audio
