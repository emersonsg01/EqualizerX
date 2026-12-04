#include "eqx/effects/channel_gains.hpp"

#include "eqx/dsp/math.hpp"

#include <format>
#include <string>

namespace eqx::effects {
namespace {

struct ChannelIds {
    std::string gain, mute;
};

const std::array<ChannelIds, ChannelGains::kChannels>& channelIds() {
    static const auto ids = [] {
        std::array<ChannelIds, ChannelGains::kChannels> result;
        for (int i = 0; i < ChannelGains::kChannels; ++i)
            result[static_cast<std::size_t>(i)] = {std::format("ch{}.gain", i + 1),
                                                    std::format("ch{}.mute", i + 1)};
        return result;
    }();
    return ids;
}

} // namespace

ChannelGains::Channel::Channel(int index)
    : gain(channelIds()[static_cast<std::size_t>(index)].gain, "dB", -60.0f, 12.0f, 0.0f),
      mute(channelIds()[static_cast<std::size_t>(index)].mute, "", 0.0f, 1.0f, 0.0f) {}

ChannelGains::ChannelGains() {
    for (int i = 0; i < kChannels; ++i) {
        channels_[static_cast<std::size_t>(i)] = std::make_unique<Channel>(i);
        params_.push_back(&channels_[static_cast<std::size_t>(i)]->gain);
        params_.push_back(&channels_[static_cast<std::size_t>(i)]->mute);
    }
}

float ChannelGains::targetGain(int index) noexcept {
    const Channel& c = channel(index);
    return c.mute.get() >= 0.5f ? 0.0f : dsp::dbToGain(c.gain.get());
}

void ChannelGains::onPrepare(const dsp::ProcessSpec& spec) {
    for (int i = 0; i < kChannels; ++i)
        linear_[static_cast<std::size_t>(i)].reset(spec.sampleRate, 0.03, targetGain(i));
}

void ChannelGains::onReset() noexcept {
    for (auto& s : linear_)
        s.snapToTarget();
}

void ChannelGains::processBlock(dsp::AudioBlock& block) noexcept {
    const int channels = std::min(block.numChannels(), kChannels);
    const int n = block.numSamples();
    for (int c = 0; c < channels; ++c) {
        auto& gain = linear_[static_cast<std::size_t>(c)];
        gain.setTarget(targetGain(c));
        float* data = block.channel(c);
        if (!gain.isSmoothing()) {
            const float g = gain.current();
            if (g != 1.0f)
                for (int i = 0; i < n; ++i)
                    data[i] *= g;
            continue;
        }
        for (int i = 0; i < n; ++i)
            data[i] *= gain.next();
    }
}

} // namespace eqx::effects
