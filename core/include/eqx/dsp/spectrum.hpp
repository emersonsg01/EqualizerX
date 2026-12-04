#pragma once

#include "eqx/dsp/audio_block.hpp"

#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <vector>

namespace eqx::dsp {

// In-place iterative radix-2 FFT. data.size() must be a power of two.
void fft(std::vector<std::complex<double>>& data, bool inverse);

// Visualizer tap (spec 12.1 "Visualizer"): the audio thread pushes what a
// device really plays; any other thread can analyse the latest 4096 samples
// (lock-free, a torn read only shows as a slightly smeared frame).
class SpectrumTap {
public:
    static constexpr int kSize = 4096;
    static constexpr int kWavePoints = 256;

    struct Snapshot {
        double sampleRate = 0.0;
        std::vector<float> bandHz;  // 1/3-octave centres, 20 Hz .. 20 kHz
        std::vector<float> bandDb;  // level per band, dB relative to a full-scale sine
        std::vector<float> wave;    // envelope of the last kSize samples (peak, 0..1)
        float rmsDb = -120.0f;
    };

    void prepare(double sampleRate) noexcept { sampleRate_.store(sampleRate); }
    void push(const AudioBlock& block) noexcept; // audio thread (mono mix)
    [[nodiscard]] Snapshot analyze() const;

    [[nodiscard]] static std::vector<float> thirdOctaveCentres();

private:
    std::array<float, kSize> ring_{};
    std::atomic<std::uint32_t> write_{0};
    std::atomic<double> sampleRate_{48000.0};
};

} // namespace eqx::dsp
