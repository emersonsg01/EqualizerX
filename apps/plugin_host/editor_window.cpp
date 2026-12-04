#include "editor_window.hpp"

#include "vst3_instance.hpp"

#include "pluginterfaces/base/funknown.h"

namespace eqx::pluginhost {
namespace {

constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
constexpr wchar_t kClassName[] = L"EqxPluginEditor";

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

} // namespace

EditorWindow::~EditorWindow() { close(); }

bool EditorWindow::open(Vst3Instance& plugin, std::string& error) {
    if (hwnd_) { // already open: bring it to the front
        ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
        return true;
    }
    view_ = plugin.createEditor();
    if (!view_) {
        error = "este plugin nao tem editor proprio";
        return false;
    }
    if (view_->isPlatformTypeSupported(Steinberg::kPlatformTypeHWND) != Steinberg::kResultTrue) {
        view_->release();
        view_ = nullptr;
        error = "o editor do plugin nao suporta janelas do Windows";
        return false;
    }

    static const bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = kClassName;
        return RegisterClassW(&wc) != 0;
    }();
    (void)registered;

    Steinberg::ViewRect size{0, 0, 640, 400};
    view_->getSize(&size);
    const DWORD style = kStyle | (view_->canResize() == Steinberg::kResultTrue ? WS_THICKFRAME | WS_MAXIMIZEBOX : 0);
    RECT r{0, 0, size.getWidth(), size.getHeight()};
    AdjustWindowRectEx(&r, style, FALSE, 0);
    const std::wstring title = widen(plugin.name() + " — EqualizerX");
    hwnd_ = CreateWindowExW(0, kClassName, title.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left,
                            r.bottom - r.top, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        view_->release();
        view_ = nullptr;
        error = "nao foi possivel criar a janela do editor";
        return false;
    }
    view_->setFrame(this);
    if (view_->attached(hwnd_, Steinberg::kPlatformTypeHWND) != Steinberg::kResultOk) {
        close();
        error = "o editor do plugin nao abriu";
        return false;
    }
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    return true;
}

void EditorWindow::close() {
    if (view_) {
        view_->removed();
        view_->setFrame(nullptr);
        view_->release();
        view_ = nullptr;
    }
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
}

void EditorWindow::resizeClient(int width, int height) {
    RECT r{0, 0, width, height};
    AdjustWindowRectEx(&r, static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE)), FALSE, 0);
    resizing_ = true;
    SetWindowPos(hwnd_, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    resizing_ = false;
}

Steinberg::tresult PLUGIN_API EditorWindow::resizeView(Steinberg::IPlugView* view, Steinberg::ViewRect* newSize) {
    if (!hwnd_ || !view || !newSize)
        return Steinberg::kInvalidArgument;
    resizeClient(newSize->getWidth(), newSize->getHeight());
    view->onSize(newSize);
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API EditorWindow::queryInterface(const Steinberg::TUID iid, void** obj) {
    if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::IPlugFrame::iid) ||
        Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::FUnknown::iid)) {
        *obj = static_cast<Steinberg::IPlugFrame*>(this);
        return Steinberg::kResultOk;
    }
    *obj = nullptr;
    return Steinberg::kNoInterface;
}

LRESULT CALLBACK EditorWindow::windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* self = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_SIZE:
        if (self && self->view_ && !self->resizing_ && wp != SIZE_MINIMIZED) {
            Steinberg::ViewRect r{0, 0, LOWORD(lp), HIWORD(lp)};
            if (self->view_->checkSizeConstraint(&r) == Steinberg::kResultTrue &&
                (r.getWidth() != LOWORD(lp) || r.getHeight() != HIWORD(lp))) {
                self->resizeClient(r.getWidth(), r.getHeight());
            }
            self->view_->onSize(&r);
        }
        return 0;
    case WM_CLOSE:
        if (self)
            self->close();
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace eqx::pluginhost
