#pragma once

#include <cmath>

namespace eqx::effects::detail {

// Harmonic generator shared by the bass and treble enhancers.
// tanh() adds odd harmonics, the rectified branch adds even harmonics (its DC
// is removed by the high-pass filters that follow). drive in [0, 1].
inline float generateHarmonics(float x, float drive) noexcept {
    const float k = 1.0f + drive * 15.0f;
    const float odd = std::tanh(k * x);
    const float even = std::tanh(k * std::abs(x));
    return 0.5f * (odd + even) / (1.0f + drive);
}

} // namespace eqx::effects::detail
