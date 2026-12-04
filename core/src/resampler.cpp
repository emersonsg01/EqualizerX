#include "eqx/dsp/resampler.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace eqx::dsp {
namespace {

constexpr double kKaiserBeta = 9.0;
constexpr double kCutoffMargin = 0.93; // passband edge as a fraction of the lower Nyquist

double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = x * x / 4.0;
    for (int k = 1; k < 64; ++k) {
        term *= q / (k * k);
        sum += term;
        if (term < sum * 1e-12)
            break;
    }
    return sum;
}

} // namespace

void Resampler::prepare(int channels, double inputRate, double outputRate, int maxOutputFrames) {
    channels_ = std::max(channels, 1);
    inputRate_ = inputRate;
    outputRate_ = outputRate;
    baseStep_ = inputRate / outputRate;
    step_ = baseStep_;

    // Low-pass at the lower of the two Nyquist frequencies (anti-aliasing when
    // downsampling, anti-imaging when upsampling).
    const double cutoff = std::min(1.0, outputRate / inputRate) * kCutoffMargin;
    const double i0Beta = besselI0(kKaiserBeta);

    table_.assign(static_cast<std::size_t>((kPhases + 1) * kTaps), 0.0f);
    for (int p = 0; p <= kPhases; ++p) {
        const double frac = static_cast<double>(p) / kPhases;
        double sum = 0.0;
        float* row = &table_[static_cast<std::size_t>(p * kTaps)];
        for (int k = 0; k < kTaps; ++k) {
            const double d = (k - kHalfTaps + 1) - frac; // distance from the output instant
            const double x = cutoff * d;
            const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x);
            const double w = d / kHalfTaps;
            const double window = std::abs(w) >= 1.0 ? 0.0 : besselI0(kKaiserBeta * std::sqrt(1.0 - w * w)) / i0Beta;
            const double h = cutoff * sinc * window;
            row[k] = static_cast<float>(h);
            sum += h;
        }
        for (int k = 0; k < kTaps; ++k) // unity DC gain for every phase
            row[k] = static_cast<float>(row[k] / sum);
    }

    capacityFrames_ = maxInputFrames(maxOutputFrames) + kTaps + 8;
    history_.assign(static_cast<std::size_t>(capacityFrames_) * static_cast<std::size_t>(channels_), 0.0f);
    reset();
}

void Resampler::reset() noexcept {
    std::fill(history_.begin(), history_.end(), 0.0f);
    // Start with kHalfTaps frames of silence so the first output has full history.
    buffered_ = kHalfTaps;
    position_ = kHalfTaps - 1;
    step_ = baseStep_;
}

int Resampler::inputFramesNeeded(int outputFrames) const noexcept {
    if (outputFrames <= 0)
        return 0;
    const double last = position_ + (outputFrames - 1) * step_;
    const int required = static_cast<int>(std::floor(last)) + kHalfTaps + 1;
    return std::max(0, required - buffered_);
}

int Resampler::maxInputFrames(int outputFrames) const noexcept {
    return static_cast<int>(std::ceil(outputFrames * baseStep_ * 1.01)) + kTaps + 2;
}

void Resampler::process(const float* input, int inputFrames, float* output, int outputFrames) noexcept {
    const int ch = channels_;

    // Append the new input to the history.
    inputFrames = std::clamp(inputFrames, 0, capacityFrames_ - buffered_);
    std::memcpy(&history_[static_cast<std::size_t>(buffered_ * ch)], input,
                sizeof(float) * static_cast<std::size_t>(inputFrames * ch));
    buffered_ += inputFrames;

    for (int j = 0; j < outputFrames; ++j) {
        const double ip = std::floor(position_);
        const double scaled = (position_ - ip) * kPhases;
        const int phase = static_cast<int>(scaled);
        const auto blend = static_cast<float>(scaled - phase);
        const int first = static_cast<int>(ip) - kHalfTaps + 1;

        float* out = output + static_cast<std::size_t>(j * ch);
        if (first < 0 || first + kTaps > buffered_) { // caller supplied too little input
            std::fill_n(out, ch, 0.0f);
            position_ += step_;
            continue;
        }

        // Interpolate the kernel between the two nearest phases once, then one
        // multiply-add per tap and channel. Four accumulators break the add
        // dependency chain so the CPU can pipeline (and vectorise) the loop.
        const float* rowA = &table_[static_cast<std::size_t>(phase * kTaps)];
        const float* rowB = rowA + kTaps;
        alignas(32) float kernel[kTaps];
        for (int k = 0; k < kTaps; ++k)
            kernel[k] = rowA[k] + (rowB[k] - rowA[k]) * blend;
        const float* x = &history_[static_cast<std::size_t>(first * ch)];
        if (ch == 2) {
            float l0 = 0, l1 = 0, l2 = 0, l3 = 0, r0 = 0, r1 = 0, r2 = 0, r3 = 0;
            for (int k = 0; k < kTaps; k += 4) {
                const float* p = x + 2 * k;
                l0 += p[0] * kernel[k];     r0 += p[1] * kernel[k];
                l1 += p[2] * kernel[k + 1]; r1 += p[3] * kernel[k + 1];
                l2 += p[4] * kernel[k + 2]; r2 += p[5] * kernel[k + 2];
                l3 += p[6] * kernel[k + 3]; r3 += p[7] * kernel[k + 3];
            }
            out[0] = (l0 + l1) + (l2 + l3);
            out[1] = (r0 + r1) + (r2 + r3);
        } else {
            for (int c = 0; c < ch; ++c) {
                float a0 = 0, a1 = 0, a2 = 0, a3 = 0;
                for (int k = 0; k < kTaps; k += 4) {
                    a0 += x[k * ch + c] * kernel[k];
                    a1 += x[(k + 1) * ch + c] * kernel[k + 1];
                    a2 += x[(k + 2) * ch + c] * kernel[k + 2];
                    a3 += x[(k + 3) * ch + c] * kernel[k + 3];
                }
                out[c] = (a0 + a1) + (a2 + a3);
            }
        }
        position_ += step_;
    }

    // Drop input that no future output needs.
    const int consumed = static_cast<int>(std::floor(position_)) - (kHalfTaps - 1);
    if (consumed > 0) {
        const int keep = std::max(buffered_ - consumed, 0);
        std::memmove(history_.data(), &history_[static_cast<std::size_t>(std::min(consumed, buffered_) * ch)],
                     sizeof(float) * static_cast<std::size_t>(keep * ch));
        buffered_ = keep;
        position_ -= consumed;
    }
}

} // namespace eqx::dsp
