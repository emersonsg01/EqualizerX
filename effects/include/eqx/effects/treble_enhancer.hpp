#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>

namespace eqx::effects {

// Treble Enhancer (intensificador de agudos): harmonic exciter. Generates
// harmonics from the high band and blends them in, adding presence and "air"
// without the harshness of a plain treble boost.
class TrebleEnhancer final : public dsp::Processor {
public:
    dsp::Parameter frequency{"frequency", "Hz", 1000.0f, 12000.0f, 3500.0f};
    dsp::Parameter drive{"drive", "", 0.0f, 1.0f, 0.5f};
    dsp::Parameter mix{"mix", "", 0.0f, 1.0f, 0.3f};

    [[nodiscard]] std::string_view id() const noexcept override { return "treble_enhancer"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    struct ChannelState {
        dsp::Biquad isolate1, isolate2; // LR4 high-pass: extracts the treble band
        dsp::Biquad clean1, clean2;     // removes DC and content below the band
    };

    void updateCoefficients(float freq) noexcept;

    std::array<dsp::Parameter*, 3> params_{&frequency, &drive, &mix};
    dsp::SmoothedValue frequencySmoothed_, driveSmoothed_, mixSmoothed_;
    std::array<ChannelState, dsp::kMaxChannels> channels_{};
    bool dirty_ = true;
};

} // namespace eqx::effects
