#include "eqx/audio/latency_probe.hpp"

#include "eqx/common/log.hpp"
#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <format>
#include <thread>

namespace eqx::audio {
namespace {

using namespace std::chrono_literals;
using Complex = std::complex<double>;

constexpr double kSweepSeconds = 0.25;
constexpr double kSweepStartHz = 300.0;
constexpr double kSweepEndHz = 6000.0;
constexpr float kSweepAmplitude = 0.32f; // about -10 dBFS
constexpr double kMaxLatencySeconds = 1.2;

std::int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// In-place iterative radix-2 FFT. data.size() must be a power of two.
void fft(std::vector<Complex>& data, bool inverse) {
    const std::size_t n = data.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[i], data[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double angle = 2.0 * dsp::kPi / static_cast<double>(len) * (inverse ? 1.0 : -1.0);
        const Complex step(std::cos(angle), std::sin(angle));
        for (std::size_t i = 0; i < n; i += len) {
            Complex w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const Complex a = data[i + k];
                const Complex b = data[i + k + len / 2] * w;
                data[i + k] = a + b;
                data[i + k + len / 2] = a - b;
                w *= step;
            }
        }
    }
    if (inverse)
        for (auto& v : data)
            v /= static_cast<double>(n);
}

} // namespace

std::vector<float> makeProbeSweep(double sampleRate) {
    const int n = static_cast<int>(kSweepSeconds * sampleRate);
    const int fade = static_cast<int>(0.01 * sampleRate);
    const double k = std::log(kSweepEndHz / kSweepStartHz);
    std::vector<float> sweep(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / sampleRate;
        // Exponential sweep phase: 2*pi*f0*T/k * (e^(k t/T) - 1)
        const double phase = 2.0 * dsp::kPi * kSweepStartHz * kSweepSeconds / k *
                             (std::exp(k * t / kSweepSeconds) - 1.0);
        double gain = 1.0;
        if (i < fade)
            gain = 0.5 - 0.5 * std::cos(dsp::kPi * i / fade);
        else if (i >= n - fade)
            gain = 0.5 - 0.5 * std::cos(dsp::kPi * (n - 1 - i) / fade);
        sweep[static_cast<std::size_t>(i)] = kSweepAmplitude * static_cast<float>(gain * std::sin(phase));
    }
    return sweep;
}

std::optional<SignalMatch> findSignal(std::span<const float> recording, std::span<const float> templ,
                                      int searchFrom, int searchTo, double minConfidence) {
    const int length = static_cast<int>(templ.size());
    searchFrom = std::max(searchFrom, 0);
    searchTo = std::min(searchTo, static_cast<int>(recording.size()) - length);
    if (length == 0 || searchTo <= searchFrom)
        return std::nullopt;

    const int lags = searchTo - searchFrom;
    const int segment = lags + length;
    std::size_t nfft = 1;
    while (nfft < static_cast<std::size_t>(segment + length))
        nfft <<= 1;

    std::vector<Complex> x(nfft), y(nfft);
    for (int i = 0; i < segment; ++i)
        x[static_cast<std::size_t>(i)] = recording[static_cast<std::size_t>(searchFrom + i)];
    for (int i = 0; i < length; ++i)
        y[static_cast<std::size_t>(i)] = templ[static_cast<std::size_t>(i)];
    fft(x, false);
    fft(y, false);
    for (std::size_t i = 0; i < nfft; ++i)
        x[i] *= std::conj(y[i]);
    fft(x, true); // x[k] = sum_i recording[searchFrom + k + i] * templ[i]

    std::vector<double> magnitude(static_cast<std::size_t>(lags));
    int best = 0;
    for (int k = 0; k < lags; ++k) {
        magnitude[static_cast<std::size_t>(k)] = std::abs(x[static_cast<std::size_t>(k)].real());
        if (magnitude[static_cast<std::size_t>(k)] > magnitude[static_cast<std::size_t>(best)])
            best = k;
    }

    std::vector<double> sorted = magnitude;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
    const double median = std::max(sorted[sorted.size() / 2], 1e-12);
    const double confidence = magnitude[static_cast<std::size_t>(best)] / median;
    if (confidence < minConfidence)
        return std::nullopt;

    // Parabolic interpolation around the peak for sub-sample precision.
    double frac = 0.0;
    if (best > 0 && best + 1 < lags) {
        const double a = magnitude[static_cast<std::size_t>(best - 1)];
        const double b = magnitude[static_cast<std::size_t>(best)];
        const double c = magnitude[static_cast<std::size_t>(best + 1)];
        const double denom = a - 2.0 * b + c;
        if (std::abs(denom) > 1e-12)
            frac = std::clamp(0.5 * (a - c) / denom, -0.5, 0.5);
    }
    return SignalMatch{searchFrom + best + frac, confidence};
}

std::optional<ProbeResult> probeOutputLatency(backends::AudioBackend& backend,
                                              const backends::DeviceInfo& output,
                                              const backends::DeviceInfo& microphone,
                                              std::string& error) {
    struct Shared {
        // Microphone side (capture thread)
        std::vector<float> recording;
        std::atomic<int> recorded{0};
        std::atomic<std::int64_t> firstSampleNs{0};
        double micRate = 0.0;
        // Output side (render thread)
        std::vector<float> sweep;
        std::size_t sweepPosition = 0;
        std::atomic<bool> fire{false};
        std::atomic<std::int64_t> emitNs{0};
    } shared;

    auto mic = backend.openCapture(
        microphone.id, false,
        [&shared](const dsp::AudioBlock& block) {
            const int n = block.numSamples();
            if (shared.firstSampleNs.load() == 0 && shared.micRate > 0)
                shared.firstSampleNs.store(nowNs() - static_cast<std::int64_t>(n / shared.micRate * 1e9));
            int index = shared.recorded.load(std::memory_order_relaxed);
            const int capacity = static_cast<int>(shared.recording.size());
            for (int i = 0; i < n && index < capacity; ++i, ++index) {
                float mono = 0.0f;
                for (int c = 0; c < block.numChannels(); ++c)
                    mono += block.channel(c)[i];
                shared.recording[static_cast<std::size_t>(index)] = mono / std::max(block.numChannels(), 1);
            }
            shared.recorded.store(index, std::memory_order_release);
        },
        error);
    if (!mic)
        return std::nullopt;
    shared.micRate = mic->format().sampleRate;
    shared.recording.assign(static_cast<std::size_t>(shared.micRate * 3.0), 0.0f);

    auto out = backend.openRender(
        output.id,
        [&shared](dsp::AudioBlock& block) {
            if (!shared.fire.load(std::memory_order_acquire))
                return; // block is already silent
            if (shared.emitNs.load(std::memory_order_relaxed) == 0)
                shared.emitNs.store(nowNs(), std::memory_order_release);
            for (int i = 0; i < block.numSamples() && shared.sweepPosition < shared.sweep.size(); ++i) {
                const float s = shared.sweep[shared.sweepPosition++];
                for (int c = 0; c < block.numChannels(); ++c)
                    block.channel(c)[i] = s;
            }
        },
        error);
    if (!out)
        return std::nullopt;
    shared.sweep = makeProbeSweep(out->format().sampleRate);

    if (!mic->start() || !out->start()) {
        error = "nao foi possivel iniciar o microfone ou a saida";
        return std::nullopt;
    }
    std::this_thread::sleep_for(400ms); // let both streams settle
    shared.fire.store(true, std::memory_order_release);
    std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>((kSweepSeconds + kMaxLatencySeconds + 0.2) * 1000)));
    out->stop();
    mic->stop();

    const int recorded = shared.recorded.load(std::memory_order_acquire);
    const std::int64_t first = shared.firstSampleNs.load();
    const std::int64_t emit = shared.emitNs.load();
    if (recorded == 0 || first == 0) {
        error = std::format("o microfone '{}' nao entregou audio", microphone.name);
        return std::nullopt;
    }
    if (emit == 0) {
        error = std::format("a saida '{}' nao tocou o sinal de teste", output.name);
        return std::nullopt;
    }

    const double emitIndex = static_cast<double>(emit - first) / 1e9 * shared.micRate;
    const auto templ = makeProbeSweep(shared.micRate);
    const auto match = findSignal(std::span<const float>(shared.recording.data(), static_cast<std::size_t>(recorded)),
                                  templ, static_cast<int>(emitIndex - 0.1 * shared.micRate),
                                  static_cast<int>(emitIndex + kMaxLatencySeconds * shared.micRate));
    if (!match) {
        error = std::format("o microfone nao captou o sinal de '{}': aproxime o aparelho do microfone e "
                            "aumente o volume",
                            output.name);
        return std::nullopt;
    }

    ProbeResult result;
    result.latencyMs = (match->offsetSamples - emitIndex) / shared.micRate * 1000.0;
    result.confidence = match->confidence;
    log::info("Latencia medida de '{}': {:.1f} ms (confianca {:.0f})", output.name, result.latencyMs,
              result.confidence);
    return result;
}

} // namespace eqx::audio
