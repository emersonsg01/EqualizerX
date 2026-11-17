#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>
#include <vector>

namespace eqx::effects {

// Surround: virtual surround for stereo outputs. Widens the stereo image
// (mid/side) and adds a delayed, band-limited, decorrelated copy of the side
// signal that the ear perceives as surrounding ambience. Mono content (L == R)
// passes unchanged. Blocks that are not stereo pass through untouched; true
// multichannel upmix/virtualization belongs to the spatial module.
class Surround final : public dsp::Processor {
public:
    dsp::Parameter width{"width", "", 0.0f, 2.0f, 1.3f};
    dsp::Parameter depth{"depth", "", 0.0f, 1.0f, 0.35f};
    dsp::Parameter delay{"delay", "ms", 5.0f, 30.0f, 12.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "surround"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    std::array<dsp::Parameter*, 3> params_{&width, &depth, &delay};
    dsp::SmoothedValue widthSmoothed_, depthSmoothed_, delaySmoothed_;
    dsp::Biquad ambienceHighPass_, ambienceLowPass_;
    std::vector<float> delayLine_;
    std::size_t writeIndex_ = 0;
};

} // namespace eqx::effects
