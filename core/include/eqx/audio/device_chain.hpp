#pragma once

#include "eqx/audio/level_meter.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/effects/bass_boost.hpp"
#include "eqx/effects/bass_enhancer.hpp"
#include "eqx/effects/equalizer.hpp"
#include "eqx/effects/gain_stage.hpp"
#include "eqx/effects/loudness.hpp"
#include "eqx/effects/surround.hpp"
#include "eqx/effects/treble_enhancer.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eqx::audio {

// Processing chain owned by one device (spec section 5): changing it never
// affects other devices. Fixed order for now:
//   eq -> bass_boost -> bass_enhancer -> treble_enhancer -> loudness -> surround -> output -> meter
// Every effect except eq and output starts bypassed.
//
// Parameters are addressed as "<processor>.<parameter>", e.g. "eq.band3.gain",
// "bass_boost.gain", "output.mute". "<processor>.enabled" toggles bypass.
class DeviceChain {
public:
    struct ParameterInfo {
        std::string path;
        float minValue;
        float maxValue;
        float value;
        std::string_view unit;
    };

    DeviceChain();

    DeviceChain(const DeviceChain&) = delete;
    DeviceChain& operator=(const DeviceChain&) = delete;

    // Allocates; call outside the audio thread, before streaming starts.
    void prepare(const dsp::ProcessSpec& spec);

    // Real-time safe.
    void process(dsp::AudioBlock block) noexcept;

    bool setParameter(std::string_view path, float value, std::string& error);
    [[nodiscard]] std::optional<float> getParameter(std::string_view path);
    [[nodiscard]] std::vector<ParameterInfo> describeParameters();

    [[nodiscard]] dsp::Processor* findProcessor(std::string_view id) noexcept;
    [[nodiscard]] const LevelMeter& meter() const noexcept { return meter_; }

    effects::Equalizer equalizer;
    effects::BassBoost bassBoost;
    effects::BassEnhancer bassEnhancer;
    effects::TrebleEnhancer trebleEnhancer;
    effects::Loudness loudness;
    effects::Surround surround;
    effects::GainStage output;

private:
    std::array<dsp::Processor*, 7> order_;
    LevelMeter meter_;
};

} // namespace eqx::audio
