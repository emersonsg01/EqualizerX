#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <vector>

namespace eqx::dsp {

// Upper bound for channels in one processing block (covers 7.1.4 and custom layouts).
inline constexpr int kMaxChannels = 32;

struct ProcessSpec {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    int numChannels = 2;
};

// Non-owning view over planar float channels. Cheap to copy; slicing never allocates.
class AudioBlock {
public:
    AudioBlock() = default;

    AudioBlock(float* const* channels, int numChannels, int numSamples) noexcept
        : numChannels_(std::clamp(numChannels, 0, kMaxChannels)), numSamples_(numSamples) {
        for (int c = 0; c < numChannels_; ++c)
            ptrs_[static_cast<std::size_t>(c)] = channels[c];
    }

    [[nodiscard]] float* channel(int index) const noexcept {
        assert(index >= 0 && index < numChannels_);
        return ptrs_[static_cast<std::size_t>(index)];
    }
    [[nodiscard]] int numChannels() const noexcept { return numChannels_; }
    [[nodiscard]] int numSamples() const noexcept { return numSamples_; }

    [[nodiscard]] AudioBlock slice(int start, int length) const noexcept {
        AudioBlock result = *this;
        for (int c = 0; c < numChannels_; ++c)
            result.ptrs_[static_cast<std::size_t>(c)] += start;
        result.numSamples_ = length;
        return result;
    }

    [[nodiscard]] AudioBlock withChannels(int count) const noexcept {
        AudioBlock result = *this;
        result.numChannels_ = std::clamp(count, 0, numChannels_);
        return result;
    }

    void clear() const noexcept {
        for (int c = 0; c < numChannels_; ++c)
            std::fill_n(channel(c), numSamples_, 0.0f);
    }

    void copyFrom(const AudioBlock& other) const noexcept {
        const int channels = std::min(numChannels_, other.numChannels_);
        const int samples = std::min(numSamples_, other.numSamples_);
        for (int c = 0; c < channels; ++c)
            std::copy_n(other.channel(c), samples, channel(c));
    }

    void addFrom(const AudioBlock& other) const noexcept {
        const int channels = std::min(numChannels_, other.numChannels_);
        const int samples = std::min(numSamples_, other.numSamples_);
        for (int c = 0; c < channels; ++c) {
            const float* src = other.channel(c);
            float* dst = channel(c);
            for (int i = 0; i < samples; ++i)
                dst[i] += src[i];
        }
    }

private:
    std::array<float*, kMaxChannels> ptrs_{};
    int numChannels_ = 0;
    int numSamples_ = 0;
};

// Owning planar buffer. setSize() allocates: call it outside the audio thread.
class AudioBuffer {
public:
    AudioBuffer() = default;
    AudioBuffer(int numChannels, int numSamples) { setSize(numChannels, numSamples); }

    void setSize(int numChannels, int numSamples) {
        numChannels_ = std::clamp(numChannels, 0, kMaxChannels);
        numSamples_ = std::max(numSamples, 0);
        data_.assign(static_cast<std::size_t>(numChannels_) * static_cast<std::size_t>(numSamples_),
                     0.0f);
        for (int c = 0; c < numChannels_; ++c)
            ptrs_[static_cast<std::size_t>(c)] =
                data_.data() + static_cast<std::size_t>(c) * static_cast<std::size_t>(numSamples_);
    }

    [[nodiscard]] AudioBlock block() noexcept {
        return AudioBlock(ptrs_.data(), numChannels_, numSamples_);
    }
    [[nodiscard]] float* channel(int index) noexcept { return ptrs_[static_cast<std::size_t>(index)]; }
    [[nodiscard]] const float* channel(int index) const noexcept {
        return ptrs_[static_cast<std::size_t>(index)];
    }
    [[nodiscard]] int numChannels() const noexcept { return numChannels_; }
    [[nodiscard]] int numSamples() const noexcept { return numSamples_; }

private:
    std::vector<float> data_;
    std::array<float*, kMaxChannels> ptrs_{};
    int numChannels_ = 0;
    int numSamples_ = 0;
};

} // namespace eqx::dsp
