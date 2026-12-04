#include "eqx/dsp/spectrum.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::dsp {

void fft(std::vector<std::complex<double>>& data, bool inverse) {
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
        const double angle = 2.0 * kPi / static_cast<double>(len) * (inverse ? 1.0 : -1.0);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = data[i + k];
                const auto v = data[i + k + len / 2] * w;
                data[i + k] = u + v;
                data[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
    if (inverse)
        for (auto& x : data)
            x /= static_cast<double>(n);
}

void SpectrumTap::push(const AudioBlock& block) noexcept {
    const int channels = block.numChannels();
    if (channels == 0)
        return;
    std::uint32_t w = write_.load(std::memory_order_relaxed);
    const float scale = 1.0f / static_cast<float>(std::min(channels, 2));
    for (int i = 0; i < block.numSamples(); ++i) {
        float s = block.channel(0)[i];
        if (channels > 1)
            s += block.channel(1)[i];
        ring_[w % kSize] = s * scale;
        ++w;
    }
    write_.store(w, std::memory_order_release);
}

std::vector<float> SpectrumTap::thirdOctaveCentres() {
    std::vector<float> centres;
    for (int k = -17; k <= 13; ++k) // 20 Hz .. 20 kHz around 1 kHz
        centres.push_back(static_cast<float>(1000.0 * std::pow(2.0, k / 3.0)));
    return centres;
}

SpectrumTap::Snapshot SpectrumTap::analyze() const {
    Snapshot snap;
    snap.sampleRate = sampleRate_.load();
    const std::uint32_t end = write_.load(std::memory_order_acquire);
    std::array<float, kSize> samples;
    for (int i = 0; i < kSize; ++i)
        samples[static_cast<std::size_t>(i)] = ring_[(end + static_cast<std::uint32_t>(i)) % kSize];

    // Hann window; one-sided power so a full-scale sine reads 0 dB.
    std::vector<std::complex<double>> x(kSize);
    double windowPower = 0.0, sumSquares = 0.0;
    for (int i = 0; i < kSize; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (kSize - 1));
        windowPower += w * w;
        x[static_cast<std::size_t>(i)] = samples[static_cast<std::size_t>(i)] * w;
        sumSquares += static_cast<double>(samples[static_cast<std::size_t>(i)]) * samples[static_cast<std::size_t>(i)];
    }
    fft(x, false);
    snap.rmsDb = static_cast<float>(10.0 * std::log10(sumSquares / kSize + 1e-12));

    const double binHz = snap.sampleRate / kSize;
    snap.bandHz = thirdOctaveCentres();
    const double edge = std::pow(2.0, 1.0 / 6.0);
    for (float centre : snap.bandHz) {
        const double lo = centre / edge, hi = centre * edge;
        double power = 0.0;
        int bins = 0;
        for (int k = std::max(1, static_cast<int>(std::ceil(lo / binHz))); k <= std::min(kSize / 2 - 1, static_cast<int>(hi / binHz)); ++k) {
            power += 2.0 * std::norm(x[static_cast<std::size_t>(k)]) / (kSize * windowPower);
            ++bins;
        }
        if (bins == 0) { // band narrower than a bin (low end): read the nearest bin
            const auto k = std::clamp(static_cast<int>(std::lround(centre / binHz)), 1, kSize / 2 - 1);
            power = 2.0 * std::norm(x[static_cast<std::size_t>(k)]) / (kSize * windowPower);
        }
        snap.bandDb.push_back(static_cast<float>(std::max(-120.0, 10.0 * std::log10(power / 0.5 + 1e-12))));
    }

    constexpr int step = kSize / kWavePoints;
    for (int p = 0; p < kWavePoints; ++p) {
        float peak = 0.0f;
        for (int i = 0; i < step; ++i)
            peak = std::max(peak, std::abs(samples[static_cast<std::size_t>(p * step + i)]));
        snap.wave.push_back(std::min(peak, 1.0f));
    }
    return snap;
}

} // namespace eqx::dsp
