#pragma once

#include "eqx/dsp/audio_block.hpp"
#include "eqx/dsp/math.hpp"

#include <array>
#include <atomic>
#include <cmath>

namespace eqx::audio {

// Peak meter with 20 dB/s fall-back. Written by the audio thread, read by any thread.
class LevelMeter {
public:
    void prepare(double sampleRate, int channels) noexcept {
        sampleRate_ = sampleRate;
        channels_.store(std::clamp(channels, 0, dsp::kMaxChannels));
        reset();
    }

    void reset() noexcept {
        for (auto& p : peak_)
            p.store(0.0f, std::memory_order_relaxed);
    }

    void process(const dsp::AudioBlock& block) noexcept {
        const int n = block.numSamples();
        const float decay =
            std::pow(10.0f, -kFallDbPerSecond * static_cast<float>(n / sampleRate_) / 20.0f);
        const int channels = std::min(block.numChannels(), channels_.load(std::memory_order_relaxed));
        for (int c = 0; c < channels; ++c) {
            const float* data = block.channel(c);
            float blockPeak = 0.0f;
            for (int i = 0; i < n; ++i)
                blockPeak = std::max(blockPeak, std::abs(data[i]));
            auto& peak = peak_[static_cast<std::size_t>(c)];
            peak.store(std::max(peak.load(std::memory_order_relaxed) * decay, blockPeak),
                       std::memory_order_relaxed);
        }
    }

    [[nodiscard]] int channels() const noexcept { return channels_.load(); }
    [[nodiscard]] float peak(int channel) const noexcept {
        return peak_[static_cast<std::size_t>(channel)].load(std::memory_order_relaxed);
    }
    [[nodiscard]] float peakDb(int channel) const noexcept { return dsp::gainToDb(peak(channel)); }

private:
    static constexpr float kFallDbPerSecond = 20.0f;

    double sampleRate_ = 48000.0;
    std::atomic<int> channels_{0};
    std::array<std::atomic<float>, dsp::kMaxChannels> peak_{};
};

} // namespace eqx::audio
