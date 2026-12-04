#pragma once

#include "pluginterfaces/gui/iplugview.h"

#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace eqx::pluginhost {

class Vst3Instance;

// Top-level window hosting the plug-in's own editor (main thread only).
class EditorWindow : public Steinberg::IPlugFrame {
public:
    EditorWindow() = default;
    ~EditorWindow();

    bool open(Vst3Instance& plugin, std::string& error);
    void close();

    // IPlugFrame
    Steinberg::tresult PLUGIN_API resizeView(Steinberg::IPlugView* view, Steinberg::ViewRect* newSize) override;
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void resizeClient(int width, int height);

    HWND hwnd_ = nullptr;
    Steinberg::IPlugView* view_ = nullptr;
    bool resizing_ = false;
};

} // namespace eqx::pluginhost
