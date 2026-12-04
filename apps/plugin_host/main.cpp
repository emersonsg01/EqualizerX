// EqualizerXPluginHost - runs one VST3 plug-in in its own process so that a
// crash or hang never reaches the audio service (spec section 8).
//
//   EqualizerXPluginHost --scan <module.vst3> --out <file.json>
//       Lists the module's effects (JSON) and exits.
//   EqualizerXPluginHost --serve <instance> --plugin <module.vst3> --cid <id|-> --parent <pid>
//       Loads the effect, processes audio from the shared block of <instance>
//       and answers control commands on the pipe "EqualizerXPlugin-<instance>".

#include "editor_window.hpp"
#include "vst3_instance.hpp"

#include "eqx/ipc/local_server.hpp"
#include "eqx/plugins/plugin_protocol.hpp"

#include <nlohmann/json.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <avrt.h>
#include <ole2.h>
#include <shellapi.h>

#include <atomic>
#include <charconv>
#include <deque>
#include <fstream>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace eqx;
namespace protocol = eqx::plugins::protocol;

std::string narrow(const std::wstring& w) {
    if (w.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring widen(const std::string& s) {
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// ------------------------------------------------------------------ scan

int runScan(const std::string& modulePath, const std::wstring& outFile) {
    nlohmann::json result;
    result["classes"] = nlohmann::json::array();
    std::string error;
    auto module = VST3::Hosting::Module::create(modulePath, error);
    if (!module) {
        result["error"] = error.empty() ? "nao foi possivel abrir o modulo" : error;
    } else {
        for (const auto& ci : module->getFactory().classInfos()) {
            if (ci.category() != kVstAudioEffectClass)
                continue;
            const auto sub = ci.subCategoriesString();
            if (sub.find("Instrument") != std::string::npos)
                continue; // EqualizerX hosts effects only
            result["classes"].push_back({{"cid", ci.ID().toString()},
                                         {"name", ci.name()},
                                         {"vendor", ci.vendor()},
                                         {"version", ci.version()},
                                         {"category", sub}});
        }
    }
    std::ofstream(std::filesystem::path(outFile)) << result.dump();
    return 0;
}

// ------------------------------------------------------------------ serve

constexpr UINT kRunTasks = WM_APP + 1;
constexpr UINT kQuit = WM_APP + 2;

class MainThread {
public:
    explicit MainThread(HWND window) : window_(window) {}

    // Runs fn on the main (UI) thread and waits for it (VST3 threading rules).
    std::string run(std::function<std::string()> fn) {
        std::packaged_task<std::string()> task(std::move(fn));
        auto future = task.get_future();
        {
            std::lock_guard lock(mutex_);
            tasks_.push_back(std::move(task));
        }
        PostMessageW(window_, kRunTasks, 0, 0);
        if (future.wait_for(std::chrono::seconds(15)) != std::future_status::ready)
            return "ERROR o plugin nao respondeu na thread principal";
        return future.get();
    }

    void drain() {
        std::deque<std::packaged_task<std::string()>> tasks;
        {
            std::lock_guard lock(mutex_);
            tasks.swap(tasks_);
        }
        for (auto& t : tasks)
            t();
    }

private:
    HWND window_;
    std::mutex mutex_;
    std::deque<std::packaged_task<std::string()>> tasks_;
};

MainThread* g_main = nullptr;

LRESULT CALLBACK messageWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == kRunTasks && g_main) {
        g_main->drain();
        return 0;
    }
    if (msg == kQuit) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int runServe(const std::string& instance, const std::string& pluginPath, const std::string& cid, DWORD parentPid) {
    // Shared audio block and events created by the service.
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, widen(protocol::mappingName(instance)).c_str());
    HANDLE request = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, widen(protocol::requestEventName(instance)).c_str());
    HANDLE done = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, widen(protocol::doneEventName(instance)).c_str());
    if (!mapping || !request || !done)
        return 2;
    auto* shm = static_cast<protocol::SharedBlock*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    if (!shm || shm->magic != protocol::kMagic || shm->version != protocol::kVersion)
        return 3;

    // Message-only window: survives the modal loops of plug-in editors.
    WNDCLASSW wc{};
    wc.lpfnWndProc = messageWindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"EqxPluginHostMessages";
    RegisterClassW(&wc);
    HWND messages = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    MainThread mainThread(messages);
    g_main = &mainThread;

    auto plugin = std::make_unique<pluginhost::Vst3Instance>();
    std::string loadError;
    const bool loaded = plugin->load(pluginPath, cid, loadError);
    pluginhost::EditorWindow editor;

    // Audio thread: wait for a block, process it, signal back.
    std::atomic<bool> quit{false};
    std::thread audio([&] {
        DWORD taskIndex = 0;
        HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        while (!quit.load()) {
            WaitForSingleObject(request, 250);
            shm->heartbeat.fetch_add(1, std::memory_order_relaxed);
            const std::uint32_t seq = shm->requestSeq.load(std::memory_order_acquire);
            if (seq == shm->doneSeq.load(std::memory_order_relaxed))
                continue;
            const int channels = static_cast<int>(std::min<std::uint32_t>(shm->channels, protocol::kMaxChannels));
            const int frames = static_cast<int>(std::min<std::uint32_t>(shm->frames, protocol::kMaxFrames));
            if (loaded)
                plugin->process(shm->input, shm->output, protocol::kMaxFrames, channels, frames);
            else
                for (int c = 0; c < channels; ++c)
                    std::copy_n(shm->input + c * protocol::kMaxFrames, frames, shm->output + c * protocol::kMaxFrames);
            shm->doneSeq.store(seq, std::memory_order_release);
            SetEvent(done);
        }
        if (mmcss)
            AvRevertMmThreadCharacteristics(mmcss);
    });

    // The service went away (even killed): leave too.
    std::thread parentWatch([&] {
        HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
        if (!parent)
            return;
        HANDLE waits[] = {parent};
        while (!quit.load())
            if (WaitForMultipleObjects(1, waits, FALSE, 500) == WAIT_OBJECT_0) {
                PostMessageW(messages, kQuit, 0, 0);
                break;
            }
        CloseHandle(parent);
    });

    ipc::LocalServer server(protocol::controlEndpoint(instance), [&](std::string_view line) -> std::string {
        const std::string command(line);
        if (command == "PING")
            return "OK";
        if (command == "INFO") {
            if (!loaded)
                return "ERROR " + loadError;
            return "OK " + nlohmann::json{{"name", plugin->name()}, {"vendor", plugin->vendor()},
                                          {"cid", plugin->cid()}, {"latency", plugin->latency()}}.dump();
        }
        if (command.starts_with("PREPARE ")) {
            double rate = 48000.0;
            int channels = 2, maxFrames = 1024;
            if (sscanf_s(command.c_str() + 8, "%lf %d %d", &rate, &channels, &maxFrames) != 3)
                return "ERROR uso: PREPARE <taxa> <canais> <max-quadros>";
            if (!loaded)
                return "ERROR " + loadError;
            return mainThread.run([&]() -> std::string {
                std::string error;
                if (!plugin->prepare(rate, channels, std::min(maxFrames, protocol::kMaxFrames), error))
                    return "ERROR " + error;
                shm->latency = static_cast<std::uint32_t>(plugin->latency());
                return "OK " + std::to_string(plugin->latency());
            });
        }
        if (command == "STATE GET") {
            if (!loaded)
                return "ERROR " + loadError;
            return mainThread.run([&] { return "OK " + protocol::base64Encode(plugin->getState()); });
        }
        if (command.starts_with("STATE SET ")) {
            std::string bytes;
            if (!protocol::base64Decode(std::string_view(command).substr(10), bytes))
                return "ERROR estado invalido";
            return mainThread.run([&]() -> std::string {
                return plugin->setState(bytes) ? "OK" : "ERROR o plugin recusou o estado";
            });
        }
        if (command == "EDITOR") {
            if (!loaded)
                return "ERROR " + loadError;
            return mainThread.run([&]() -> std::string {
                std::string error;
                return editor.open(*plugin, error) ? "OK" : "ERROR " + error;
            });
        }
        if (command == "QUIT") {
            PostMessageW(messages, kQuit, 0, 0);
            return "OK";
        }
        return "ERROR comando desconhecido";
    });
    if (server.start() != ipc::StartResult::Ok) {
        quit = true;
        SetEvent(request);
        audio.join();
        parentWatch.join();
        return 4;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    server.stop();
    quit = true;
    SetEvent(request);
    audio.join();
    parentWatch.join();
    editor.close();
    mainThread.drain();
    g_main = nullptr;
    plugin.reset();
    UnmapViewOfFile(shm);
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args(argv, argv + argc);
    LocalFree(argv);
    auto value = [&](const wchar_t* flag) -> std::wstring {
        for (std::size_t i = 1; i + 1 < args.size(); ++i)
            if (args[i] == flag)
                return args[i + 1];
        return {};
    };

    // No Windows error dialogs: a crash must end the process at once (the
    // service restarts it), and a missing DLL must fail, not wait for a click.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    OleInitialize(nullptr); // plug-in editors expect OLE (drag & drop, clipboard)
    int code = 1;
    if (const auto scan = value(L"--scan"); !scan.empty()) {
        code = runScan(narrow(scan), value(L"--out"));
    } else if (const auto instance = value(L"--serve"); !instance.empty()) {
        code = runServe(narrow(instance), narrow(value(L"--plugin")), narrow(value(L"--cid")),
                        static_cast<DWORD>(std::wcstoul(value(L"--parent").c_str(), nullptr, 10)));
    }
    OleUninitialize();
    return code;
}
