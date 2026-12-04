#pragma once

#include "public.sdk/source/vst/hosting/connectionproxy.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace eqx::pluginhost {

// One VST3 effect: component + controller, connected and kept in sync.
// Every method except process() runs on the host's main (UI) thread, as VST3
// requires; process() runs on the audio thread.
class Vst3Instance : public Steinberg::Vst::IComponentHandler {
public:
    Vst3Instance();
    ~Vst3Instance();

    bool load(const std::string& path, const std::string& cid, std::string& error);
    bool prepare(double sampleRate, int channels, int maxFrames, std::string& error);
    // Audio thread. Planar buffers with `stride` floats per channel.
    void process(const float* input, float* output, int stride, int channels, int frames) noexcept;

    [[nodiscard]] std::string getState();          // raw bytes
    bool setState(const std::string& bytes);
    [[nodiscard]] Steinberg::IPlugView* createEditor(); // caller owns one reference

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] const std::string& vendor() const { return vendor_; }
    [[nodiscard]] const std::string& cid() const { return cid_; }
    [[nodiscard]] int latency() const { return latency_.load(); }

    // IComponentHandler: parameter edits from the plug-in's own editor.
    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override;
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) override;
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }  // owned by Vst3Instance
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

private:
    void deactivate();

    VST3::Hosting::Module::Ptr module_;
    Steinberg::Vst::HostApplication hostContext_;
    Steinberg::IPtr<Steinberg::Vst::IComponent> component_;
    Steinberg::IPtr<Steinberg::Vst::IAudioProcessor> processor_;
    Steinberg::IPtr<Steinberg::Vst::IEditController> controller_;
    Steinberg::IPtr<Steinberg::Vst::ConnectionProxy> componentProxy_, controllerProxy_;
    bool singleComponent_ = false;
    bool active_ = false;

    Steinberg::Vst::HostProcessData data_;
    Steinberg::Vst::ParameterChanges inputChanges_{64};
    int mainInputChannels_ = 0, mainOutputChannels_ = 0;
    int maxFrames_ = 0;

    // Guards plug-in reconfiguration against the audio thread (which only try-locks).
    std::mutex processMutex_;
    // Edits from the editor waiting for the next process() call.
    std::mutex editsMutex_;
    std::vector<std::pair<Steinberg::Vst::ParamID, Steinberg::Vst::ParamValue>> pendingEdits_;

    std::string name_, vendor_, cid_;
    std::atomic<int> latency_{0};
};

} // namespace eqx::pluginhost
