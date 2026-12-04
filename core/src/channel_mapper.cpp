#include "eqx/dsp/channel_mapper.hpp"

#include <algorithm>

namespace eqx::dsp {
namespace {

enum Speaker { FL, FR, FC, LFE, BL, BR, SL, SR, kSpeakers, None = -1 };

constexpr float kMinus3dB = 0.70710678f;

// Speaker at each index of a standard layout, or None for unknown counts.
Speaker speakerAt(int channels, int index) {
    switch (channels) {
    case 1: return FC;
    case 2: return index == 0 ? FL : FR;
    case 3: { constexpr Speaker s[] = {FL, FR, FC}; return s[index]; }
    case 4: { constexpr Speaker s[] = {FL, FR, BL, BR}; return s[index]; }
    case 6: { constexpr Speaker s[] = {FL, FR, FC, LFE, BL, BR}; return s[index]; }
    case 8: { constexpr Speaker s[] = {FL, FR, FC, LFE, BL, BR, SL, SR}; return s[index]; }
    default: return None;
    }
}

bool isStandard(int channels) {
    return channels == 1 || channels == 2 || channels == 3 || channels == 4 || channels == 6 ||
           channels == 8;
}

// Contribution of source speaker s to destination speaker d, given what exists
// in the destination layout.
float speakerGain(Speaker d, Speaker s, int dstChannels) {
    const bool dstHasCenter = dstChannels == 3 || dstChannels == 6 || dstChannels == 8;
    const bool dstHasBack = dstChannels == 4 || dstChannels == 6 || dstChannels == 8;
    const bool dstHasSide = dstChannels == 8;

    if (dstChannels == 1) { // mono: everything except LFE, energy-balanced
        if (s == LFE) return 0.0f;
        if (s == FL || s == FR) return 0.5f;
        if (s == FC) return 1.0f;
        return 0.5f * kMinus3dB; // surrounds
    }
    if (d == s)
        return 1.0f;
    if (d == LFE)
        return 0.0f;

    switch (s) {
    case FC: // centre -> L/R at -3 dB when the destination has no centre
        if (!dstHasCenter && (d == FL || d == FR)) return kMinus3dB;
        return 0.0f;
    case BL: case BR: {
        const bool left = s == BL;
        if (!dstHasBack) {
            if (dstHasSide && d == (left ? SL : SR)) return 1.0f;
            if (d == (left ? FL : FR)) return kMinus3dB;
        }
        return 0.0f;
    }
    case SL: case SR: {
        const bool left = s == SL;
        if (!dstHasSide) {
            if (dstHasBack && d == (left ? BL : BR)) return 1.0f;
            if (!dstHasBack && d == (left ? FL : FR)) return kMinus3dB;
        }
        return 0.0f;
    }
    case FL: case FR: { // upmix of the front pair
        const bool left = s == FL;
        if (d == FC) return 0.5f * kMinus3dB;                    // phantom centre reinforcement
        if (d == (left ? BL : BR) || d == (left ? SL : SR)) return 0.5f; // ambience at -6 dB
        return 0.0f;
    }
    default:
        return 0.0f;
    }
}

} // namespace

void ChannelMapper::configure(int sourceChannels, int destinationChannels) noexcept {
    src_ = std::clamp(sourceChannels, 1, kMaxChannels);
    dst_ = std::clamp(destinationChannels, 1, kMaxChannels);
    for (auto& row : matrix_)
        row.fill(0.0f);

    if (src_ == 1) { // mono source feeds every speaker except LFE
        for (int d = 0; d < dst_; ++d)
            matrix_[static_cast<std::size_t>(d)][0] = speakerAt(dst_, d) == LFE ? 0.0f : 1.0f;
        return;
    }

    if (!isStandard(src_) || !isStandard(dst_)) { // unknown layouts: 1:1
        for (int i = 0; i < std::min(src_, dst_); ++i)
            matrix_[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] = 1.0f;
        return;
    }

    for (int d = 0; d < dst_; ++d)
        for (int s = 0; s < src_; ++s)
            matrix_[static_cast<std::size_t>(d)][static_cast<std::size_t>(s)] =
                speakerGain(speakerAt(dst_, d), speakerAt(src_, s), dst_);
}

void ChannelMapper::apply(const float* interleaved, int frames, const AudioBlock& destination) const noexcept {
    const int dstChannels = std::min(dst_, destination.numChannels());
    const int n = std::min(frames, destination.numSamples());
    for (int d = 0; d < dstChannels; ++d) {
        float* out = destination.channel(d);
        const auto& row = matrix_[static_cast<std::size_t>(d)];
        for (int i = 0; i < n; ++i) {
            const float* frame = interleaved + static_cast<std::size_t>(i * src_);
            float acc = 0.0f;
            for (int s = 0; s < src_; ++s)
                acc += row[static_cast<std::size_t>(s)] * frame[s];
            out[i] = acc;
        }
    }
    for (int d = dstChannels; d < destination.numChannels(); ++d)
        std::fill_n(destination.channel(d), destination.numSamples(), 0.0f);
}

std::string ChannelMapper::layoutName(int channels) {
    switch (channels) {
    case 1: return "mono";
    case 2: return "estereo";
    case 3: return "3.0";
    case 4: return "quad";
    case 6: return "5.1";
    case 8: return "7.1";
    default: return std::to_string(channels) + "ch";
    }
}

} // namespace eqx::dsp
