#pragma once

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>
#include <vector>

namespace eqx::effects {

// ---------------------------------------------------------------------------
// Spherical-head HRTF (Brown & Duda, "A structural model for binaural sound
// synthesis", 1998). Each ear gets:
//  - an interaural time delay (Woodworth's formula for a rigid sphere), and
//  - a first-order head-shadow filter that boosts highs when the source faces
//    the ear and cuts them when the head is in the way.
// Plus two simple spectral cues on the source: a pinna notch that rises with
// elevation (~6 kHz below, ~11 kHz above) and a high-shelf cut for sources
// behind the listener (resolves most front/back confusion).
// Azimuth: 0 = front, +90 = right, +-180 = behind. Elevation: + = up.
// ---------------------------------------------------------------------------
struct EarResponse {
    double delaySeconds; // >= 0, relative to the earliest possible arrival
    double alpha;        // head-shadow high-frequency gain (0.1 .. 2)
};

[[nodiscard]] EarResponse earResponse(double azimuthDeg, bool rightEar, double elevationDeg = 0.0) noexcept;

// One virtual source rendered to both ears. Positions may change while
// playing: delays glide and filters are updated every control interval.
class HrtfSource {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void setPosition(float azimuthDeg, float elevationDeg) noexcept;
    // Adds the binaural rendering of `in` to left/right (n samples).
    void process(const float* in, float* left, float* right, int n, float gain) noexcept;

private:
    struct Ear {
        float delay = 0.0f, targetDelay = 0.0f; // samples
        float b0 = 1.0f, b1 = 0.0f, a1 = 0.0f;  // head shadow
        float x1 = 0.0f, y1 = 0.0f;
    };
    void updateEar(Ear& ear, const EarResponse& r) noexcept;
    float readDelayed(float delay) const noexcept;

    double sampleRate_ = 48000.0;
    static constexpr int kRing = 256; // > max ITD (0.66 ms = 126 samples) at 192 kHz
    std::array<float, kRing> ring_{};
    int write_ = 0;
    Ear left_, right_;
    dsp::Biquad pinna_, rear_;
    float azimuth_ = 1e9f, elevation_ = 1e9f;
    bool first_ = true;
};

// Small feedback-delay-network room (4 lines, Householder mixing) with damping:
// decorrelated stereo ambience for the room simulation.
class Room {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void setShape(float size, float damping) noexcept;
    void process(float in, float& outLeft, float& outRight) noexcept;

private:
    static constexpr std::array<int, 4> kBaseLengths{1031, 1327, 1523, 1801}; // @48 kHz
    std::array<std::vector<float>, 4> lines_;
    std::array<int, 4> length_{}, position_{};
    std::array<float, 4> feedback_{}, lowpass_{};
    float damping_ = 0.3f;
    double sampleRate_ = 48000.0;
};

// Spatial audio (spec section 10, SPAT-002/003/005/007/008 + per-channel pan):
//  - binaural: the stereo pair becomes two virtual speakers at +-width around
//    the chosen azimuth/elevation, heard through headphones as if in front;
//  - multichannel sources (5.1 / 7.1) can be virtualised straight to stereo
//    headphones (renderMultichannel), each channel at its standard angle;
//  - distance: level and air absorption, plus more room as it grows;
//  - room: FDN ambience with size and damping;
//  - balance.
class Spatial final : public dsp::Processor {
public:
    dsp::Parameter binaural{"binaural", "", 0.0f, 1.0f, 1.0f};
    dsp::Parameter width{"width", "deg", 10.0f, 90.0f, 30.0f};
    dsp::Parameter azimuth{"azimuth", "deg", -180.0f, 180.0f, 0.0f};
    dsp::Parameter elevation{"elevation", "deg", -40.0f, 60.0f, 0.0f};
    dsp::Parameter distance{"distance", "m", 0.5f, 20.0f, 1.0f};
    dsp::Parameter room{"room", "", 0.0f, 1.0f, 0.2f};
    dsp::Parameter roomSize{"room_size", "", 0.0f, 1.0f, 0.4f};
    dsp::Parameter damping{"damping", "", 0.0f, 1.0f, 0.5f};
    dsp::Parameter balance{"balance", "", -1.0f, 1.0f, 0.0f};

    [[nodiscard]] std::string_view id() const noexcept override { return "spatial"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

    // True when the engine should hand multichannel sources to renderMultichannel
    // instead of downmixing them.
    [[nodiscard]] bool wantsMultichannel() const noexcept {
        return !isBypassed() && binaural.get() >= 0.5f;
    }
    // Binaural virtualisation of `channels` interleaved channels (layouts as in
    // dsp::ChannelMapper) into the first two channels of `stereo`. Audio thread,
    // right before this chain processes the same block.
    void renderMultichannel(const float* interleaved, int frames, int channels,
                            const dsp::AudioBlock& stereo) noexcept;

    // Standard speaker angle of channel `index` in a layout of `channels`
    // (NaN for LFE, which is not localised).
    [[nodiscard]] static float speakerAzimuth(int channels, int index, float frontWidth) noexcept;

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    std::array<dsp::Parameter*, 9> params_{&binaural, &width, &azimuth, &elevation, &distance,
                                           &room, &roomSize, &damping, &balance};
    std::array<HrtfSource, 2> stereoSources_;
    std::array<HrtfSource, 8> multiSources_;
    Room room_;
    std::vector<float> scratch_; // 8 planes of maxBlockSize
    int maxBlock_ = 0;
    int renderedFrames_ = 0;     // frames already rendered binaurally by renderMultichannel
    dsp::SmoothedValue distanceGain_, wet_, balanceSmoothed_;
    std::array<float, 2> air_{};  // air-absorption one-pole state
    float airCoef_ = 0.0f;
};

} // namespace eqx::effects
