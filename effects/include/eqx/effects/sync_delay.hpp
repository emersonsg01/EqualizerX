#pragma once

#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>
#include <vector>

namespace eqx::effects {

// Per-device delay used to line up outputs whose hardware adds different latency
// (Bluetooth headphones, TVs, AV receivers, wired speakers). Only the faster
// devices can be delayed to match the slowest one.
//
// Delay changes glide over ~150 ms (fractional read with interpolation), so
// adjusting it while listening does not click.
class SyncDelay final : public dsp::Processor {
public:
    static constexpr float kMaxDelayMs = 2000.0f;

    dsp::Parameter delay{"delay", "ms", 0.0f, kMaxDelayMs, 0.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "sync"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    std::array<dsp::Parameter*, 1> params_{&delay};
    dsp::SmoothedValue delaySamples_;
    std::vector<float> buffer_; // channels * size, planar
    std::size_t size_ = 0;
    std::size_t writeIndex_ = 0;
};

} // namespace eqx::effects
