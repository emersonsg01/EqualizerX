#pragma once

#include <vector>

namespace eqx::dsp {

// Asynchronous sample-rate converter (spec 5.3, ASRC).
//
// Band-limited interpolation with a Kaiser-windowed sinc kernel (64 taps,
// 512 interpolated phases), arbitrary ratio, and a fine rate adjustment used
// to follow clock drift between devices without dropping samples.
//
// Pull model, interleaved samples:
//   const int need = r.inputFramesNeeded(outFrames);
//   ... read exactly `need` frames from the source ...
//   r.process(input, need, output, outFrames);
//
// prepare() allocates; everything else is real-time safe.
class Resampler {
public:
    static constexpr int kHalfTaps = 32;
    static constexpr int kTaps = 2 * kHalfTaps;
    static constexpr int kPhases = 512;

    void prepare(int channels, double inputRate, double outputRate, int maxOutputFrames);
    void reset() noexcept;

    // Multiplies the nominal ratio (inputRate / outputRate). > 1 consumes input faster.
    void setRateAdjust(double adjust) noexcept { step_ = baseStep_ * adjust; }
    [[nodiscard]] double rateAdjust() const noexcept { return step_ / baseStep_; }

    [[nodiscard]] int inputFramesNeeded(int outputFrames) const noexcept;
    // Upper bound of inputFramesNeeded() for buffer sizing (with +-1% adjust).
    [[nodiscard]] int maxInputFrames(int outputFrames) const noexcept;

    void process(const float* input, int inputFrames, float* output, int outputFrames) noexcept;

    [[nodiscard]] int channels() const noexcept { return channels_; }
    [[nodiscard]] double inputRate() const noexcept { return inputRate_; }
    [[nodiscard]] double outputRate() const noexcept { return outputRate_; }
    // Group delay of the kernel, in input frames.
    [[nodiscard]] static constexpr int latencyFrames() noexcept { return kHalfTaps; }

private:
    int channels_ = 0;
    double inputRate_ = 0.0;
    double outputRate_ = 0.0;
    double baseStep_ = 1.0;
    double step_ = 1.0;
    double position_ = 0.0;  // read position (input frames) within history_
    int buffered_ = 0;       // frames currently in history_
    int capacityFrames_ = 0;
    std::vector<float> history_; // interleaved
    std::vector<float> table_;   // (kPhases + 1) rows of kTaps coefficients
};

} // namespace eqx::dsp
