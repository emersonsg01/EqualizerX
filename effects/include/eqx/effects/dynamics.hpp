#pragma once

#include "eqx/dsp/processor.hpp"

#include <array>
#include <vector>

namespace eqx::effects {

// Compressor (spec 7.3, dynamics): feed-forward, stereo-linked peak detector,
// soft knee, gain smoothed in dB with separate attack and release.
class Compressor final : public dsp::Processor {
public:
    dsp::Parameter threshold{"threshold", "dB", -60.0f, 0.0f, -18.0f};
    dsp::Parameter ratio{"ratio", ":1", 1.0f, 20.0f, 4.0f};
    dsp::Parameter attack{"attack", "ms", 0.1f, 100.0f, 10.0f};
    dsp::Parameter release{"release", "ms", 10.0f, 1000.0f, 150.0f};
    dsp::Parameter knee{"knee", "dB", 0.0f, 12.0f, 6.0f};
    dsp::Parameter makeup{"makeup", "dB", 0.0f, 24.0f, 0.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "compressor"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

    // Static curve: gain reduction (dB, <= 0) for an input level (dB).
    [[nodiscard]] static float gainReductionDb(float levelDb, float thresholdDb, float ratio, float kneeDb) noexcept;
    // Current gain reduction, for metering (dB, <= 0).
    [[nodiscard]] float currentReductionDb() const noexcept { return reductionDb_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    std::array<dsp::Parameter*, 6> params_{&threshold, &ratio, &attack, &release, &knee, &makeup};
    float envelope_ = 0.0f;   // linear peak envelope
    float reductionDb_ = 0.0f;
};

// Brickwall limiter with look-ahead: the output never exceeds the ceiling.
// Gain = min over the look-ahead window of the gain each sample needs, then a
// moving average of the same length: the gain is fully down exactly when the
// peak (delayed by the look-ahead) comes out, with no hard edges.
class Limiter final : public dsp::Processor {
public:
    static constexpr float kLookaheadMs = 1.5f;

    dsp::Parameter ceiling{"ceiling", "dB", -12.0f, 0.0f, -1.0f};
    dsp::Parameter release{"release", "ms", 10.0f, 1000.0f, 100.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "limiter"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

    [[nodiscard]] int latencySamples() const noexcept { return lookahead_; }
    [[nodiscard]] float currentReductionDb() const noexcept;

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    std::array<dsp::Parameter*, 2> params_{&ceiling, &release};
    int lookahead_ = 1;
    int channels_ = 0;
    std::vector<float> delay_;     // channels * lookahead, planar ring
    std::vector<float> required_;  // per-sample required gain (ring, lookahead + 1)
    std::vector<float> held_;      // min-held gain history for the moving average
    int position_ = 0;
    int requiredPosition_ = 0;
    float heldSum_ = 0.0f;
    float releaseState_ = 1.0f;
    float lastGain_ = 1.0f;
};

} // namespace eqx::effects
