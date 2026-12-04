#include "eqx/audio/device_chain.hpp"

#include <format>

namespace eqx::audio {
namespace {

constexpr std::string_view kEnabled = "enabled";

struct SplitPath {
    std::string_view processor;
    std::string_view parameter;
};

std::optional<SplitPath> splitPath(std::string_view path) {
    const auto dot = path.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= path.size())
        return std::nullopt;
    return SplitPath{path.substr(0, dot), path.substr(dot + 1)};
}

} // namespace

DeviceChain::DeviceChain()
    : order_{&equalizer, &bassBoost, &bassEnhancer, &trebleEnhancer, &loudness, &surround, &spatial, &plugin1, &plugin2, &compressor,
             &output, &channels, &limiter, &sync} {
    for (dsp::Processor* p : {static_cast<dsp::Processor*>(&bassBoost),
                              static_cast<dsp::Processor*>(&bassEnhancer),
                              static_cast<dsp::Processor*>(&trebleEnhancer),
                              static_cast<dsp::Processor*>(&loudness),
                              static_cast<dsp::Processor*>(&surround),
                              static_cast<dsp::Processor*>(&spatial),
                              static_cast<dsp::Processor*>(&compressor),
                              static_cast<dsp::Processor*>(&limiter)})
        p->setBypassed(true);
    master_.reset(48000.0, 0.03, 1.0f); // unity until the engine says otherwise
}

void DeviceChain::prepare(const dsp::ProcessSpec& spec) {
    for (dsp::Processor* p : order_)
        p->prepare(spec);
    meter_.prepare(spec.sampleRate, spec.numChannels);
    spectrum_.prepare(spec.sampleRate);
    master_.reset(spec.sampleRate, 0.03, master_.target());
}

void DeviceChain::process(dsp::AudioBlock block, float masterGain) noexcept {
    for (dsp::Processor* p : order_)
        p->process(block);

    // Engine-wide master volume, after everything else (like the system volume).
    master_.setTarget(masterGain);
    const int n = block.numSamples();
    if (master_.isSmoothing()) {
        for (int i = 0; i < n; ++i) {
            const float g = master_.next();
            for (int c = 0; c < block.numChannels(); ++c)
                block.channel(c)[i] *= g;
        }
    } else if (master_.current() != 1.0f) {
        const float g = master_.current();
        for (int c = 0; c < block.numChannels(); ++c) {
            float* data = block.channel(c);
            for (int i = 0; i < n; ++i)
                data[i] *= g;
        }
    }
    meter_.process(block);
    spectrum_.push(block);
}

plugins::PluginSlot* DeviceChain::pluginSlot(std::string_view id) noexcept {
    for (auto* slot : pluginSlots())
        if (slot->id() == id)
            return slot;
    return nullptr;
}

bool DeviceChain::isSoundParameter(std::string_view path) noexcept {
    return !path.starts_with("output.") && !path.starts_with("channels.") && !path.starts_with("sync.");
}

dsp::Processor* DeviceChain::findProcessor(std::string_view id) noexcept {
    for (dsp::Processor* p : order_) {
        if (p->id() == id)
            return p;
    }
    return nullptr;
}

bool DeviceChain::setParameter(std::string_view path, float value, std::string& error) {
    const auto split = splitPath(path);
    if (!split) {
        error = std::format("caminho invalido '{}' (use <efeito>.<parametro>)", path);
        return false;
    }
    dsp::Processor* processor = findProcessor(split->processor);
    if (processor == nullptr) {
        error = std::format("efeito desconhecido '{}'", split->processor);
        return false;
    }
    if (split->parameter == kEnabled) {
        processor->setBypassed(value < 0.5f);
        return true;
    }
    dsp::Parameter* parameter = processor->findParameter(split->parameter);
    if (parameter == nullptr) {
        error = std::format("parametro desconhecido '{}'", path);
        return false;
    }
    parameter->set(value);
    return true;
}

std::optional<float> DeviceChain::getParameter(std::string_view path) {
    const auto split = splitPath(path);
    if (!split)
        return std::nullopt;
    dsp::Processor* processor = findProcessor(split->processor);
    if (processor == nullptr)
        return std::nullopt;
    if (split->parameter == kEnabled)
        return processor->isBypassed() ? 0.0f : 1.0f;
    if (dsp::Parameter* parameter = processor->findParameter(split->parameter))
        return parameter->get();
    return std::nullopt;
}

std::vector<DeviceChain::ParameterInfo> DeviceChain::describeParameters() {
    std::vector<ParameterInfo> result;
    for (dsp::Processor* p : order_) {
        const std::string prefix = std::string(p->id()) + ".";
        result.push_back({prefix + std::string(kEnabled), 0.0f, 1.0f,
                          p->isBypassed() ? 0.0f : 1.0f, ""});
        for (dsp::Parameter* parameter : p->parameters())
            result.push_back({prefix + std::string(parameter->id()), parameter->minValue(),
                              parameter->maxValue(), parameter->get(), parameter->unit()});
    }
    return result;
}

} // namespace eqx::audio
