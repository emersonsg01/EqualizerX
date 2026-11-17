#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>

namespace eqx::effects {

// Loudness, two modes:
//  - Compensation (0): equal-loudness contour. At low listening volumes the ear
//    loses bass and treble; lows and highs are lifted in proportion to how far
//    the volume is below the reference.
//  - Equalization (1): automatic level leveling (like Windows "loudness
//    equalization"). Quiet passages are raised and loud ones reduced towards a
//    target level, with a soft safety ceiling against clipping.
class Loudness final : public dsp::Processor {
public:
    enum Mode { Compensation = 0, Equalization = 1 };

    dsp::Parameter mode{"mode", "", 0.0f, 1.0f, 0.0f};
    dsp::Parameter amount{"amount", "", 0.0f, 1.0f, 1.0f};
    // Compensation: current listening volume relative to the reference (0 dB).
    dsp::Parameter volume{"volume", "dB", -60.0f, 0.0f, -20.0f};
    // Equalization: target RMS level and maximum gain applied.
    dsp::Parameter target{"target", "dBFS", -30.0f, -6.0f, -18.0f};
    dsp::Parameter maxGain{"max_gain", "dB", 0.0f, 24.0f, 12.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "loudness"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

    // Contour gains used in compensation mode (exposed for tests and the UI).
    [[nodiscard]] static float compensationLowGainDb(float volumeDb, float amount) noexcept;
    [[nodiscard]] static float compensationHighGainDb(float volumeDb, float amount) noexcept;

    // Gain currently applied in equalization mode, in dB.
    [[nodiscard]] float currentLevelingGainDb() const noexcept { return levelingGainDb_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    void processCompensation(dsp::AudioBlock& block) noexcept;
    void processEqualization(dsp::AudioBlock& block) noexcept;

    static constexpr double kLowShelfHz = 100.0;
    static constexpr double kHighShelfHz = 10000.0;

    std::array<dsp::Parameter*, 5> params_{&mode, &amount, &volume, &target, &maxGain};

    int activeMode_ = Compensation;

    // Compensation state
    dsp::SmoothedValue lowGainSmoothed_, highGainSmoothed_;
    std::array<dsp::Biquad, dsp::kMaxChannels> lowShelves_{}, highShelves_{};
    bool dirty_ = true;

    // Equalization state
    double envelope_ = 0.0;
    float levelingGainDb_ = 0.0f;
    double envelopeCoef_ = 0.0, attackCoef_ = 0.0, releaseCoef_ = 0.0;
};

} // namespace eqx::effects
