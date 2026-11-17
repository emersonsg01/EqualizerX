#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>

namespace eqx::effects {

// Bass Boost: low-shelf lift of the low end.
class BassBoost final : public dsp::Processor {
public:
    dsp::Parameter frequency{"frequency", "Hz", 20.0f, 250.0f, 80.0f};
    dsp::Parameter gain{"gain", "dB", 0.0f, 18.0f, 6.0f};
    dsp::Parameter q{"q", "", 0.3f, 2.0f, 0.707f};

    [[nodiscard]] std::string_view id() const noexcept override { return "bass_boost"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    std::array<dsp::Parameter*, 3> params_{&frequency, &gain, &q};
    dsp::SmoothedValue frequencySmoothed_, gainSmoothed_, qSmoothed_;
    std::array<dsp::Biquad, dsp::kMaxChannels> filters_{};
    bool dirty_ = true;
};

} // namespace eqx::effects
