#include "eqx/effects/dynamics.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::effects {
namespace {

float coefficient(float milliseconds, double sampleRate) {
    return static_cast<float>(1.0 - std::exp(-1.0 / (std::max(milliseconds, 0.01f) * 0.001 * sampleRate)));
}

} // namespace

// ------------------------------------------------------------------ Compressor

float Compressor::gainReductionDb(float levelDb, float thresholdDb, float ratioValue, float kneeDb) noexcept {
    const float over = levelDb - thresholdDb;
    const float slope = 1.0f / ratioValue - 1.0f; // <= 0
    if (kneeDb > 0.0f && std::abs(over) <= kneeDb * 0.5f) {
        const float x = over + kneeDb * 0.5f; // quadratic soft knee
        return slope * x * x / (2.0f * kneeDb);
    }
    return over > 0.0f ? slope * over : 0.0f;
}

void Compressor::onPrepare(const dsp::ProcessSpec&) {}

void Compressor::onReset() noexcept {
    envelope_ = 0.0f;
    reductionDb_ = 0.0f;
}

void Compressor::processBlock(dsp::AudioBlock& block) noexcept {
    const double sr = spec().sampleRate;
    const float attackCoef = coefficient(attack.get(), sr);
    const float releaseCoef = coefficient(release.get(), sr);
    const float thresholdDb = threshold.get();
    const float ratioValue = ratio.get();
    const float kneeDb = knee.get();
    const float makeupDb = makeup.get();
    const int channels = block.numChannels();

    for (int i = 0; i < block.numSamples(); ++i) {
        float peak = 0.0f; // linked across channels: the stereo image never shifts
        for (int c = 0; c < channels; ++c)
            peak = std::max(peak, std::abs(block.channel(c)[i]));

        envelope_ += (peak - envelope_) * (peak > envelope_ ? attackCoef : releaseCoef);
        const float levelDb = dsp::gainToDb(envelope_);
        reductionDb_ = gainReductionDb(levelDb, thresholdDb, ratioValue, kneeDb);
        const float gain = dsp::dbToGain(reductionDb_ + makeupDb);
        for (int c = 0; c < channels; ++c)
            block.channel(c)[i] *= gain;
    }
}

// ------------------------------------------------------------------ Limiter

void Limiter::onPrepare(const dsp::ProcessSpec& spec) {
    lookahead_ = std::max(1, static_cast<int>(std::lround(kLookaheadMs * 0.001 * spec.sampleRate)));
    channels_ = spec.numChannels;
    delay_.assign(static_cast<std::size_t>(lookahead_ * channels_), 0.0f);
    // One more than the delay: the peak is still in the window when it comes out.
    required_.assign(static_cast<std::size_t>(lookahead_ + 1), 1.0f);
    held_.assign(static_cast<std::size_t>(lookahead_), 1.0f);
}

void Limiter::onReset() noexcept {
    std::fill(delay_.begin(), delay_.end(), 0.0f);
    std::fill(required_.begin(), required_.end(), 1.0f);
    std::fill(held_.begin(), held_.end(), 1.0f);
    heldSum_ = static_cast<float>(lookahead_);
    releaseState_ = 1.0f;
    lastGain_ = 1.0f;
    position_ = 0;
    requiredPosition_ = 0;
}

float Limiter::currentReductionDb() const noexcept { return dsp::gainToDb(lastGain_); }

void Limiter::processBlock(dsp::AudioBlock& block) noexcept {
    if (delay_.empty())
        return;
    const float ceilingLinear = dsp::dbToGain(ceiling.get());
    const float releaseCoef = coefficient(release.get(), spec().sampleRate);
    const int channels = std::min(block.numChannels(), channels_);
    const auto window = static_cast<std::size_t>(lookahead_);

    for (int i = 0; i < block.numSamples(); ++i) {
        const auto pos = static_cast<std::size_t>(position_);

        // Gain this incoming sample needs to stay under the ceiling.
        float peak = 0.0f;
        for (int c = 0; c < channels; ++c)
            peak = std::max(peak, std::abs(block.channel(c)[i]));
        required_[static_cast<std::size_t>(requiredPosition_)] = peak > ceilingLinear ? ceilingLinear / peak : 1.0f;
        requiredPosition_ = (requiredPosition_ + 1) % static_cast<int>(required_.size());

        // Minimum over the look-ahead window (every sample about to come out)...
        float minimum = 1.0f;
        for (float r : required_)
            minimum = std::min(minimum, r);
        // ...released smoothly when it rises again.
        releaseState_ = minimum < releaseState_ ? minimum : releaseState_ + (minimum - releaseState_) * releaseCoef;

        // Moving average over the window: reaches the minimum exactly at the peak.
        heldSum_ += releaseState_ - held_[pos];
        held_[pos] = releaseState_;
        const float gain = std::min(1.0f, heldSum_ / static_cast<float>(window));
        lastGain_ = gain;

        // Output the sample delayed by the look-ahead, input stored in its place.
        for (int c = 0; c < channels; ++c) {
            float& slot = delay_[static_cast<std::size_t>(c) * window + pos];
            const float delayed = slot;
            slot = block.channel(c)[i];
            // Guard against float rounding of the running sum.
            block.channel(c)[i] = std::clamp(delayed * gain, -ceilingLinear, ceilingLinear);
        }
        position_ = (position_ + 1) % lookahead_;
    }
}

} // namespace eqx::effects
