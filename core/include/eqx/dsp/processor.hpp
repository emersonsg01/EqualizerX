#pragma once

#include "eqx/dsp/audio_block.hpp"
#include "eqx/dsp/parameter.hpp"

#include <atomic>
#include <span>
#include <string_view>

namespace eqx::dsp {

// Coefficients of smoothed filters are recomputed every this many samples.
inline constexpr int kControlInterval = 32;

// Base class of every in-place effect.
//  - prepare() allocates and must run outside the audio thread.
//  - process() is real-time safe: no allocation, no locks, no I/O.
//  - Bypass changes are crossfaded, so toggling an effect never clicks.
class Processor {
public:
    virtual ~Processor() = default;

    void prepare(const ProcessSpec& spec);
    void reset() noexcept { onReset(); }
    void process(AudioBlock block) noexcept;

    void setBypassed(bool bypassed) noexcept { bypassed_.store(bypassed); }
    [[nodiscard]] bool isBypassed() const noexcept { return bypassed_.load(); }

    [[nodiscard]] const ProcessSpec& spec() const noexcept { return spec_; }

    // Stable identifier used by presets and IPC, e.g. "bass_boost".
    [[nodiscard]] virtual std::string_view id() const noexcept = 0;
    [[nodiscard]] virtual std::span<Parameter* const> parameters() noexcept { return {}; }
    [[nodiscard]] Parameter* findParameter(std::string_view parameterId) noexcept;

protected:
    virtual void onPrepare(const ProcessSpec& /*spec*/) {}
    virtual void onReset() noexcept {}
    // block.numSamples() <= spec().maxBlockSize and numChannels() <= spec().numChannels
    virtual void processBlock(AudioBlock& block) noexcept = 0;

private:
    void processChunk(AudioBlock& chunk) noexcept;

    ProcessSpec spec_{};
    AudioBuffer dry_;
    std::atomic<bool> bypassed_{false};
    bool active_ = true;
    bool prepared_ = false;
};

} // namespace eqx::dsp
