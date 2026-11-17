#pragma once

#include "eqx/dsp/audio_block.hpp"
#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/parameter.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>
#include <span>
#include <string_view>

namespace eqx::effects {

// Crossover: splits a signal into 2-4 frequency bands with Linkwitz-Riley
// 24 dB/oct (LR4) filters, e.g. subwoofer / woofer / tweeter for 2.1 setups or
// active speakers. Lower bands are phase-compensated with all-pass filters, so
// the sum of all bands has a perfectly flat magnitude response.
//
// Unlike in-place effects it has one input and several outputs, which the
// routing engine sends to different devices or channels.
class Crossover {
public:
    static constexpr int kMaxBands = 4;
    static constexpr int kMaxSplits = kMaxBands - 1;

    dsp::Parameter bands{"bands", "", 2.0f, 4.0f, 2.0f};
    dsp::Parameter frequency1{"frequency1", "Hz", 20.0f, 20000.0f, 120.0f};
    dsp::Parameter frequency2{"frequency2", "Hz", 20.0f, 20000.0f, 2000.0f};
    dsp::Parameter frequency3{"frequency3", "Hz", 20.0f, 20000.0f, 8000.0f};

    [[nodiscard]] std::string_view id() const noexcept { return "crossover"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept { return params_; }

    // Allocation-free; may be called again when the device format changes.
    void prepare(const dsp::ProcessSpec& spec) noexcept;
    void reset() noexcept;

    [[nodiscard]] int numBands() const noexcept;

    // outputs[b] receives band b, lowest first. Requires outputs.size() >= numBands(),
    // with the same channel count and length as input. outputs[0] may alias input.
    void process(const dsp::AudioBlock& input, std::span<const dsp::AudioBlock> outputs) noexcept;

    // Effective (sorted, clamped) crossover frequencies currently in use.
    [[nodiscard]] float splitFrequency(int split) const noexcept;

private:
    struct ChannelState {
        std::array<std::array<dsp::Biquad, 2>, kMaxSplits> lowPass{};
        std::array<std::array<dsp::Biquad, 2>, kMaxSplits> highPass{};
        // allPass[band][split]: compensates band for the phase of later splits
        std::array<std::array<dsp::Biquad, kMaxSplits>, kMaxBands> allPass{};
    };

    void readTargets(int splits) noexcept;
    void updateCoefficients(int splits, int samples) noexcept;

    std::array<dsp::Parameter*, 4> params_{&bands, &frequency1, &frequency2, &frequency3};
    dsp::ProcessSpec spec_{};
    std::array<dsp::SmoothedValue, kMaxSplits> frequencySmoothed_{};
    std::array<ChannelState, dsp::kMaxChannels> channels_{};
    int activeBands_ = 2;
    bool dirty_ = true;
};

} // namespace eqx::effects
