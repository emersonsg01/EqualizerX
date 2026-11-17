#include "eqx/effects/loudness.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::effects {
namespace {

constexpr float kGateDb = -60.0f;        // below this, leveling holds its gain (no noise pumping)
constexpr float kMaxCutDb = -12.0f;      // maximum reduction for loud material
constexpr float kCeiling = 0.9f;         // soft safety ceiling starts here
constexpr double kEnvelopeSeconds = 0.3; // RMS integration time
constexpr double kAttackSeconds = 0.1;   // gain reduction speed
constexpr double kReleaseSeconds = 2.0;  // gain increase speed

double onePoleCoef(double seconds, double sampleRate, int interval = 1) {
    return 1.0 - std::exp(-static_cast<double>(interval) / (seconds * sampleRate));
}

float softCeiling(float x) noexcept {
    const float magnitude = std::abs(x);
    if (magnitude <= kCeiling)
        return x;
    const float headroom = 1.0f - kCeiling;
    const float shaped = kCeiling + headroom * std::tanh((magnitude - kCeiling) / headroom);
    return std::copysign(shaped, x);
}

} // namespace

float Loudness::compensationLowGainDb(float volumeDb, float amountValue) noexcept {
    return std::min(15.0f, std::max(0.0f, -volumeDb) * 0.3f * amountValue);
}

float Loudness::compensationHighGainDb(float volumeDb, float amountValue) noexcept {
    return std::min(8.0f, std::max(0.0f, -volumeDb) * 0.12f * amountValue);
}

void Loudness::onPrepare(const dsp::ProcessSpec& spec) {
    lowGainSmoothed_.reset(spec.sampleRate, 0.1, 0.0f);
    highGainSmoothed_.reset(spec.sampleRate, 0.1, 0.0f);
    envelopeCoef_ = onePoleCoef(kEnvelopeSeconds, spec.sampleRate);
    attackCoef_ = onePoleCoef(kAttackSeconds, spec.sampleRate, dsp::kControlInterval);
    releaseCoef_ = onePoleCoef(kReleaseSeconds, spec.sampleRate, dsp::kControlInterval);
}

void Loudness::onReset() noexcept {
    for (auto& f : lowShelves_)
        f.reset();
    for (auto& f : highShelves_)
        f.reset();
    lowGainSmoothed_.setTarget(compensationLowGainDb(volume.get(), amount.get()));
    highGainSmoothed_.setTarget(compensationHighGainDb(volume.get(), amount.get()));
    lowGainSmoothed_.snapToTarget();
    highGainSmoothed_.snapToTarget();
    dirty_ = true;
    envelope_ = 0.0;
    levelingGainDb_ = 0.0f;
}

void Loudness::processBlock(dsp::AudioBlock& block) noexcept {
    const int requestedMode = mode.get() >= 0.5f ? Equalization : Compensation;
    if (requestedMode != activeMode_) {
        activeMode_ = requestedMode;
        onReset();
    }

    if (activeMode_ == Compensation)
        processCompensation(block);
    else
        processEqualization(block);
}

void Loudness::processCompensation(dsp::AudioBlock& block) noexcept {
    lowGainSmoothed_.setTarget(compensationLowGainDb(volume.get(), amount.get()));
    highGainSmoothed_.setTarget(compensationHighGainDb(volume.get(), amount.get()));

    const double sr = spec().sampleRate;
    const int n = block.numSamples();
    for (int start = 0; start < n; start += dsp::kControlInterval) {
        const int len = std::min(dsp::kControlInterval, n - start);

        if (dirty_ || lowGainSmoothed_.isSmoothing() || highGainSmoothed_.isSmoothing()) {
            const auto low = dsp::BiquadCoefficients::lowShelf(sr, kLowShelfHz, dsp::kButterworthQ,
                                                               lowGainSmoothed_.skip(len));
            const auto high = dsp::BiquadCoefficients::highShelf(
                sr, kHighShelfHz, dsp::kButterworthQ, highGainSmoothed_.skip(len));
            for (int c = 0; c < block.numChannels(); ++c) {
                lowShelves_[static_cast<std::size_t>(c)].setCoefficients(low);
                highShelves_[static_cast<std::size_t>(c)].setCoefficients(high);
            }
            dirty_ = false;
        }

        for (int c = 0; c < block.numChannels(); ++c) {
            auto& low = lowShelves_[static_cast<std::size_t>(c)];
            auto& high = highShelves_[static_cast<std::size_t>(c)];
            float* data = block.channel(c) + start;
            for (int i = 0; i < len; ++i)
                data[i] = high.process(low.process(data[i]));
        }
    }
}

void Loudness::processEqualization(dsp::AudioBlock& block) noexcept {
    const float targetDb = target.get();
    const float maxGainDb = maxGain.get();
    const float amountValue = amount.get();
    const int channels = block.numChannels();
    const int n = block.numSamples();

    for (int start = 0; start < n; start += dsp::kControlInterval) {
        const int len = std::min(dsp::kControlInterval, n - start);

        // Linked-channel RMS envelope.
        for (int i = 0; i < len; ++i) {
            double power = 0.0;
            for (int c = 0; c < channels; ++c) {
                const double s = block.channel(c)[start + i];
                power += s * s;
            }
            power /= std::max(channels, 1);
            envelope_ += (power - envelope_) * envelopeCoef_;
        }

        const float levelDb = static_cast<float>(10.0 * std::log10(envelope_ + 1.0e-12));
        float desiredDb = levelingGainDb_;
        if (levelDb > kGateDb)
            desiredDb = std::clamp((targetDb - levelDb) * amountValue, kMaxCutDb, maxGainDb);

        const float previousDb = levelingGainDb_;
        const double coef = desiredDb < levelingGainDb_ ? attackCoef_ : releaseCoef_;
        levelingGainDb_ += static_cast<float>((desiredDb - levelingGainDb_) * coef);

        // Ramp the linear gain across the interval.
        const float g0 = dsp::dbToGain(previousDb);
        const float g1 = dsp::dbToGain(levelingGainDb_);
        for (int c = 0; c < channels; ++c) {
            float* data = block.channel(c) + start;
            for (int i = 0; i < len; ++i) {
                const float t = static_cast<float>(i + 1) / static_cast<float>(len);
                data[i] = softCeiling(data[i] * (g0 + (g1 - g0) * t));
            }
        }
    }
}

} // namespace eqx::effects
