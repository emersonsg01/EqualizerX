#pragma once

#include <algorithm>
#include <atomic>
#include <string_view>

namespace eqx::dsp {

// Automatable effect parameter. set() may be called from any thread (UI, IPC,
// presets); the audio thread reads the latest value with get() and smooths it.
class Parameter {
public:
    Parameter(std::string_view id, std::string_view unit, float minValue, float maxValue,
              float defaultValue) noexcept
        : id_(id), unit_(unit), min_(minValue), max_(maxValue),
          default_(std::clamp(defaultValue, minValue, maxValue)), value_(default_) {}

    Parameter(const Parameter&) = delete;
    Parameter& operator=(const Parameter&) = delete;

    void set(float value) noexcept {
        value_.store(std::clamp(value, min_, max_), std::memory_order_relaxed);
    }
    [[nodiscard]] float get() const noexcept { return value_.load(std::memory_order_relaxed); }
    void resetToDefault() noexcept { set(default_); }

    [[nodiscard]] std::string_view id() const noexcept { return id_; }
    [[nodiscard]] std::string_view unit() const noexcept { return unit_; }
    [[nodiscard]] float minValue() const noexcept { return min_; }
    [[nodiscard]] float maxValue() const noexcept { return max_; }
    [[nodiscard]] float defaultValue() const noexcept { return default_; }

private:
    std::string_view id_;
    std::string_view unit_;
    float min_;
    float max_;
    float default_;
    std::atomic<float> value_;
};

} // namespace eqx::dsp
