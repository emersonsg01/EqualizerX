#pragma once

#include "eqx/audio/level_meter.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/spectrum.hpp"
#include "eqx/effects/bass_boost.hpp"
#include "eqx/effects/bass_enhancer.hpp"
#include "eqx/effects/channel_gains.hpp"
#include "eqx/effects/dynamics.hpp"
#include "eqx/effects/equalizer.hpp"
#include "eqx/effects/gain_stage.hpp"
#include "eqx/effects/loudness.hpp"
#include "eqx/effects/spatial.hpp"
#include "eqx/effects/surround.hpp"
#include "eqx/effects/sync_delay.hpp"
#include "eqx/effects/treble_enhancer.hpp"
#include "eqx/plugins/plugin_slot.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eqx::audio {

// Processing chain owned by one device (spec section 5): changing it never
// affects other devices. Fixed order for now:
//   eq -> bass_boost -> bass_enhancer -> treble_enhancer -> loudness -> surround
//      -> spatial -> plugin1 -> plugin2 (VST3, isolated) -> compressor -> output (device volume) -> channels (per-channel volume)
//      -> limiter -> sync -> master -> meter
// (sync = per-device delay used to line up outputs with different hardware latency;
//  master = the engine-wide volume, shared by every device)
// Every effect except eq, output, channels and sync starts bypassed.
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

    // Real-time safe. masterGain: linear engine-wide volume (smoothed here).
    void process(dsp::AudioBlock block, float masterGain = 1.0f) noexcept;

    bool setParameter(std::string_view path, float value, std::string& error);
    [[nodiscard]] std::optional<float> getParameter(std::string_view path);
    [[nodiscard]] std::vector<ParameterInfo> describeParameters();

    [[nodiscard]] dsp::Processor* findProcessor(std::string_view id) noexcept;
    [[nodiscard]] plugins::PluginSlot* pluginSlot(std::string_view id) noexcept;
    [[nodiscard]] std::array<plugins::PluginSlot*, 2> pluginSlots() noexcept { return {&plugin1, &plugin2}; }

    // Sound settings only (what a preset carries): everything except the
    // device-specific volume, channel gains and sync delay.
    [[nodiscard]] static bool isSoundParameter(std::string_view path) noexcept;
    [[nodiscard]] const LevelMeter& meter() const noexcept { return meter_; }
    [[nodiscard]] const dsp::SpectrumTap& spectrum() const noexcept { return spectrum_; }

    effects::Equalizer equalizer;
    effects::BassBoost bassBoost;
    effects::BassEnhancer bassEnhancer;
    effects::TrebleEnhancer trebleEnhancer;
    effects::Loudness loudness;
    effects::Surround surround;
    effects::Spatial spatial;
    plugins::PluginSlot plugin1{"plugin1"};
    plugins::PluginSlot plugin2{"plugin2"};
    effects::Compressor compressor;
    effects::GainStage output;
    effects::ChannelGains channels;
    effects::Limiter limiter;
    effects::SyncDelay sync;

private:
    std::array<dsp::Processor*, 14> order_;
    dsp::SmoothedValue master_;
    LevelMeter meter_;
    dsp::SpectrumTap spectrum_;
};

} // namespace eqx::audio
