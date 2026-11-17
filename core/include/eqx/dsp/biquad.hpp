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

private:
    BiquadCoefficients c_;
    double z1_ = 0.0;
    double z2_ = 0.0;
};

} // namespace eqx::dsp
