// WASAPI backend (Windows): shared-mode, event-driven, float32 streams.
// Each stream owns a dedicated thread registered with MMCSS ("Pro Audio").

#include "eqx/backends/audio_backend.hpp"
#include "eqx/common/log.hpp"

#include <windows.h>
// WRL (COM helpers) must come before initguid.h, which redefines DEFINE_GUID.
#include <wrl/client.h>
#include <wrl/implements.h>
// initguid must precede the headers whose GUIDs/PROPERTYKEYs this file defines.
#include <initguid.h>
// clang-format off
#include <mmdeviceapi.h> // brings propsys.h, required by the PROPERTYKEY header below
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <psapi.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <format>
#include <future>
#include <mutex>
#include <thread>

namespace eqx::backends {
namespace {

using Microsoft::WRL::ComPtr;

constexpr REFERENCE_TIME kBufferDuration = 100000; // 10 ms (shared-mode default period) in 100 ns units

struct ComScope {
    HRESULT hr;
    ComScope() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(hr))
            CoUninitialize();
    }
};

std::string narrow(const wchar_t* text) {
    if (text == nullptr || *text == L'\0')
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    result.resize(static_cast<std::size_t>(size - 1));
    return result;
}

std::wstring widen(const std::string& text) {
    if (text.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
    return result;
}

std::string hresultText(HRESULT hr) {
    switch (hr) {
    case AUDCLNT_E_DEVICE_INVALIDATED: return "dispositivo removido ou desativado";
    case AUDCLNT_E_DEVICE_IN_USE: return "dispositivo em uso exclusivo por outro aplicativo";
    case AUDCLNT_E_UNSUPPORTED_FORMAT: return "formato nao suportado";
    case E_ACCESSDENIED: return "acesso negado (permissao de microfone?)";
    default: return std::format("HRESULT 0x{:08X}", static_cast<unsigned>(hr));
    }
}

ComPtr<IMMDeviceEnumerator> createEnumerator() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                     IID_PPV_ARGS(&enumerator));
    return enumerator;
}

class WasapiStream final : public AudioStream {
public:
    WasapiStream(std::string deviceId, Direction direction, bool loopback, RenderCallback render,
                 CaptureCallback capture)
        : deviceId_(widen(deviceId)), direction_(direction), loopback_(loopback),
          render_(std::move(render)), capture_(std::move(capture)) {}

    // Process loopback capture (see AudioBackend::openProcessCapture).
    WasapiStream(DWORD processId, bool includeTree, CaptureCallback capture)
        : direction_(Direction::Capture), loopback_(false), capture_(std::move(capture)),
          processLoopback_(true), processId_(processId), includeTree_(includeTree) {}

    ~WasapiStream() override {
        stop();
        {
            std::lock_guard lock(controlMutex_);
            command_ = Command::Quit;
        }
        controlCv_.notify_all();
        if (thread_.joinable())
            thread_.join();
        if (stopEvent_ != nullptr)
            CloseHandle(stopEvent_);
    }

    // Initializes the client on the stream thread; blocks until done.
    bool open(std::string& error) {
        stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::promise<std::string> ready;
        auto result = ready.get_future();
        thread_ = std::thread([this, &ready] { threadMain(ready); });
        error = result.get();
        return error.empty();
    }

    bool start() override {
        {
            std::lock_guard lock(controlMutex_);
            if (command_ != Command::Wait)
                return command_ == Command::Run;
            running_.store(true); // before Run: the loop exits as soon as it sees !running_
            command_ = Command::Run;
        }
        controlCv_.notify_all();
        return true;
    }

    void stop() override {
        if (!running_.exchange(false))
            return;
        SetEvent(stopEvent_);
        if (thread_.joinable())
            thread_.join();
    }

    bool isRunning() const override { return running_.load(); }
    StreamFormat format() const override { return format_; }

    std::string lastError() const override {
        std::lock_guard lock(errorMutex_);
        return lastError_;
    }

private:
    enum class Command { Wait, Run, Quit };

    void setError(std::string message) {
        log::error("WASAPI: {}", message);
        std::lock_guard lock(errorMutex_);
        lastError_ = std::move(message);
    }

    void threadMain(std::promise<std::string>& ready) {
        ComScope com;
        std::string error = initialize();
        const bool ok = error.empty();
        ready.set_value(std::move(error)); // `ready` must not be touched after this

        if (!ok)
            return;

        {
            std::unique_lock lock(controlMutex_);
            controlCv_.wait(lock, [this] { return command_ != Command::Wait; });
            if (command_ == Command::Quit) {
                release();
                return;
            }
        }

        DWORD taskIndex = 0;
        HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

        if (direction_ == Direction::Render)
            prefillSilence();

        HRESULT hr = client_->Start();
        if (FAILED(hr)) {
            setError("Start falhou: " + hresultText(hr));
        } else {
            if (direction_ == Direction::Render)
                renderLoop();
            else
                captureLoop();
            client_->Stop();
        }

        if (mmcss != nullptr)
            AvRevertMmThreadCharacteristics(mmcss);
        running_.store(false);
        release();
    }

    std::string initialize() {
        HRESULT hr = S_OK;
        WAVEFORMATEXTENSIBLE wfx{};
        wfx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wfx.Format.wBitsPerSample = 32;
        wfx.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        wfx.Samples.wValidBitsPerSample = 32;
        wfx.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

        if (processLoopback_) {
            // Per-process capture: a virtual device with no mix format of its own;
            // the audio engine converts the process's streams to what we ask for.
            if (auto error = activateProcessLoopback(); !error.empty())
                return error;
            wfx.Format.nChannels = 2;
            wfx.Format.nSamplesPerSec = 48000;
            wfx.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        } else {
            auto enumerator = createEnumerator();
            if (!enumerator)
                return "nao foi possivel criar o enumerador de dispositivos";

            ComPtr<IMMDevice> device;
            hr = enumerator->GetDevice(deviceId_.c_str(), &device);
            if (FAILED(hr))
                return "dispositivo nao encontrado: " + hresultText(hr);

            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client_);
            if (FAILED(hr))
                return "Activate falhou: " + hresultText(hr);

            WAVEFORMATEX* mix = nullptr;
            hr = client_->GetMixFormat(&mix);
            if (FAILED(hr))
                return "GetMixFormat falhou: " + hresultText(hr);

            // Always request float32 at the device's own rate and channel count;
            // AUTOCONVERTPCM lets the audio engine convert if needed.
            wfx.Format.nChannels = mix->nChannels;
            wfx.Format.nSamplesPerSec = mix->nSamplesPerSec;
            wfx.dwChannelMask = mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE
                                    ? reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask
                                    : 0;
            CoTaskMemFree(mix);
        }
        wfx.Format.nBlockAlign = static_cast<WORD>(wfx.Format.nChannels * 4);
        wfx.Format.nAvgBytesPerSec = wfx.Format.nSamplesPerSec * wfx.Format.nBlockAlign;

        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (loopback_ || processLoopback_)
            flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;

        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, kBufferDuration, 0,
                                 reinterpret_cast<WAVEFORMATEX*>(&wfx), nullptr);
        if (FAILED(hr))
            return "Initialize falhou: " + hresultText(hr);

        audioEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        hr = client_->SetEventHandle(audioEvent_);
        if (FAILED(hr))
            return "SetEventHandle falhou: " + hresultText(hr);

        UINT32 bufferFrames = 0;
        client_->GetBufferSize(&bufferFrames);

        if (direction_ == Direction::Render)
            hr = client_->GetService(IID_PPV_ARGS(&renderClient_));
        else
            hr = client_->GetService(IID_PPV_ARGS(&captureClient_));
        if (FAILED(hr))
            return "GetService falhou: " + hresultText(hr);

        format_.sampleRate = wfx.Format.nSamplesPerSec;
        format_.channels = wfx.Format.nChannels;
        format_.bufferFrames = static_cast<int>(bufferFrames);

        REFERENCE_TIME defaultPeriod = 0, minimumPeriod = 0, streamLatency = 0;
        if (FAILED(client_->GetDevicePeriod(&defaultPeriod, &minimumPeriod)) || defaultPeriod <= 0)
            defaultPeriod = 100000; // process loopback has no device period: assume 10 ms
        client_->GetStreamLatency(&streamLatency);
        const auto toFrames = [&](REFERENCE_TIME t) {
            return static_cast<int>(static_cast<double>(t) * format_.sampleRate / 1.0e7 + 0.5);
        };
        format_.periodFrames = std::clamp(toFrames(defaultPeriod), 1, format_.bufferFrames);
        format_.latencyFrames = toFrames(streamLatency);

        planar_.setSize(format_.channels, format_.bufferFrames);
        log::info("WASAPI {}{}: {} Hz {}ch, buffer {} quadros ({:.1f} ms), periodo {:.1f} ms, latencia do driver {:.1f} ms",
                  direction_ == Direction::Render ? "saida"
                  : processLoopback_              ? (includeTree_ ? "programa" : "sistema")
                  : loopback_                     ? "loopback"
                                                  : "entrada",
                  "", format_.sampleRate, format_.channels, format_.bufferFrames,
                  1000.0 * format_.bufferFrames / format_.sampleRate,
                  1000.0 * format_.periodFrames / format_.sampleRate,
                  1000.0 * format_.latencyFrames / format_.sampleRate);
        return {};
    }

    void release() {
        renderClient_.Reset();
        captureClient_.Reset();
        client_.Reset();
        if (audioEvent_ != nullptr) {
            CloseHandle(audioEvent_);
            audioEvent_ = nullptr;
        }
    }

    void prefillSilence() {
        BYTE* data = nullptr;
        const auto frames = static_cast<UINT32>(format_.bufferFrames);
        if (SUCCEEDED(renderClient_->GetBuffer(frames, &data)))
            renderClient_->ReleaseBuffer(frames, AUDCLNT_BUFFERFLAGS_SILENT);
    }

    bool waitForAudio(DWORD timeoutMs) {
        const HANDLE handles[] = {stopEvent_, audioEvent_};
        const DWORD result = WaitForMultipleObjects(2, handles, FALSE, timeoutMs);
        return result != WAIT_OBJECT_0 && running_.load();
    }

    void renderLoop() {
        const int channels = format_.channels;
        while (waitForAudio(200)) {
            UINT32 padding = 0;
            HRESULT hr = client_->GetCurrentPadding(&padding);
            if (FAILED(hr)) {
                setError(hresultText(hr));
                return;
            }
            const UINT32 frames = static_cast<UINT32>(format_.bufferFrames) - padding;
            if (frames == 0)
                continue;

            BYTE* data = nullptr;
            hr = renderClient_->GetBuffer(frames, &data);
            if (FAILED(hr)) {
                setError(hresultText(hr));
                return;
            }

            dsp::AudioBlock block = planar_.block().slice(0, static_cast<int>(frames));
            block.clear();
            render_(block);

            auto* out = reinterpret_cast<float*>(data);
            for (UINT32 i = 0; i < frames; ++i)
                for (int c = 0; c < channels; ++c)
                    out[i * channels + c] = block.channel(c)[i];

            renderClient_->ReleaseBuffer(frames, 0);
        }
    }

    void captureLoop() {
        const int channels = format_.channels;
        // Short timeout: loopback streams may not signal the event while the
        // render device is idle, so poll as a fallback.
        while (true) {
            waitForAudio(10);
            if (!running_.load())
                return;

            UINT32 packet = 0;
            HRESULT hr = captureClient_->GetNextPacketSize(&packet);
            while (SUCCEEDED(hr) && packet > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                hr = captureClient_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
                if (FAILED(hr))
                    break;

                const int n = std::min(static_cast<int>(frames), format_.bufferFrames);
                dsp::AudioBlock block = planar_.block().slice(0, n);
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                    block.clear();
                } else {
                    const auto* in = reinterpret_cast<const float*>(data);
                    for (int i = 0; i < n; ++i)
                        for (int c = 0; c < channels; ++c)
                            block.channel(c)[i] = in[i * channels + c];
                }
                capture_(block);

                captureClient_->ReleaseBuffer(frames);
                hr = captureClient_->GetNextPacketSize(&packet);
            }
            if (FAILED(hr)) {
                setError(hresultText(hr));
                return;
            }
        }
    }

    std::wstring deviceId_;
    Direction direction_;
    bool loopback_;
    RenderCallback render_;
    CaptureCallback capture_;
    bool processLoopback_ = false;
    DWORD processId_ = 0;
    bool includeTree_ = true;

    // Completion handler for ActivateAudioInterfaceAsync (must be agile: FtmBase).
    class ActivationHandler
        : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                              Microsoft::WRL::FtmBase,
                                              IActivateAudioInterfaceCompletionHandler> {
    public:
        ActivationHandler() : done(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
        ~ActivationHandler() override { CloseHandle(done); }

        STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation* operation) override {
            HRESULT activateResult = E_FAIL;
            ComPtr<IUnknown> unknown;
            result = operation->GetActivateResult(&activateResult, &unknown);
            if (SUCCEEDED(result))
                result = activateResult;
            if (SUCCEEDED(result))
                result = unknown.As(&client);
            SetEvent(done);
            return S_OK;
        }

        HANDLE done;
        HRESULT result = E_FAIL;
        ComPtr<IAudioClient> client;
    };

    std::string activateProcessLoopback() {
        AUDIOCLIENT_ACTIVATION_PARAMS params{};
        params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        params.ProcessLoopbackParams.TargetProcessId = processId_;
        params.ProcessLoopbackParams.ProcessLoopbackMode =
            includeTree_ ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE
                         : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;

        PROPVARIANT activation{};
        activation.vt = VT_BLOB;
        activation.blob.cbSize = sizeof(params);
        activation.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

        auto handler = Microsoft::WRL::Make<ActivationHandler>();
        ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
        HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
                                                 __uuidof(IAudioClient), &activation, handler.Get(),
                                                 &operation);
        if (FAILED(hr))
            return "captura por programa indisponivel: " + hresultText(hr);
        if (WaitForSingleObject(handler->done, 5000) != WAIT_OBJECT_0)
            return "captura por programa: o Windows nao respondeu";
        if (FAILED(handler->result))
            return std::format("nao foi possivel capturar o programa (pid {}): {}", processId_,
                               hresultText(handler->result));
        client_ = handler->client;
        return {};
    }

    StreamFormat format_;
    dsp::AudioBuffer planar_;

    ComPtr<IAudioClient> client_;
    ComPtr<IAudioRenderClient> renderClient_;
    ComPtr<IAudioCaptureClient> captureClient_;
    HANDLE audioEvent_ = nullptr;
    HANDLE stopEvent_ = nullptr;

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::mutex controlMutex_;
    std::condition_variable controlCv_;
    Command command_ = Command::Wait;

    mutable std::mutex errorMutex_;
    std::string lastError_;
};

class WasapiBackend final : public AudioBackend {
public:
    std::string_view name() const override { return "wasapi"; }

    std::vector<DeviceInfo> devices() override {
        ComScope com;
        std::vector<DeviceInfo> result;
        auto enumerator = createEnumerator();
        if (!enumerator) {
            log::error("WASAPI: nao foi possivel criar o enumerador de dispositivos");
            return result;
        }

        for (const auto [flow, direction] :
             {std::pair{eRender, Direction::Render}, std::pair{eCapture, Direction::Capture}}) {
            std::string defaultId;
            ComPtr<IMMDevice> defaultDevice;
            if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, &defaultDevice)))
                defaultId = deviceId(defaultDevice.Get());

            ComPtr<IMMDeviceCollection> collection;
            if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection)))
                continue;
            UINT count = 0;
            collection->GetCount(&count);

            for (UINT i = 0; i < count; ++i) {
                ComPtr<IMMDevice> device;
                if (FAILED(collection->Item(i, &device)))
                    continue;
                DeviceInfo info;
                info.id = deviceId(device.Get());
                info.name = friendlyName(device.Get());
                info.direction = direction;
                info.isDefault = info.id == defaultId;
                readMixFormat(device.Get(), info);
                result.push_back(std::move(info));
            }
        }
        return result;
    }

    std::unique_ptr<AudioStream> openRender(const std::string& id, RenderCallback callback,
                                            std::string& error) override {
        auto stream = std::make_unique<WasapiStream>(id, Direction::Render, false,
                                                     std::move(callback), nullptr);
        if (!stream->open(error))
            return nullptr;
        return stream;
    }

    std::unique_ptr<AudioStream> openCapture(const std::string& id, bool loopback,
                                             CaptureCallback callback,
                                             std::string& error) override {
        auto stream = std::make_unique<WasapiStream>(id, Direction::Capture, loopback, nullptr,
                                                     std::move(callback));
        if (!stream->open(error))
            return nullptr;
        return stream;
    }

    std::unique_ptr<AudioStream> openProcessCapture(std::uint32_t processId, bool includeTree,
                                                    CaptureCallback callback,
                                                    std::string& error) override {
        auto stream = std::make_unique<WasapiStream>(static_cast<DWORD>(processId), includeTree,
                                                     std::move(callback));
        if (!stream->open(error))
            return nullptr;
        return stream;
    }

    // Programs with audio sessions on any output, plus processes that own a
    // visible titled window (so a window can be picked before it starts playing).
    std::vector<AudioApplication> applications() override {
        ComScope com;
        std::vector<AudioApplication> apps;
        const DWORD self = GetCurrentProcessId();
        auto find = [&](DWORD pid) -> AudioApplication* {
            for (auto& a : apps)
                if (a.processId == pid)
                    return &a;
            return nullptr;
        };
        auto add = [&](DWORD pid) -> AudioApplication* {
            if (pid == 0 || pid == self)
                return nullptr;
            if (auto* existing = find(pid))
                return existing;
            AudioApplication app;
            app.processId = pid;
            app.processName = processName(pid);
            if (app.processName.empty())
                return nullptr;
            apps.push_back(std::move(app));
            return &apps.back();
        };

        // 1) Audio sessions on every active output.
        if (auto enumerator = createEnumerator()) {
            ComPtr<IMMDeviceCollection> collection;
            if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection))) {
                UINT count = 0;
                collection->GetCount(&count);
                for (UINT i = 0; i < count; ++i) {
                    ComPtr<IMMDevice> device;
                    ComPtr<IAudioSessionManager2> manager;
                    ComPtr<IAudioSessionEnumerator> sessions;
                    if (FAILED(collection->Item(i, &device)) ||
                        FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, &manager)) ||
                        FAILED(manager->GetSessionEnumerator(&sessions)))
                        continue;
                    int n = 0;
                    sessions->GetCount(&n);
                    for (int s = 0; s < n; ++s) {
                        ComPtr<IAudioSessionControl> control;
                        ComPtr<IAudioSessionControl2> control2;
                        if (FAILED(sessions->GetSession(s, &control)) || FAILED(control.As(&control2)))
                            continue;
                        DWORD pid = 0;
                        control2->GetProcessId(&pid);
                        AudioSessionState state = AudioSessionStateInactive;
                        control->GetState(&state);
                        if (auto* app = add(pid))
                            app->playing = app->playing || state == AudioSessionStateActive;
                    }
                }
            }
        }

        // 2) Visible top-level windows with a title.
        struct Ctx {
            std::vector<std::pair<DWORD, std::wstring>> windows;
        } ctx;
        EnumWindows(
            [](HWND hwnd, LPARAM lp) -> BOOL {
                if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr)
                    return TRUE;
                if (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
                    return TRUE;
                wchar_t title[256];
                if (GetWindowTextW(hwnd, title, 256) <= 0)
                    return TRUE;
                DWORD pid = 0;
                GetWindowThreadProcessId(hwnd, &pid);
                reinterpret_cast<Ctx*>(lp)->windows.emplace_back(pid, title);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&ctx));
        for (const auto& [pid, title] : ctx.windows) {
            if (auto* app = add(pid); app && app->windowTitle.empty())
                app->windowTitle = narrow(title.c_str());
        }

        std::stable_sort(apps.begin(), apps.end(),
                         [](const AudioApplication& a, const AudioApplication& b) { return a.playing && !b.playing; });
        return apps;
    }

private:
    static std::string processName(DWORD pid) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process == nullptr)
            return {};
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        std::string name;
        if (QueryFullProcessImageNameW(process, 0, path, &size)) {
            const wchar_t* slash = wcsrchr(path, L'\\');
            name = narrow(slash ? slash + 1 : path);
        }
        CloseHandle(process);
        return name;
    }

    static std::string deviceId(IMMDevice* device) {
        LPWSTR id = nullptr;
        if (FAILED(device->GetId(&id)))
            return {};
        std::string result = narrow(id);
        CoTaskMemFree(id);
        return result;
    }

    static std::string friendlyName(IMMDevice* device) {
        ComPtr<IPropertyStore> store;
        if (FAILED(device->OpenPropertyStore(STGM_READ, &store)))
            return {};
        PROPVARIANT value;
        PropVariantInit(&value);
        std::string result;
        if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR)
            result = narrow(value.pwszVal);
        PropVariantClear(&value);
        return result;
    }

    static void readMixFormat(IMMDevice* device, DeviceInfo& info) {
        ComPtr<IAudioClient> client;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)))
            return;
        WAVEFORMATEX* mix = nullptr;
        if (SUCCEEDED(client->GetMixFormat(&mix))) {
            info.channels = mix->nChannels;
            info.sampleRate = mix->nSamplesPerSec;
            CoTaskMemFree(mix);
        }
    }
};

} // namespace

std::unique_ptr<AudioBackend> createWasapiBackend() { return std::make_unique<WasapiBackend>(); }

} // namespace eqx::backends
