#pragma once

#include <cmath>

namespace eqx::dsp {

inline constexpr double kButterworthQ = 0.70710678118654752440;

// Normalized biquad coefficients (a0 == 1), RBJ "Audio EQ Cookbook" designs.
// Frequencies are clamped to a safe range below Nyquist.
struct BiquadCoefficients {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    [[nodiscard]] static BiquadCoefficients lowPass(double sampleRate, double freq, double q);
    [[nodiscard]] static BiquadCoefficients highPass(double sampleRate, double freq, double q);
    [[nodiscard]] static BiquadCoefficients bandPass(double sampleRate, double freq, double q);
    [[nodiscard]] static BiquadCoefficients notch(double sampleRate, double freq, double q);
    [[nodiscard]] static BiquadCoefficients allPass(double sampleRate, double freq, double q);
    [[nodiscard]] static BiquadCoefficients peaking(double sampleRate, double freq, double q,
                                                    double gainDb);
    [[nodiscard]] static BiquadCoefficients lowShelf(double sampleRate, double freq, double q,
                                                     double gainDb);
    [[nodiscard]] static BiquadCoefficients highShelf(double sampleRate, double freq, double q,
                                                      double gainDb);

    // Frequency response, used by tests and by the UI to draw curves.
    [[nodiscard]] double magnitudeAt(double freq, double sampleRate) const;
    [[nodiscard]] double magnitudeDbAt(double freq, double sampleRate) const;
};

// One biquad section, transposed direct form II, double precision state
// (keeps low-frequency filters stable at 192 kHz). Real-time safe.
class Biquad {
public:
    void setCoefficients(const BiquadCoefficients& coefficients) noexcept { c_ = coefficients; }
    [[nodiscard]] const BiquadCoefficients& coefficients() const noexcept { return c_; }

    void reset() noexcept { z1_ = z2_ = 0.0; }

    float process(float sample) noexcept {
        const double in = sample;
        const double out = c_.b0 * in + z1_;
        z1_ = c_.b1 * in - c_.a1 * out + z2_;
        z2_ = c_.b2 * in - c_.a2 * out;
        // Flush values that would decay into denormals during silence.
        if (std::abs(z1_) < 1.0e-30)
            z1_ = 0.0;
        if (std::abs(z2_) < 1.0e-30)
            z2_ = 0.0;
        return static_cast<float>(out);
    }

    // Whole block in place: coefficients and state stay in registers; the
    // denormal guard runs once per block instead of every sample.
    void processBlock(float* data, int n) noexcept {
        const double b0 = c_.b0, b1 = c_.b1, b2 = c_.b2, a1 = c_.a1, a2 = c_.a2;
        double z1 = z1_, z2 = z2_;
        for (int i = 0; i < n; ++i) {
            const double in = data[i];
            const double out = b0 * in + z1;
            z1 = b1 * in - a1 * out + z2;
            z2 = b2 * in - a2 * out;
            data[i] = static_cast<float>(out);
        }
        z1_ = std::abs(z1) < 1.0e-30 ? 0.0 : z1;
        z2_ = std::abs(z2) < 1.0e-30 ? 0.0 : z2;
    }

    // Two filters with the same coefficients (left/right) in one pass: the two
    // independent recursions overlap in the CPU pipeline.
    static void processStereo(Biquad& left, Biquad& right, float* l, float* r, int n) noexcept {
        const auto& c = left.c_;
        const double b0 = c.b0, b1 = c.b1, b2 = c.b2, a1 = c.a1, a2 = c.a2;
        double lz1 = left.z1_, lz2 = left.z2_, rz1 = right.z1_, rz2 = right.z2_;
        for (int i = 0; i < n; ++i) {
            const double li = l[i], ri = r[i];
            const double lo = b0 * li + lz1;
            const double ro = b0 * ri + rz1;
            lz1 = b1 * li - a1 * lo + lz2;
            rz1 = b1 * ri - a1 * ro + rz2;
            lz2 = b2 * li - a2 * lo;
            rz2 = b2 * ri - a2 * ro;
            l[i] = static_cast<float>(lo);
            r[i] = static_cast<float>(ro);
        }
        auto flush = [](double v) { return std::abs(v) < 1.0e-30 ? 0.0 : v; };
        left.z1_ = flush(lz1);
        left.z2_ = flush(lz2);
        right.z1_ = flush(rz1);
        right.z2_ = flush(rz2);
    }

private:
    BiquadCoefficients c_;
    double z1_ = 0.0;
    double z2_ = 0.0;
};

} // namespace eqx::dsp
