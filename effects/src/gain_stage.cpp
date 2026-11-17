#include "eqx/effects/gain_stage.hpp"

#include "eqx/dsp/math.hpp"

namespace eqx::effects {

float GainStage::targetGain() const noexcept {
    return mute.get() >= 0.5f ? 0.0f : dsp::dbToGain(gain.get());
}

void GainStage::onPrepare(const dsp::ProcessSpec& spec) {
    linearGain_.reset(spec.sampleRate, 0.03, targetGain());
}

void GainStage::onReset() noexcept { linearGain_.snapToTarget(); }

void GainStage::processBlock(dsp::AudioBlock& block) noexcept {
    linearGain_.setTarget(targetGain());

    if (!linearGain_.isSmoothing()) {
        const float g = linearGain_.current();
        if (g == 1.0f)
            return;
        for (int c = 0; c < block.numChannels(); ++c) {
            float* data = block.channel(c);
            for (int i = 0; i < block.numSamples(); ++i)
                data[i] *= g;
        }
        return;
    }

    // Ramp: advance once per sample, apply the same gain to every channel.
    const int n = block.numSamples();
    for (int i = 0; i < n; ++i) {
        const float g = linearGain_.next();
        for (int c = 0; c < block.numChannels(); ++c)
            block.channel(c)[i] *= g;
    }
}

} // namespace eqx::effects
