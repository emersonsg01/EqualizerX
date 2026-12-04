#pragma once

#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <array>
#include <memory>
#include <vector>

namespace eqx::effects {

// Per-channel volume and mute of one device (mixer channel strip), e.g. to turn
// down the left speaker, the centre of a 5.1 set or mute the subwoofer.
// Parameter ids: "ch<N>.gain" (dB) and "ch<N>.mute", N = 1..8 in the device's
// channel order (L, R, C, LFE, BL, BR, SL, SR for 7.1).
class ChannelGains final : public dsp::Processor {
public:
    static constexpr int kChannels = 8;

    struct Channel {
        explicit Channel(int index);
        dsp::Parameter gain;
        dsp::Parameter mute;
    };

    ChannelGains();

    [[nodiscard]] Channel& channel(int index) noexcept { return *channels_[static_cast<std::size_t>(index)]; }

    [[nodiscard]] std::string_view id() const noexcept override { return "channels"; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void onReset() noexcept override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    [[nodiscard]] float targetGain(int index) noexcept;

    std::array<std::unique_ptr<Channel>, kChannels> channels_;
    std::vector<dsp::Parameter*> params_;
    std::array<dsp::SmoothedValue, kChannels> linear_{};
};

} // namespace eqx::effects
