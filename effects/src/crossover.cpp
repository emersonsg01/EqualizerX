#include "eqx/effects/crossover.hpp"

#include <algorithm>
#include <cmath>

namespace eqx::effects {
namespace {

constexpr float kMinRatio = 1.05f; // keep adjacent split points at least this far apart

} // namespace

void Crossover::prepare(const dsp::ProcessSpec& spec) noexcept {
    spec_ = spec;
    spec_.numChannels = std::clamp(spec.numChannels, 1, dsp::kMaxChannels);
    activeBands_ = numBands();
    for (auto& s : frequencySmoothed_)
        s.reset(spec_.sampleRate, 0.05, 1000.0f);
    readTargets(activeBands_ - 1);
    reset();
}

void Crossover::reset() noexcept {
    for (auto& ch : channels_) {
        for (auto& pair : ch.lowPass)
            for (auto& f : pair)
                f.reset();
        for (auto& pair : ch.highPass)
            for (auto& f : pair)
                f.reset();
        for (auto& row : ch.allPass)
            for (auto& f : row)
                f.reset();
    }
    for (auto& s : frequencySmoothed_)
        s.snapToTarget();
    dirty_ = true;
}

int Crossover::numBands() const noexcept {
    return std::clamp(static_cast<int>(std::lround(bands.get())), 2, kMaxBands);
}

float Crossover::splitFrequency(int split) const noexcept {
    return frequencySmoothed_[static_cast<std::size_t>(std::clamp(split, 0, kMaxSplits - 1))].current();
}

void Crossover::readTargets(int splits) noexcept {
    std::array<float, kMaxSplits> f{frequency1.get(), frequency2.get(), frequency3.get()};
    std::sort(f.begin(), f.begin() + splits);

    const auto ceiling = static_cast<float>(spec_.sampleRate * 0.45);
    for (int s = 0; s < splits; ++s) {
        float value = std::min(f[static_cast<std::size_t>(s)], ceiling);
        if (s > 0)
            value = std::max(value, frequencySmoothed_[static_cast<std::size_t>(s - 1)].target() * kMinRatio);
        frequencySmoothed_[static_cast<std::size_t>(s)].setTarget(value);
    }
}

void Crossover::updateCoefficients(int splits, int samples) noexcept {
    const double sr = spec_.sampleRate;
    for (int s = 0; s < splits; ++s) {
        const double f = frequencySmoothed_[static_cast<std::size_t>(s)].skip(samples);
        const auto lp = dsp::BiquadCoefficients::lowPass(sr, f, dsp::kButterworthQ);
        const auto hp = dsp::BiquadCoefficients::highPass(sr, f, dsp::kButterworthQ);
        // LR4 low-pass + high-pass sum to this 2nd-order all-pass.
        const auto ap = dsp::BiquadCoefficients::allPass(sr, f, dsp::kButterworthQ);

        for (int c = 0; c < spec_.numChannels; ++c) {
            auto& ch = channels_[static_cast<std::size_t>(c)];
            const auto si = static_cast<std::size_t>(s);
            ch.lowPass[si][0].setCoefficients(lp);
            ch.lowPass[si][1].setCoefficients(lp);
            ch.highPass[si][0].setCoefficients(hp);
            ch.highPass[si][1].setCoefficients(hp);
            for (int b = 0; b < s; ++b)
                ch.allPass[static_cast<std::size_t>(b)][si].setCoefficients(ap);
        }
    }
}

void Crossover::process(const dsp::AudioBlock& input,
                        std::span<const dsp::AudioBlock> outputs) noexcept {
    const int requestedBands = numBands();
    if (requestedBands != activeBands_) {
        activeBands_ = requestedBands;
        readTargets(activeBands_ - 1);
        reset();
    }
    if (static_cast<int>(outputs.size()) < activeBands_)
        return;

    const int splits = activeBands_ - 1;
    readTargets(splits);

    const int channels = std::min(input.numChannels(), spec_.numChannels);
    const int n = input.numSamples();

    for (int start = 0; start < n; start += dsp::kControlInterval) {
        const int len = std::min(dsp::kControlInterval, n - start);

        bool smoothing = false;
        for (int s = 0; s < splits; ++s)
            smoothing = smoothing || frequencySmoothed_[static_cast<std::size_t>(s)].isSmoothing();
        if (dirty_ || smoothing) {
            updateCoefficients(splits, len);
            dirty_ = false;
        }

        for (int c = 0; c < channels; ++c) {
            auto& ch = channels_[static_cast<std::size_t>(c)];
            const float* in = input.channel(c) + start;

            for (int i = 0; i < len; ++i) {
                float rest = in[i]; // read before writing: outputs[0] may alias input
                for (int s = 0; s < splits; ++s) {
                    const auto si = static_cast<std::size_t>(s);
                    float low = ch.lowPass[si][1].process(ch.lowPass[si][0].process(rest));
                    rest = ch.highPass[si][1].process(ch.highPass[si][0].process(rest));
                    for (int later = s + 1; later < splits; ++later)
                        low = ch.allPass[si][static_cast<std::size_t>(later)].process(low);
                    outputs[si].channel(c)[start + i] = low;
                }
                outputs[static_cast<std::size_t>(splits)].channel(c)[start + i] = rest;
            }
        }
    }
}

} // namespace eqx::effects
