#include "eqx/effects/treble_enhancer.hpp"

#include "harmonics.hpp"

#include <algorithm>

namespace eqx::effects {

void TrebleEnhancer::onPrepare(const dsp::ProcessSpec& spec) {
    frequencySmoothed_.reset(spec.sampleRate, 0.05, frequency.get());
    driveSmoothed_.reset(spec.sampleRate, 0.05, drive.get());
    mixSmoothed_.reset(spec.sampleRate, 0.05, mix.get());
}

void TrebleEnhancer::onReset() noexcept {
    for (auto& ch : channels_) {
        ch.isolate1.reset();
        ch.isolate2.reset();
        ch.clean1.reset();
        ch.clean2.reset();
    }
    for (auto* s : {&frequencySmoothed_, &driveSmoothed_, &mixSmoothed_})
        s->snapToTarget();
    dirty_ = true;
}

void TrebleEnhancer::updateCoefficients(float freq) noexcept {
    const auto hp =
        dsp::BiquadCoefficients::highPass(spec().sampleRate, freq, dsp::kButterworthQ);
    for (auto& ch : channels_) {
        ch.isolate1.setCoefficients(hp);
        ch.isolate2.setCoefficients(hp);
        ch.clean1.setCoefficients(hp);
        ch.clean2.setCoefficients(hp);
    }
}

void TrebleEnhancer::processBlock(dsp::AudioBlock& block) noexcept {
    frequencySmoothed_.setTarget(frequency.get());
    driveSmoothed_.setTarget(drive.get());
    mixSmoothed_.setTarget(mix.get());

    const int n = block.numSamples();
    for (int start = 0; start < n; start += dsp::kControlInterval) {
        const int len = std::min(dsp::kControlInterval, n - start);

        if (dirty_ || frequencySmoothed_.isSmoothing()) {
            updateCoefficients(frequencySmoothed_.skip(len));
            dirty_ = false;
        }
        const float driveValue = driveSmoothed_.skip(len);
        const float mixValue = mixSmoothed_.skip(len);

        for (int c = 0; c < block.numChannels(); ++c) {
            auto& ch = channels_[static_cast<std::size_t>(c)];
            float* data = block.channel(c) + start;
            for (int i = 0; i < len; ++i) {
                const float high = ch.isolate2.process(ch.isolate1.process(data[i]));
                float harmonics = detail::generateHarmonics(high, driveValue);
                harmonics = ch.clean2.process(ch.clean1.process(harmonics));
                data[i] += mixValue * harmonics;
            }
        }
    }
}

} // namespace eqx::effects
