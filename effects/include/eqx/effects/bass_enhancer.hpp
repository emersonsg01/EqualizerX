#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>

namespace eqx::effects {

// Bass Enhancer (intensificador de graves): psychoacoustic bass. Generates
// harmonics of the low end so small speakers, that cannot reproduce the
// fundamental, still convey deep bass. Unlike BassBoost it adds little energy
// below the cutoff, so it does not overload drivers.
class BassEnhancer final : public dsp::Processor {
public:
    dsp::Parameter frequency{"frequency", "Hz", 40.0f, 250.0f, 100.0f};
    dsp::Parameter drive{"drive", "", 0.0f, 1.0f, 0.5f};
    dsp::Parameter mix{"mix", "", 0.0f, 1.0f, 0.4f};

    [[nodiscard]] std::string_view id() const noexcept override { return "bass_enhancer"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    struct ChannelState {
        dsp::Biquad isolate1, isolate2; // LR4 low-pass: extracts the bass band
        dsp::Biquad clean1, clean2;     // LR4 high-pass: removes DC and the fundamental
        dsp::Biquad ceiling;            // keeps only low-order harmonics
    };

    void updateCoefficients(float freq) noexcept;

    std::array<dsp::Parameter*, 3> params_{&frequency, &drive, &mix};
    dsp::SmoothedValue frequencySmoothed_, driveSmoothed_, mixSmoothed_;
    std::array<ChannelState, dsp::kMaxChannels> channels_{};
    bool dirty_ = true;
};

} // namespace eqx::effects
