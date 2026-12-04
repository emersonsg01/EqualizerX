#include "eqx/effects/sync_delay.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::effects {

void SyncDelay::onPrepare(const dsp::ProcessSpec& spec) {
    size_ = static_cast<std::size_t>(std::ceil(kMaxDelayMs * 0.001 * spec.sampleRate)) +
            static_cast<std::size_t>(spec.maxBlockSize) + 4;
    buffer_.assign(size_ * static_cast<std::size_t>(spec.numChannels), 0.0f);
    delaySamples_.reset(spec.sampleRate, 0.15, static_cast<float>(delay.get() * 0.001 * spec.sampleRate));
}

void SyncDelay::onReset() noexcept {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    writeIndex_ = 0;
    delaySamples_.snapToTarget();
}

void SyncDelay::processBlock(dsp::AudioBlock& block) noexcept {
    if (size_ == 0)
        return;
    delaySamples_.setTarget(static_cast<float>(delay.get() * 0.001 * spec().sampleRate));

    const int n = block.numSamples();
    const int channels = std::min(block.numChannels(), spec().numChannels);

    // Fast path: no delay and nothing gliding. Still record history so a delay
    // set later starts from real audio instead of silence.
    const bool passThrough = !delaySamples_.isSmoothing() && delaySamples_.current() < 0.5f;

    for (int i = 0; i < n; ++i) {
        const float d = passThrough ? 0.0f : delaySamples_.next();
        const double readPos = static_cast<double>(writeIndex_) + static_cast<double>(size_) - d;
        const double whole = std::floor(readPos);
        const auto frac = static_cast<float>(readPos - whole);
        // readPos lies between i0 (older) and i1 (one sample newer)
        const std::size_t i0 = static_cast<std::size_t>(whole) % size_;
        const std::size_t i1 = (i0 + 1) % size_;

        for (int c = 0; c < channels; ++c) {
            float* line = &buffer_[static_cast<std::size_t>(c) * size_];
            float* data = block.channel(c);
            line[writeIndex_] = data[i];
            if (!passThrough)
                data[i] = line[i0] + (line[i1] - line[i0]) * frac;
        }
        writeIndex_ = (writeIndex_ + 1) % size_;
    }
}

} // namespace eqx::effects
