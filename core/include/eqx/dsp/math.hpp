#pragma once

#include <algorithm>
#include <cmath>

namespace eqx::dsp {

inline constexpr double kPi = 3.14159265358979323846;

[[nodiscard]] inline float dbToGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }

[[nodiscard]] inline float gainToDb(float gain) noexcept {
    return 20.0f * std::log10(std::max(gain, 1.0e-12f));
}

} // namespace eqx::dsp
