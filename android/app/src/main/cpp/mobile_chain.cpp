#include "mobile_chain.hpp"

#include <algorithm>
#include <cstdio>

namespace eqx::mobile {

MobileChain::MobileChain()
    : order_{&equalizer_, &bassBoost_, &bassEnhancer_, &trebleEnhancer_, &loudness_, &surround_,
             &spatial_,   &compressor_, &output_,      &limiter_} {
    for (dsp::Processor* p : {static_cast<dsp::Processor*>(&bassBoost_), static_cast<dsp::Processor*>(&bassEnhancer_),
                              static_cast<dsp::Processor*>(&trebleEnhancer_), static_cast<dsp::Processor*>(&loudness_),
                              static_cast<dsp::Processor*>(&surround_), static_cast<dsp::Processor*>(&spatial_),
                              static_cast<dsp::Processor*>(&compressor_), static_cast<dsp::Processor*>(&limiter_)})
        p->setBypassed(true);
}

void MobileChain::prepare(double sampleRate, int channels, int maxFrames) {
    std::lock_guard lock(prepareMutex_);
    if (sampleRate == sampleRate_ && channels == channels_ && maxFrames <= maxFrames_)
        return;
    sampleRate_ = sampleRate;
    channels_ = std::clamp(channels, 1, 8);
    maxFrames_ = std::max(maxFrames, 256);
    planar_.setSize(channels_, maxFrames_);
    for (auto* p : order_)
        p->prepare({sampleRate_, maxFrames_, channels_});
}

void MobileChain::process(float* interleaved, int frames) noexcept {
    std::unique_lock lock(prepareMutex_, std::try_to_lock);
    if (!lock.owns_lock() || channels_ == 0)
        return; // being reconfigured: pass through
    for (int start = 0; start < frames; start += maxFrames_) {
        const int n = std::min(maxFrames_, frames - start);
        float* base = interleaved + static_cast<std::size_t>(start) * channels_;
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < channels_; ++c)
                planar_.channel(c)[i] = base[i * channels_ + c];
        float* ptrs[8];
        for (int c = 0; c < channels_; ++c)
            ptrs[c] = planar_.channel(c);
        dsp::AudioBlock block(ptrs, channels_, n);
        for (auto* p : order_)
            p->process(block);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < channels_; ++c)
                base[i * channels_ + c] = std::clamp(planar_.channel(c)[i], -1.0f, 1.0f);
    }
}

dsp::Processor* MobileChain::find(std::string_view id) noexcept {
    for (auto* p : order_)
        if (p->id() == id)
            return p;
    return nullptr;
}

bool MobileChain::set(std::string_view path, float value) {
    const auto dot = path.find('.');
    if (dot == std::string_view::npos)
        return false;
    auto* p = find(path.substr(0, dot));
    if (!p)
        return false;
    const auto param = path.substr(dot + 1);
    if (param == "enabled") {
        p->setBypassed(value < 0.5f);
        return true;
    }
    if (auto* parameter = p->findParameter(param)) {
        parameter->set(value);
        return true;
    }
    return false;
}

std::optional<float> MobileChain::get(std::string_view path) {
    const auto dot = path.find('.');
    if (dot == std::string_view::npos)
        return std::nullopt;
    auto* p = find(path.substr(0, dot));
    if (!p)
        return std::nullopt;
    const auto param = path.substr(dot + 1);
    if (param == "enabled")
        return p->isBypassed() ? 0.0f : 1.0f;
    if (auto* parameter = p->findParameter(param))
        return parameter->get();
    return std::nullopt;
}

std::string MobileChain::describeJson() {
    std::string out = "[";
    char line[256];
    for (auto* p : order_) {
        std::snprintf(line, sizeof(line), "%s{\"path\":\"%.*s.enabled\",\"min\":0,\"max\":1,\"value\":%d}",
                      out.size() > 1 ? "," : "", static_cast<int>(p->id().size()), p->id().data(),
                      p->isBypassed() ? 0 : 1);
        out += line;
        for (auto* parameter : p->parameters()) {
            std::snprintf(line, sizeof(line), ",{\"path\":\"%.*s.%.*s\",\"min\":%g,\"max\":%g,\"value\":%g}",
                          static_cast<int>(p->id().size()), p->id().data(), static_cast<int>(parameter->id().size()),
                          parameter->id().data(), parameter->minValue(), parameter->maxValue(), parameter->get());
            out += line;
        }
    }
    return out + "]";
}

float MobileChain::eqResponseDb(double freq) {
    if (sampleRate_ <= 0.0)
        equalizer_.prepare({48000.0, 512, 2});
    return static_cast<float>(equalizer_.magnitudeDbAt(freq));
}

} // namespace eqx::mobile
