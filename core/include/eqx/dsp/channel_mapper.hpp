#pragma once

#include "eqx/dsp/audio_block.hpp"

#include <array>
#include <string>

namespace eqx::dsp {

// Converts between channel layouts so one source can feed very different
// equipment at once: mono speakers, stereo headphones, 5.1 / 7.1 systems.
//
// Layouts follow the standard Windows/WAVE channel order for each count:
//   1 mono | 2 FL FR | 3 FL FR FC | 4 FL FR BL BR | 6 FL FR FC LFE BL BR (5.1)
//   8 FL FR FC LFE BL BR SL SR (7.1). Other counts map channel n -> n.
//
// Downmix uses ITU-R BS.775 coefficients (-3 dB for centre and surrounds,
// LFE dropped); upmix keeps the front stereo image and feeds centre and
// surrounds at reduced level (LFE stays silent: bass management belongs to
// the crossover).
class ChannelMapper {
public:
    void configure(int sourceChannels, int destinationChannels) noexcept;

    // interleaved: frames * sourceChannels samples. Writes `frames` samples to every
    // channel of `destination` (up to destinationChannels).
    void apply(const float* interleaved, int frames, const AudioBlock& destination) const noexcept;

    [[nodiscard]] int sourceChannels() const noexcept { return src_; }
    [[nodiscard]] int destinationChannels() const noexcept { return dst_; }
    [[nodiscard]] float gain(int destination, int source) const noexcept {
        return matrix_[static_cast<std::size_t>(destination)][static_cast<std::size_t>(source)];
    }
    [[nodiscard]] static std::string layoutName(int channels);

private:
    int src_ = 0;
    int dst_ = 0;
    std::array<std::array<float, kMaxChannels>, kMaxChannels> matrix_{};
};

} // namespace eqx::dsp
