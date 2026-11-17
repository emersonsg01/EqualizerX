#pragma once

#include <algorithm>

namespace eqx::dsp {

// Linear ramp towards a target, used to change parameters without zipper noise.
// Audio-thread only.
class SmoothedValue {
public:
    void reset(double sampleRate, double rampSeconds, float initial) noexcept {
        rampSamples_ = std::max(1, static_cast<int>(sampleRate * rampSeconds));
        current_ = target_ = initial;
        remaining_ = 0;
    }

    void setTarget(float target) noexcept {
        if (target == target_)
            return;
        target_ = target;
        remaining_ = rampSamples_;
        step_ = (target_ - current_) / static_cast<float>(remaining_);
    }

    void snapToTarget() noexcept {
        current_ = target_;
        remaining_ = 0;
    }

    float next() noexcept { return skip(1); }

    // Advance n samples and return the value reached.
    float skip(int samples) noexcept {
        if (remaining_ <= 0)
            return current_;
        if (samples >= remaining_) {
            snapToTarget();
            return current_;
        }
        current_ += step_ * static_cast<float>(samples);
        remaining_ -= samples;
        return current_;
    }

    [[nodiscard]] bool isSmoothing() const noexcept { return remaining_ > 0; }
    [[nodiscard]] float current() const noexcept { return current_; }
    [[nodiscard]] float target() const noexcept { return target_; }

private:
    float current_ = 0.0f;
    float target_ = 0.0f;
    float step_ = 0.0f;
    int remaining_ = 0;
    int rampSamples_ = 1;
};

} // namespace eqx::dsp
