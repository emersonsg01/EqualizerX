#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>
#include <memory>
#include <string_view>
#include <vector>

namespace eqx::effects {

// 16-band equalizer (spec 7.1). Each band has its own frequency, Q, gain and
// filter type, so it works both as a graphic EQ (default: peaking bands spaced
// ~2/3 octave from 25 Hz to 18 kHz) and as a parametric EQ.
//
// Parameter ids: "preamp", "band<N>.gain|frequency|q|type|enabled", N = 1..16.
class Equalizer final : public dsp::Processor {
public:
    static constexpr int kBands = 16;

    enum class FilterType {
        Peaking = 0,
        LowShelf,
        HighShelf,
        LowPass,
        HighPass,
        BandPass,
        Notch,
        AllPass,
    };
    static constexpr int kFilterTypeCount = 8;

    struct Band {
        explicit Band(int index);
        dsp::Parameter gain;
        dsp::Parameter frequency;
        dsp::Parameter q;
        dsp::Parameter type;
        dsp::Parameter enabled;
    };

    Equalizer();

    dsp::Parameter preamp{"preamp", "dB", -24.0f, 24.0f, 0.0f};

    [[nodiscard]] Band& band(int index) noexcept { return *bands_[static_cast<std::size_t>(index)]; }
    [[nodiscard]] static float defaultFrequency(int index) noexcept;
    [[nodiscard]] static std::string_view filterTypeName(FilterType type) noexcept;

    // Combined response of the configured bands (targets, not smoothed state).
    [[nodiscard]] double magnitudeDbAt(double freq) const;

    [[nodiscard]] std::string_view id() const noexcept override { return "eq"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    struct BandState {
        dsp::SmoothedValue gain;
        float frequency = 0.0f;
        float q = 0.0f;
        int type = -1;
        bool enabled = false;
        bool dirty = true;
        bool identity = true; // skipped while it would not change the signal
    };

    [[nodiscard]] static dsp::BiquadCoefficients design(int type, double sampleRate, double freq,
                                                        double q, double gainDb);
    [[nodiscard]] static bool isGainType(int type) noexcept;

    std::array<std::unique_ptr<Band>, kBands> bands_;
    std::vector<dsp::Parameter*> params_;
    std::array<BandState, kBands> state_{};
    std::array<std::array<dsp::Biquad, kBands>, dsp::kMaxChannels> filters_{};
    dsp::SmoothedValue preampGain_;
};

} // namespace eqx::effects
