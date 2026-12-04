// Test VST3 effects used by the plug-in host tests (never shipped):
//   "EqualizerX Test Gain"  - multiplies by a "gain" parameter (default 0.5 = -6 dB)
//   "EqualizerX Test Crash" - processes normally, then crashes on its 40th block
//   "EqualizerX Test Hang"  - processes normally, then never returns from its 40th block
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"

#include <chrono>
#include <thread>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

enum class Mode { Gain, Crash, Hang };
constexpr ParamID kGainId = 0;

class TestEffect : public SingleComponentEffect {
public:
    explicit TestEffect(Mode mode) : mode_(mode) {}

    static FUnknown* createGain(void*) { return static_cast<IAudioProcessor*>(new TestEffect(Mode::Gain)); }
    static FUnknown* createCrash(void*) { return static_cast<IAudioProcessor*>(new TestEffect(Mode::Crash)); }
    static FUnknown* createHang(void*) { return static_cast<IAudioProcessor*>(new TestEffect(Mode::Hang)); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        if (SingleComponentEffect::initialize(context) != kResultOk)
            return kResultFalse;
        addAudioInput(STR16("In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
        parameters.addParameter(STR16("Gain"), nullptr, 0, 0.5, ParameterInfo::kCanAutomate, kGainId);
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs,
                                          int32 numOuts) override {
        // Any layout with the same channel count in and out.
        if (numIns == 1 && numOuts == 1 && SpeakerArr::getChannelCount(inputs[0]) == SpeakerArr::getChannelCount(outputs[0])) {
            return SingleComponentEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
        }
        return kResultFalse;
    }

    tresult PLUGIN_API process(ProcessData& data) override {
        if (data.inputParameterChanges) {
            for (int32 i = 0; i < data.inputParameterChanges->getParameterCount(); ++i) {
                auto* queue = data.inputParameterChanges->getParameterData(i);
                ParamValue value;
                int32 offset;
                if (queue && queue->getParameterId() == kGainId &&
                    queue->getPoint(queue->getPointCount() - 1, offset, value) == kResultOk)
                    gain_ = static_cast<float>(value);
            }
        }
        if (++blocks_ == 40) {
            if (mode_ == Mode::Crash)
                *static_cast<volatile int*>(nullptr) = 1;
            if (mode_ == Mode::Hang)
                for (;;)
                    std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (data.numInputs == 0 || data.numOutputs == 0)
            return kResultOk;
        const int32 channels = std::min(data.inputs[0].numChannels, data.outputs[0].numChannels);
        for (int32 c = 0; c < channels; ++c)
            for (int32 i = 0; i < data.numSamples; ++i)
                data.outputs[0].channelBuffers32[c][i] = data.inputs[0].channelBuffers32[c][i] * gain_;
        return kResultOk;
    }

    tresult PLUGIN_API setState(IBStream* state) override {
        IBStreamer s(state, kLittleEndian);
        float g = 0.5f;
        if (!s.readFloat(g))
            return kResultFalse;
        gain_ = g;
        setParamNormalized(kGainId, g);
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* state) override {
        IBStreamer s(state, kLittleEndian);
        s.writeFloat(gain_);
        return kResultOk;
    }

private:
    Mode mode_;
    float gain_ = 0.5f;
    int blocks_ = 0;
};

} // namespace

BEGIN_FACTORY_DEF("Tesseract Studio", "https://tesseract.studio", "")

DEF_CLASS2(INLINE_UID(0xE0A1B2C3, 0x11114A5B, 0x9C0D1E2F, 0x00000001), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "EqualizerX Test Gain", 0, PlugType::kFx, "1.0.0", kVstVersionString,
           TestEffect::createGain)
DEF_CLASS2(INLINE_UID(0xE0A1B2C3, 0x11114A5B, 0x9C0D1E2F, 0x00000002), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "EqualizerX Test Crash", 0, PlugType::kFx, "1.0.0", kVstVersionString,
           TestEffect::createCrash)
DEF_CLASS2(INLINE_UID(0xE0A1B2C3, 0x11114A5B, 0x9C0D1E2F, 0x00000003), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "EqualizerX Test Hang", 0, PlugType::kFx, "1.0.0", kVstVersionString,
           TestEffect::createHang)

END_FACTORY
