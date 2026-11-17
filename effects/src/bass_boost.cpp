#include "eqx/effects/bass_boost.hpp"

#include <algorithm>

namespace eqx::effects {

void BassBoost::onPrepare(const dsp::ProcessSpec& spec) {
    frequencySmoothed_.reset(spec.sampleRate, 0.05, frequency.get());
    gainSmoothed_.reset(spec.sampleRate, 0.05, gain.get());
    qSmoothed_.reset(spec.sampleRate, 0.05, q.get());
}

void BassBoost::onReset() noexcept {
    for (auto& filter : filters_)
        filter.reset();
    frequencySmoothed_.setTarget(frequency.get());
    gainSmoothed_.setTarget(gain.get());
    qSmoothed_.setTarget(q.get());
    frequencySmoothed_.snapToTarget();
    gainSmoothed_.snapToTarget();
    qSmoothed_.snapToTarget();
    dirty_ = true;
}

void BassBoost::processBlock(dsp::AudioBlock& block) noexcept {
    frequencySmoothed_.setTarget(frequency.get());
    gainSmoothed_.setTarget(gain.get());
    qSmoothed_.setTarget(q.get());

    const double sampleRate = spec().sampleRate;
    const int n = block.numSamples();
    for (int start = 0; start < n; start += dsp::kControlInterval) {
        const int len = std::min(dsp::kControlInterval, n - start);

        if (dirty_ || frequencySmoothed_.isSmoothing() || gainSmoothed_.isSmoothing() ||
            qSmoothed_.isSmoothing()) {
            const auto coefficients = dsp::BiquadCoefficients::lowShelf(
                sampleRate, frequencySmoothed_.skip(len), qSmoothed_.skip(len),
                gainSmoothed_.skip(len));
            for (int c = 0; c < block.numChannels(); ++c)
                filters_[static_cast<std::size_t>(c)].setCoefficients(coefficients);
            dirty_ = false;
        }

        for (int c = 0; c < block.numChannels(); ++c) {
            auto& filter = filters_[static_cast<std::size_t>(c)];
            float* data = block.channel(c) + start;
            for (int i = 0; i < len; ++i)
                data[i] = filter.process(data[i]);
        }
    }
}

} // namespace eqx::effects
