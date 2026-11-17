#pragma once

#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>

namespace eqx::effects {

// Output volume and mute for a device, with smoothed changes (no clicks).
class GainStage final : public dsp::Processor {
public:
    dsp::Parameter gain{"gain", "dB", -60.0f, 12.0f, 0.0f};
    dsp::Parameter mute{"mute", "", 0.0f, 1.0f, 0.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "output"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    [[nodiscard]] float targetGain() const noexcept;

    std::array<dsp::Parameter*, 2> params_{&gain, &mute};
    dsp::SmoothedValue linearGain_;
};

} // namespace eqx::effects
