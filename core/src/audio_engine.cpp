#include "eqx/audio/audio_engine.hpp"

#include "eqx/audio/spsc_ring_buffer.hpp"
#include "eqx/common/log.hpp"
#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <set>

namespace eqx::audio {
namespace {

using backends::DeviceInfo;
using backends::Direction;

constexpr float kToneAmplitude = 0.25f;        // -12 dBFS
constexpr double kTargetLatencySeconds = 0.005; // initial jitter margin, and adaptive step
constexpr double kMaxLatencySeconds = 0.05;     // adaptive margin never exceeds this
constexpr std::uint64_t kJitterWindowCallbacks = 10; // ~100 ms at 10 ms periods
constexpr double kRingSeconds = 0.5;

std::string toLower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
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
    enum class Kind { Tone, Capture, Loopback } kind = Kind::Tone;
    double toneHz = 440.0;
    DeviceInfo device; // Capture / Loopback
    std::string description;
};

struct AudioEngine::Output {
    DeviceInfo device;
    DeviceChain* chain = nullptr;
    std::unique_ptr<backends::AudioStream> stream;
    backends::StreamFormat format;

    // Device sources: capture thread -> this output's render thread.
    SpscRingBuffer ring;
    std::vector<float> readScratch;
    int sourceChannels = 0;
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

    double tonePhase = 0.0; // render thread only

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

AudioEngine::AudioEngine(std::unique_ptr<backends::AudioBackend> backend)
    : backend_(std::move(backend)) {
    supervisor_ = std::thread([this] {
        std::unique_lock lock(mutex_);
        while (!stopSupervisor_) {
            supervisorCv_.wait_for(lock, std::chrono::milliseconds(500),
                                   [this] { return stopSupervisor_; });
            if (!stopSupervisor_)
                superviseLocked();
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
    stopRoute();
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

    const bool present = std::any_of(devices_.begin(), devices_.end(),
                                     [&](const DeviceInfo& d) { return d.id == device.id; });
    if (!present)
        return;

    std::string error;
    Route* raw = &route;
    auto stream = backend_->openCapture(
        device.id, route.source.kind == Source::Kind::Loopback,
        [raw](const dsp::AudioBlock& block) { distributeCapture(*raw, block); }, error);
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
    const bool deviceSource = route_->source.kind != Source::Kind::Tone;
    if (deviceSource && format.sampleRate != route_->captureFormat.sampleRate) {
        o.lastError = "a taxa do dispositivo mudou; reinicie a rota";
        return;
    }

    // The old render thread has ended: buffers and chain are safe to touch.
    o.format = format;
    if (deviceSource)
        o.readScratch.resize(static_cast<std::size_t>(format.bufferFrames) *
                             static_cast<std::size_t>(o.sourceChannels));
    o.chain->prepare({format.sampleRate, std::max(format.bufferFrames, 1), format.channels});
    o.primed = false;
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
    auto& chain = chains_[deviceId];
    if (!chain)
        chain = std::make_unique<DeviceChain>();
    return *chain;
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
    } else {
        const auto srcCh = static_cast<std::size_t>(o.sourceChannels);
        const std::size_t frames =
            std::min(static_cast<std::size_t>(n), o.readScratch.size() / std::max<std::size_t>(srcCh, 1));
        const std::size_t needed = frames * srcCh;
        std::size_t available = o.ring.availableToRead();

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
        if (!o.primed && available >= targetFill)
            o.primed = true;

        if (!o.primed || available < needed) {
            if (o.primed) {
                o.underruns.fetch_add(1, std::memory_order_relaxed);
                o.primed = false;
                o.growthPending = true;
                o.underrunCallback = o.callbackCount;
            }
            block.clear();
        } else {
            if (available > targetFill * 2) { // clock drift: trim back to the target
                std::size_t excess = available - targetFill;
                excess -= excess % srcCh;
                o.ring.skip(excess);
            }
            o.ring.read(o.readScratch.data(), needed);

            // Channel mapping: mono feeds every channel; otherwise 1:1, extra outputs silent.
            for (int c = 0; c < channels; ++c) {
                float* dst = block.channel(c);
                const int src = srcCh == 1 ? 0 : (c < static_cast<int>(srcCh) ? c : -1);
                if (src < 0) {
                    std::fill_n(dst, n, 0.0f);
                    continue;
                }
                for (std::size_t i = 0; i < frames; ++i)
                    dst[i] = o.readScratch[i * srcCh + static_cast<std::size_t>(src)];
                std::fill(dst + frames, dst + n, 0.0f);
            }
        }
    }

    o.chain->process(block);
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

    for (auto& output : route.outputs) {
        if (output->ring.availableToWrite() >= samples)
            output->ring.write(route.captureScratch.data(), samples);
        else
            output->overruns.fetch_add(1, std::memory_order_relaxed);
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
    } else if (kind == "capture" || kind == "loopback") {
        const bool loopback = kind == "loopback";
        source.kind = loopback ? Source::Kind::Loopback : Source::Kind::Capture;
        auto device = resolve(argument.empty() ? "default" : argument,
                              loopback ? Direction::Render : Direction::Capture, error);
        if (!device)
            return false;
        source.device = *device;
    } else {
        error = "fonte invalida; use tone:<hz>, capture:<dispositivo> ou loopback:<dispositivo>";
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

    const bool deviceSource = source.kind != Source::Kind::Tone;

    // --- Open the capture stream first (outputs need its format).
    if (deviceSource) {
        Route* raw = route.get();
        route->capture = backend_->openCapture(
            source.device.id, source.kind == Source::Kind::Loopback,
            [raw](const dsp::AudioBlock& block) { distributeCapture(*raw, block); }, error);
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

        Output* raw = output.get();
        const Source* src = &route->source;
        output->stream = backend_->openRender(
            device.id, [raw, src](dsp::AudioBlock& block) { renderOutput(*raw, *src, block); }, error);
        if (!output->stream)
            return false;

        output->format = output->stream->format();
        const auto& fmt = output->format;

        if (deviceSource) {
            if (route->captureFormat.sampleRate != fmt.sampleRate) {
                error = std::format("taxas diferentes: fonte {} Hz, '{}' {} Hz (resampling chega na "
                                    "fase 04; ajuste o formato no painel de som do sistema)",
                                    route->captureFormat.sampleRate, device.name, fmt.sampleRate);
                return false;
            }
            const auto srcCh = static_cast<std::size_t>(route->captureFormat.channels);
            output->sourceChannels = route->captureFormat.channels;
            output->ring.reset(static_cast<std::size_t>(fmt.sampleRate * kRingSeconds) * srcCh);
            output->readScratch.resize(static_cast<std::size_t>(fmt.bufferFrames) * srcCh);
            // Enough for one callback of the larger side plus a jitter margin; anything
            // more is pure added latency (audible as echo against the source device).
            const auto marginFrames = static_cast<std::size_t>(fmt.sampleRate * kTargetLatencySeconds);
            const auto largestBlock = static_cast<std::size_t>(
                std::max(fmt.bufferFrames, route->captureFormat.bufferFrames));
            output->targetFill = (marginFrames + largestBlock) * srcCh;
            output->fillStep = marginFrames * srcCh;
            output->maxFill = (static_cast<std::size_t>(fmt.sampleRate * kMaxLatencySeconds) + largestBlock) * srcCh;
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
    route_ = std::move(route);
    return true;
}

void AudioEngine::stopRoute() {
    std::lock_guard lock(mutex_);
    stopRouteLocked();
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
    if (!route_)
        return status;

    status.active = true;
    status.source = route_->source.description;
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
        if (o->sourceChannels > 0 && o->format.sampleRate > 0)
            s.bufferMs = 1000.0 * static_cast<double>(o->targetFill.load()) /
                         (o->sourceChannels * o->format.sampleRate);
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
        return any;
    }
    auto device = resolve(deviceRef, Direction::Render, error);
    return device && chainFor(device->id).setParameter(path, value, error);
}

std::optional<float> AudioEngine::getParameter(const std::string& deviceRef, std::string_view path,
                                               std::string& error) {
    std::lock_guard lock(mutex_);
    auto device = resolve(deviceRef, Direction::Render, error);
    if (!device)
        return std::nullopt;
    auto value = chainFor(device->id).getParameter(path);
    if (!value)
        error = std::format("parametro desconhecido '{}'", path);
    return value;
}

std::vector<DeviceChain::ParameterInfo> AudioEngine::describeParameters(const std::string& deviceRef,
                                                                       std::string& error) {
    std::lock_guard lock(mutex_);
    auto device = resolve(deviceRef, Direction::Render, error);
    if (!device)
        return {};
    return chainFor(device->id).describeParameters();
}

} // namespace eqx::audio
