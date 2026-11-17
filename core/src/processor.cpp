#include "eqx/dsp/processor.hpp"

#include <algorithm>

namespace eqx::dsp {

void Processor::prepare(const ProcessSpec& spec) {
    spec_ = spec;
    spec_.numChannels = std::clamp(spec.numChannels, 1, kMaxChannels);
    spec_.maxBlockSize = std::max(spec.maxBlockSize, 1);
    dry_.setSize(spec_.numChannels, spec_.maxBlockSize);
    active_ = !bypassed_.load();
    onPrepare(spec_);
    onReset();
    prepared_ = true;
}

Parameter* Processor::findParameter(std::string_view parameterId) noexcept {
    for (Parameter* parameter : parameters()) {
        if (parameter->id() == parameterId)
            return parameter;
    }
    return nullptr;
}

void Processor::process(AudioBlock block) noexcept {
    if (!prepared_)
        return;
    block = block.withChannels(std::min(block.numChannels(), spec_.numChannels));

    const int total = block.numSamples();
    for (int start = 0; start < total; start += spec_.maxBlockSize) {
        AudioBlock chunk = block.slice(start, std::min(spec_.maxBlockSize, total - start));
        processChunk(chunk);
    }
}

void Processor::processChunk(AudioBlock& chunk) noexcept {
    const bool wantActive = !bypassed_.load(std::memory_order_relaxed);

    if (!wantActive && !active_)
        return; // bypassed: audio passes untouched
    if (wantActive && active_) {
        processBlock(chunk);
        return;
    }

    // Bypass state changed: crossfade between dry and processed signal.
    const AudioBlock dry = dry_.block().withChannels(chunk.numChannels()).slice(0, chunk.numSamples());
    dry.copyFrom(chunk);
    if (wantActive)
        onReset(); // state went stale while bypassed

    processBlock(chunk);

    const int n = chunk.numSamples();
    for (int c = 0; c < chunk.numChannels(); ++c) {
        float* wet = chunk.channel(c);
        const float* original = dry.channel(c);
        for (int i = 0; i < n; ++i) {
            const float t = static_cast<float>(i + 1) / static_cast<float>(n);
            const float wetAmount = wantActive ? t : 1.0f - t;
            wet[i] = original[i] + (wet[i] - original[i]) * wetAmount;
        }
    }
    active_ = wantActive;
}

} // namespace eqx::dsp
