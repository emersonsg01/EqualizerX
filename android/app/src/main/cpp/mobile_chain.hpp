#pragma once

#include "eqx/effects/bass_boost.hpp"
#include "eqx/effects/bass_enhancer.hpp"
#include "eqx/effects/dynamics.hpp"
#include "eqx/effects/equalizer.hpp"
#include "eqx/effects/gain_stage.hpp"
#include "eqx/effects/loudness.hpp"
#include "eqx/effects/spatial.hpp"
#include "eqx/effects/surround.hpp"
#include "eqx/effects/treble_enhancer.hpp"

#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eqx::mobile {

// The phone's processing chain: the desktop effects in the desktop order,
// addressed with the same "<effect>.<parameter>" paths.
//   eq -> bass_boost -> bass_enhancer -> treble_enhancer -> loudness -> surround
//      -> spatial -> compressor -> output -> limiter
class MobileChain {
public:
    MobileChain();

    // Called by the audio thread when the stream format changes.
    void prepare(double sampleRate, int channels, int maxFrames);
    // Interleaved float, in place. Audio thread.
    void process(float* interleaved, int frames) noexcept;

    bool set(std::string_view path, float value);
    [[nodiscard]] std::optional<float> get(std::string_view path);
    [[nodiscard]] std::string describeJson();
    [[nodiscard]] float eqResponseDb(double freq);

private:
    dsp::Processor* find(std::string_view id) noexcept;

    effects::Equalizer equalizer_;
    effects::BassBoost bassBoost_;
    effects::BassEnhancer bassEnhancer_;
    effects::TrebleEnhancer trebleEnhancer_;
    effects::Loudness loudness_;
    effects::Surround surround_;
    effects::Spatial spatial_;
    effects::Compressor compressor_;
    effects::GainStage output_;
    effects::Limiter limiter_;
    std::array<dsp::Processor*, 10> order_;

    std::mutex prepareMutex_; // prepare vs. process (audio thread only try-locks)
    dsp::AudioBuffer planar_;
    double sampleRate_ = 0.0;
    int channels_ = 0;
    int maxFrames_ = 0;
};

} // namespace eqx::mobile
