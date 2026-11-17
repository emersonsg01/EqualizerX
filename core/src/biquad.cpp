#include "eqx/dsp/biquad.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <complex>

namespace eqx::dsp {
namespace {

struct Prewarp {
    double cosw;
    double alpha;
};

Prewarp prewarp(double sampleRate, double freq, double q) {
    const double f = std::clamp(freq, 1.0, sampleRate * 0.49);
    const double w0 = 2.0 * kPi * f / sampleRate;
    return {std::cos(w0), std::sin(w0) / (2.0 * std::max(q, 1.0e-3))};
}

BiquadCoefficients normalize(double b0, double b1, double b2, double a0, double a1, double a2) {
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

} // namespace

BiquadCoefficients BiquadCoefficients::lowPass(double sampleRate, double freq, double q) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    return normalize((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoefficients BiquadCoefficients::highPass(double sampleRate, double freq, double q) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    return normalize((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoefficients BiquadCoefficients::bandPass(double sampleRate, double freq, double q) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    return normalize(alpha, 0, -alpha, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoefficients BiquadCoefficients::notch(double sampleRate, double freq, double q) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    return normalize(1, -2 * c, 1, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoefficients BiquadCoefficients::allPass(double sampleRate, double freq, double q) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    return normalize(1 - alpha, -2 * c, 1 + alpha, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoefficients BiquadCoefficients::peaking(double sampleRate, double freq, double q,
                                               double gainDb) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    const double a = std::pow(10.0, gainDb / 40.0);
    return normalize(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a);
}

BiquadCoefficients BiquadCoefficients::lowShelf(double sampleRate, double freq, double q,
                                                double gainDb) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    const double a = std::pow(10.0, gainDb / 40.0);
    const double k = 2 * std::sqrt(a) * alpha;
    return normalize(a * ((a + 1) - (a - 1) * c + k), 2 * a * ((a - 1) - (a + 1) * c),
                     a * ((a + 1) - (a - 1) * c - k), (a + 1) + (a - 1) * c + k,
                     -2 * ((a - 1) + (a + 1) * c), (a + 1) + (a - 1) * c - k);
}

BiquadCoefficients BiquadCoefficients::highShelf(double sampleRate, double freq, double q,
                                                 double gainDb) {
    const auto [c, alpha] = prewarp(sampleRate, freq, q);
    const double a = std::pow(10.0, gainDb / 40.0);
    const double k = 2 * std::sqrt(a) * alpha;
    return normalize(a * ((a + 1) + (a - 1) * c + k), -2 * a * ((a - 1) + (a + 1) * c),
                     a * ((a + 1) + (a - 1) * c - k), (a + 1) - (a - 1) * c + k,
                     2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - k);
}

double BiquadCoefficients::magnitudeAt(double freq, double sampleRate) const {
    const double w = 2.0 * kPi * freq / sampleRate;
    const std::complex<double> z1 = std::polar(1.0, -w);
    const std::complex<double> z2 = z1 * z1;
    const auto num = b0 + b1 * z1 + b2 * z2;
    const auto den = 1.0 + a1 * z1 + a2 * z2;
    return std::abs(num / den);
}

double BiquadCoefficients::magnitudeDbAt(double freq, double sampleRate) const {
    return 20.0 * std::log10(std::max(magnitudeAt(freq, sampleRate), 1.0e-12));
}

} // namespace eqx::dsp
