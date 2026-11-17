#pragma once

// Signal generation and measurement helpers for DSP tests.

#include "eqx/dsp/audio_block.hpp"
#include "eqx/dsp/math.hpp"
#include "eqx/dsp/processor.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::test {

inline constexpr double kSampleRate = 48000.0;
inline constexpr int kBlockSize = 256;

inline dsp::ProcessSpec testSpec(int channels = 2) {
    return {kSampleRate, kBlockSize, channels};
}

// Integer-Hz sines over whole seconds give integer cycles in every half-second
// analysis window when freq is even, so Goertzel measurements are exact.
inline dsp::AudioBuffer makeSine(double freq, float amplitude, double seconds = 1.0,
                                 int channels = 2) {
    const int n = static_cast<int>(seconds * kSampleRate);
    dsp::AudioBuffer buffer(channels, n);
    for (int c = 0; c < channels; ++c) {
        float* data = buffer.channel(c);
        for (int i = 0; i < n; ++i)
            data[i] = amplitude *
                      static_cast<float>(std::sin(2.0 * dsp::kPi * freq * i / kSampleRate));
    }
    return buffer;
}

inline void processInBlocks(dsp::Processor& processor, dsp::AudioBuffer& buffer,
                            int blockSize = kBlockSize) {
    const dsp::AudioBlock all = buffer.block();
    for (int start = 0; start < all.numSamples(); start += blockSize)
        processor.process(all.slice(start, std::min(blockSize, all.numSamples() - start)));
}

inline double rms(const float* data, int n) {
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
        sum += static_cast<double>(data[i]) * data[i];
    return std::sqrt(sum / std::max(n, 1));
}

inline double toDb(double linear) { return 20.0 * std::log10(std::max(linear, 1.0e-12)); }

// Amplitude of the sinusoid at freq (Goertzel).
inline double toneAmplitude(const float* data, int n, double freq) {
    const double w = 2.0 * dsp::kPi * freq / kSampleRate;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < n; ++i) {
        const double s0 = data[i] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return 2.0 * std::sqrt(std::max(power, 0.0)) / n;
}

// Second half of channel `c` (skips filter transients).
struct Tail {
    const float* data;
    int n;
};
inline Tail tail(const dsp::AudioBuffer& buffer, int c = 0) {
    const int half = buffer.numSamples() / 2;
    return {buffer.channel(c) + half, buffer.numSamples() - half};
}

// Steady-state gain in dB of a processor for a sine at freq.
inline double measureGainDb(dsp::Processor& processor, double freq, float amplitude = 0.25f) {
    processor.reset();
    auto buffer = makeSine(freq, amplitude);
    processInBlocks(processor, buffer);
    const auto t = tail(buffer);
    return toDb(rms(t.data, t.n) / (amplitude / std::sqrt(2.0)));
}

} // namespace eqx::test
