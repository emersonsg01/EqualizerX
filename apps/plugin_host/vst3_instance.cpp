#include "vst3_instance.hpp"

#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/vst/vstspeaker.h"

#include <algorithm>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace eqx::pluginhost {
namespace {

SpeakerArrangement arrangementFor(int channels) {
    switch (channels) {
    case 1: return SpeakerArr::kMono;
    case 6: return SpeakerArr::k51;
    case 8: return SpeakerArr::k71Music; // L R C LFE Ls Rs Sl Sr = WAVE 7.1 order
    default: return SpeakerArr::kStereo;
    }
}

void appendU32(std::string& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i)
        out += static_cast<char>((v >> (8 * i)) & 0xFF);
}

bool readU32(const std::string& in, std::size_t& pos, std::uint32_t& v) {
    if (pos + 4 > in.size())
        return false;
    v = 0;
    for (int i = 0; i < 4; ++i)
        v |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(in[pos + i])) << (8 * i);
    pos += 4;
    return true;
}

} // namespace

Vst3Instance::Vst3Instance() = default;

Vst3Instance::~Vst3Instance() {
    std::lock_guard lock(processMutex_);
    deactivate();
    if (controller_)
        controller_->setComponentHandler(nullptr);
    if (componentProxy_)
        componentProxy_->disconnect();
    if (controllerProxy_)
        controllerProxy_->disconnect();
    componentProxy_ = nullptr;
    controllerProxy_ = nullptr;
    if (controller_ && !singleComponent_)
        controller_->terminate();
    controller_ = nullptr;
    processor_ = nullptr;
    if (component_)
        component_->terminate();
    component_ = nullptr;
    module_.reset();
}

bool Vst3Instance::load(const std::string& path, const std::string& cid, std::string& error) {
    std::string moduleError;
    module_ = VST3::Hosting::Module::create(path, moduleError);
    if (!module_) {
        error = "nao foi possivel abrir o modulo: " + moduleError;
        return false;
    }
    const auto& factory = module_->getFactory();
    const VST3::Hosting::ClassInfo* chosen = nullptr;
    const auto classes = factory.classInfos();
    for (const auto& ci : classes) {
        if (ci.category() != kVstAudioEffectClass)
            continue;
        if (cid.empty() || cid == "-" ? ci.subCategoriesString().find("Instrument") == std::string::npos
                                      : ci.ID().toString() == cid) {
            chosen = &ci;
            break;
        }
    }
    if (!chosen) {
        error = cid.empty() || cid == "-" ? "o modulo nao tem nenhum efeito de audio"
                                          : "efeito " + cid + " nao encontrado no modulo";
        return false;
    }

    component_ = factory.createInstance<IComponent>(chosen->ID());
    if (!component_ || component_->initialize(&hostContext_) != kResultOk) {
        error = "o plugin nao inicializou";
        component_ = nullptr;
        return false;
    }
    processor_ = U::cast<IAudioProcessor>(component_);
    if (!processor_) {
        error = "o plugin nao processa audio (IAudioProcessor ausente)";
        return false;
    }

    if (auto single = U::cast<IEditController>(component_)) {
        controller_ = single;
        singleComponent_ = true;
    } else {
        TUID controllerId;
        if (component_->getControllerClassId(controllerId) == kResultOk) {
            controller_ = factory.createInstance<IEditController>(VST3::UID::fromTUID(controllerId));
            if (controller_ && controller_->initialize(&hostContext_) != kResultOk)
                controller_ = nullptr;
        }
    }
    if (controller_ && !singleComponent_) {
        auto componentCP = U::cast<IConnectionPoint>(component_);
        auto controllerCP = U::cast<IConnectionPoint>(controller_);
        if (componentCP && controllerCP) {
            componentProxy_ = owned(new ConnectionProxy(componentCP));
            controllerProxy_ = owned(new ConnectionProxy(controllerCP));
            componentProxy_->connect(controllerCP);
            controllerProxy_->connect(componentCP);
        }
    }
    if (controller_) {
        MemoryStream stream;
        if (component_->getState(&stream) == kResultOk) {
            stream.seek(0, IBStream::kIBSeekSet, nullptr);
            controller_->setComponentState(&stream);
        }
        controller_->setComponentHandler(this);
    }
    name_ = chosen->name();
    vendor_ = chosen->vendor();
    cid_ = chosen->ID().toString();
    return true;
}

void Vst3Instance::deactivate() {
    if (!active_)
        return;
    processor_->setProcessing(false);
    component_->setActive(false);
    data_.unprepare();
    active_ = false;
}

bool Vst3Instance::prepare(double sampleRate, int channels, int maxFrames, std::string& error) {
    if (!component_) {
        error = "nenhum plugin carregado";
        return false;
    }
    std::lock_guard lock(processMutex_);
    deactivate();

    const int nIn = component_->getBusCount(kAudio, kInput);
    const int nOut = component_->getBusCount(kAudio, kOutput);
    std::vector<SpeakerArrangement> ins(static_cast<std::size_t>(nIn)), outs(static_cast<std::size_t>(nOut));
    for (int i = 0; i < nIn; ++i)
        processor_->getBusArrangement(kInput, i, ins[static_cast<std::size_t>(i)]);
    for (int i = 0; i < nOut; ++i)
        processor_->getBusArrangement(kOutput, i, outs[static_cast<std::size_t>(i)]);
    const SpeakerArrangement wanted = arrangementFor(channels);
    if (nIn > 0)
        ins[0] = wanted;
    if (nOut > 0)
        outs[0] = wanted;
    // A plug-in may refuse (e.g. mono-only): then we keep its own layout and map.
    processor_->setBusArrangements(ins.data(), nIn, outs.data(), nOut);

    SpeakerArrangement arr = 0;
    mainInputChannels_ = nIn > 0 && processor_->getBusArrangement(kInput, 0, arr) == kResultOk
                             ? SpeakerArr::getChannelCount(arr) : 0;
    mainOutputChannels_ = nOut > 0 && processor_->getBusArrangement(kOutput, 0, arr) == kResultOk
                              ? SpeakerArr::getChannelCount(arr) : 0;
    for (int i = 0; i < nIn; ++i)
        component_->activateBus(kAudio, kInput, i, i == 0);
    for (int i = 0; i < nOut; ++i)
        component_->activateBus(kAudio, kOutput, i, i == 0);

    ProcessSetup setup{kRealtime, kSample32, maxFrames, sampleRate};
    if (processor_->setupProcessing(setup) != kResultOk) {
        error = "o plugin recusou a configuracao de processamento";
        return false;
    }
    if (component_->setActive(true) != kResultOk) {
        error = "o plugin nao ativou";
        return false;
    }
    data_.prepare(*component_, maxFrames, kSample32);
    data_.inputParameterChanges = &inputChanges_;
    data_.processContext = nullptr;
    processor_->setProcessing(true);
    maxFrames_ = maxFrames;
    latency_.store(static_cast<int>(processor_->getLatencySamples()));
    active_ = true;
    return true;
}

void Vst3Instance::process(const float* input, float* output, int stride, int channels, int frames) noexcept {
    std::unique_lock lock(processMutex_, std::try_to_lock);
    auto passThrough = [&] {
        for (int c = 0; c < channels; ++c)
            std::memcpy(output + c * stride, input + c * stride, sizeof(float) * static_cast<std::size_t>(frames));
    };
    if (!lock.owns_lock() || !active_ || frames > maxFrames_) {
        passThrough();
        return;
    }

    inputChanges_.clearQueue();
    {
        std::unique_lock edits(editsMutex_, std::try_to_lock);
        if (edits.owns_lock()) {
            for (const auto& [id, value] : pendingEdits_) {
                int32 index = 0;
                if (auto* queue = inputChanges_.addParameterData(id, index)) {
                    int32 point = 0;
                    queue->addPoint(0, value, point);
                }
            }
            pendingEdits_.clear();
        }
    }

    data_.numSamples = frames;
    if (data_.numInputs > 0 && data_.inputs[0].channelBuffers32) {
        const auto& bus = data_.inputs[0];
        for (int c = 0; c < bus.numChannels; ++c) {
            float* dst = bus.channelBuffers32[c];
            if (channels == 0) {
                std::fill(dst, dst + frames, 0.0f);
            } else if (bus.numChannels == 1 && channels > 1) { // mono plug-in: feed the mix
                for (int i = 0; i < frames; ++i) {
                    float sum = 0.0f;
                    for (int k = 0; k < channels; ++k)
                        sum += input[k * stride + i];
                    dst[i] = sum / static_cast<float>(channels);
                }
            } else {
                std::memcpy(dst, input + std::min(c, channels - 1) * stride, sizeof(float) * static_cast<std::size_t>(frames));
            }
        }
    }

    if (processor_->process(data_) != kResultOk || data_.numOutputs == 0 || !data_.outputs[0].channelBuffers32) {
        passThrough();
        return;
    }
    const auto& out = data_.outputs[0];
    for (int c = 0; c < channels; ++c) {
        const float* src = c < out.numChannels ? out.channelBuffers32[c]
                         : out.numChannels == 1 ? out.channelBuffers32[0]
                                                : input + c * stride; // channel the plug-in does not have
        std::memcpy(output + c * stride, src, sizeof(float) * static_cast<std::size_t>(frames));
    }
}

std::string Vst3Instance::getState() {
    std::string out = "EQX1";
    MemoryStream componentState, controllerState;
    if (component_)
        component_->getState(&componentState);
    if (controller_ && !singleComponent_)
        controller_->getState(&controllerState);
    appendU32(out, static_cast<std::uint32_t>(componentState.getSize()));
    out.append(componentState.getData() ? componentState.getData() : "", static_cast<std::size_t>(componentState.getSize()));
    appendU32(out, static_cast<std::uint32_t>(controllerState.getSize()));
    out.append(controllerState.getData() ? controllerState.getData() : "", static_cast<std::size_t>(controllerState.getSize()));
    return out;
}

bool Vst3Instance::setState(const std::string& bytes) {
    if (!component_ || bytes.size() < 12 || bytes.compare(0, 4, "EQX1") != 0)
        return false;
    std::size_t pos = 4;
    std::uint32_t componentSize = 0, controllerSize = 0;
    if (!readU32(bytes, pos, componentSize) || pos + componentSize > bytes.size())
        return false;
    std::string componentBytes = bytes.substr(pos, componentSize);
    pos += componentSize;
    if (!readU32(bytes, pos, controllerSize) || pos + controllerSize > bytes.size())
        return false;
    std::string controllerBytes = bytes.substr(pos, controllerSize);

    std::lock_guard lock(processMutex_);
    if (!componentBytes.empty()) {
        MemoryStream stream(componentBytes.data(), static_cast<TSize>(componentBytes.size()));
        component_->setState(&stream);
        if (controller_) {
            stream.seek(0, IBStream::kIBSeekSet, nullptr);
            controller_->setComponentState(&stream);
        }
    }
    if (!controllerBytes.empty() && controller_ && !singleComponent_) {
        MemoryStream stream(controllerBytes.data(), static_cast<TSize>(controllerBytes.size()));
        controller_->setState(&stream);
    }
    return true;
}

IPlugView* Vst3Instance::createEditor() {
    return controller_ ? controller_->createView(ViewType::kEditor) : nullptr;
}

tresult PLUGIN_API Vst3Instance::performEdit(ParamID id, ParamValue value) {
    std::lock_guard lock(editsMutex_);
    pendingEdits_.emplace_back(id, value);
    return kResultOk;
}

tresult PLUGIN_API Vst3Instance::restartComponent(int32 flags) {
    if ((flags & kLatencyChanged) && processor_)
        latency_.store(static_cast<int>(processor_->getLatencySamples()));
    return kResultOk;
}

tresult PLUGIN_API Vst3Instance::queryInterface(const TUID iid, void** obj) {
    if (FUnknownPrivate::iidEqual(iid, IComponentHandler::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid)) {
        *obj = static_cast<IComponentHandler*>(this);
        return kResultOk;
    }
    *obj = nullptr;
    return kNoInterface;
}

} // namespace eqx::pluginhost
