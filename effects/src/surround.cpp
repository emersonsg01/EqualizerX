#include "eqx/effects/surround.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::effects {

void Surround::onPrepare(const dsp::ProcessSpec& spec) {
    widthSmoothed_.reset(spec.sampleRate, 0.05, width.get());
    depthSmoothed_.reset(spec.sampleRate, 0.05, depth.get());
    delaySmoothed_.reset(spec.sampleRate, 0.2, delay.get());

    const auto maxDelaySamples =
        static_cast<std::size_t>(std::ceil(delay.maxValue() * 0.001 * spec.sampleRate));
    delayLine_.assign(maxDelaySamples + 2, 0.0f);

    ambienceHighPass_.setCoefficients(
        dsp::BiquadCoefficients::highPass(spec.sampleRate, 200.0, dsp::kButterworthQ));
    ambienceLowPass_.setCoefficients(
        dsp::BiquadCoefficients::lowPass(spec.sampleRate, 6000.0, dsp::kButterworthQ));
}

void Surround::onReset() noexcept {
    std::fill(delayLine_.begin(), delayLine_.end(), 0.0f);
    writeIndex_ = 0;
    ambienceHighPass_.reset();
    ambienceLowPass_.reset();
    for (auto* s : {&widthSmoothed_, &depthSmoothed_, &delaySmoothed_})
        s->snapToTarget();
}

void Surround::processBlock(dsp::AudioBlock& block) noexcept {
    if (block.numChannels() != 2 || delayLine_.empty())
        return;

    widthSmoothed_.setTarget(width.get());
    depthSmoothed_.setTarget(depth.get());
    delaySmoothed_.setTarget(delay.get());

    const double samplesPerMs = spec().sampleRate * 0.001;
    const std::size_t size = delayLine_.size();
    float* left = block.channel(0);
    float* right = block.channel(1);

    for (int i = 0; i < block.numSamples(); ++i) {
        const float widthValue = widthSmoothed_.next();
        const float depthValue = depthSmoothed_.next();
        const double delaySamples = delaySmoothed_.next() * samplesPerMs;

        const float mid = 0.5f * (left[i] + right[i]);
        const float side = 0.5f * (left[i] - right[i]);

        delayLine_[writeIndex_] = side;

        // Fractional read (linear interpolation) so delay changes do not click.
        // readPos lies between index0 (older) and index1 (newer sample).
        const double readPos =
            static_cast<double>(writeIndex_) + static_cast<double>(size) - delaySamples;
        const double whole = std::floor(readPos);
        const auto frac = static_cast<float>(readPos - whole);
        const std::size_t index0 = static_cast<std::size_t>(whole) % size;
        const std::size_t index1 = (index0 + 1) % size;
        const float delayed = delayLine_[index0] + (delayLine_[index1] - delayLine_[index0]) * frac;

        writeIndex_ = (writeIndex_ + 1) % size;

        const float ambience =
            depthValue * ambienceLowPass_.process(ambienceHighPass_.process(delayed));
        const float wideSide = side * widthValue;

        left[i] = mid + wideSide + ambience;
        right[i] = mid - wideSide - ambience;
    }
}

} // namespace eqx::effects
