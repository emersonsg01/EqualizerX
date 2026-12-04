#include "eqx/plugins/plugin_slot.hpp"

#include "eqx/plugins/plugin_protocol.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include "eqx/common/log.hpp"
#include "eqx/ipc/local_client.hpp"

#include <nlohmann/json.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace eqx::plugins {
namespace {

std::string utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return {u8.begin(), u8.end()};
}

std::mutex& hostPathMutex() {
    static std::mutex m;
    return m;
}
std::filesystem::path& hostPathStorage() {
    static std::filesystem::path p;
    return p;
}

} // namespace

void setHostExecutable(std::filesystem::path path) {
    std::lock_guard lock(hostPathMutex());
    hostPathStorage() = std::move(path);
}

std::filesystem::path hostExecutable() {
    std::lock_guard lock(hostPathMutex());
    if (!hostPathStorage().empty())
        return hostPathStorage();
#ifdef _WIN32
    wchar_t buffer[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    return std::filesystem::path(std::wstring(buffer, n)).parent_path() / L"TesseractEqualizerPluginHost.exe";
#else
    return "TesseractEqualizerPluginHost";
#endif
}

#ifdef _WIN32

namespace {

std::wstring widen(std::string_view s) {
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string newInstanceName() {
    static std::atomic<unsigned> counter{0};
    return std::format("{}-{}", GetCurrentProcessId(), counter.fetch_add(1));
}

// Every host belongs to this job: if the service dies, Windows kills them too.
HANDLE hostJob() {
    static HANDLE job = [] {
        HANDLE h = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(h, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        return h;
    }();
    return job;
}

// Starts the host with `arguments`; returns the process handle (or nullptr).
HANDLE launchHost(const std::wstring& arguments, std::string& error) {
    const auto exe = hostExecutable();
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + arguments;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                        nullptr, nullptr, &si, &pi)) {
        error = std::format("nao foi possivel iniciar o host de plugins ({}): erro {}", utf8(exe), GetLastError());
        return nullptr;
    }
    AssignProcessToJobObject(hostJob(), pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

} // namespace

struct PluginSlot::Impl {
    mutable std::mutex control; // load / unload / state / editor / supervise
    Info info;                  // guarded by control
    std::string lastState;      // guarded by control

    // Host resources (guarded by control; the audio thread only touches shm and
    // the events while ready == true).
    HANDLE process = nullptr;
    HANDLE mapping = nullptr;
    HANDLE request = nullptr;
    HANDLE done = nullptr;
    protocol::SharedBlock* shm = nullptr;
    ipc::LocalClient client;

    std::atomic<bool> ready{false};
    std::atomic<bool> inProcess{false};
    std::atomic<std::uint64_t> timeouts{0};
    std::uint32_t lastSent = 0; // audio thread
    int stalled = 0;            // consecutive late blocks (audio thread)

    // Restart bookkeeping (control).
    std::vector<std::chrono::steady_clock::time_point> crashTimes;
    std::uint32_t lastHeartbeat = 0;
    std::chrono::steady_clock::time_point heartbeatSeen{};

    dsp::ProcessSpec spec{};
    bool prepared = false;
    std::vector<float> dry; // audio thread scratch

    bool prepareHost(std::string& error) {
        const auto reply = client.request(
            std::format("PREPARE {} {} {}", spec.sampleRate, std::min(spec.numChannels, protocol::kMaxChannels),
                        std::min(spec.maxBlockSize, protocol::kMaxFrames)),
            std::chrono::seconds(10));
        if (!reply || !reply->starts_with("OK")) {
            error = reply ? reply->substr(std::min<std::size_t>(reply->size(), 6)) : "o host nao respondeu";
            return false;
        }
        info.latency = static_cast<int>(shm->latency);
        return true;
    }

    // Stops audio exchange first, then the host.
    void stopHost() noexcept {
        ready.store(false);
        while (inProcess.load())
            std::this_thread::yield();
        if (process) {
            if (client.isConnected())
                (void)client.request("QUIT", std::chrono::milliseconds(1000));
            if (WaitForSingleObject(process, 2000) != WAIT_OBJECT_0)
                TerminateProcess(process, 1);
        }
        client.disconnect();
        if (shm)
            UnmapViewOfFile(shm);
        for (HANDLE* h : {&process, &mapping, &request, &done}) {
            if (*h)
                CloseHandle(*h);
            *h = nullptr;
        }
        shm = nullptr;
        info.running = false;
    }

    bool startHost(const std::string& state, std::string& error) {
        const std::string name = newInstanceName();
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                     static_cast<DWORD>(sizeof(protocol::SharedBlock)),
                                     widen(protocol::mappingName(name)).c_str());
        request = CreateEventW(nullptr, FALSE, FALSE, widen(protocol::requestEventName(name)).c_str());
        done = CreateEventW(nullptr, FALSE, FALSE, widen(protocol::doneEventName(name)).c_str());
        if (!mapping || !request || !done) {
            error = std::format("falha ao criar a memoria compartilhada: erro {}", GetLastError());
            stopHost();
            return false;
        }
        shm = static_cast<protocol::SharedBlock*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
        if (!shm) {
            error = "falha ao mapear a memoria compartilhada";
            stopHost();
            return false;
        }
        std::memset(static_cast<void*>(shm), 0, sizeof(protocol::SharedBlock));
        shm->magic = protocol::kMagic;
        shm->version = protocol::kVersion;
        lastSent = 0;
        stalled = 0;

        const std::wstring args = std::format(L"--serve {} --plugin \"{}\" --cid {} --parent {}", widen(name),
                                              widen(info.path), info.cid.empty() ? L"-" : widen(info.cid),
                                              GetCurrentProcessId());
        process = launchHost(args, error);
        if (!process) {
            stopHost();
            return false;
        }
        // The host loads the plug-in before it starts answering (can take seconds).
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!client.connect(protocol::controlEndpoint(name), std::chrono::milliseconds(200))) {
            if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0 || std::chrono::steady_clock::now() > deadline) {
                error = "o host do plugin terminou ou nao respondeu ao iniciar";
                stopHost();
                return false;
            }
        }
        const auto reply = client.request("INFO", std::chrono::seconds(5));
        if (!reply || !reply->starts_with("OK ")) {
            error = reply ? reply->substr(reply->starts_with("ERROR ") ? 6 : 0) : "o host nao respondeu";
            stopHost();
            return false;
        }
        try {
            const auto j = nlohmann::json::parse(reply->substr(3));
            info.name = j.value("name", "");
            info.vendor = j.value("vendor", "");
            info.cid = j.value("cid", info.cid);
        } catch (const std::exception&) {
        }
        if (!state.empty()) {
            const auto r = client.request("STATE SET " + state, std::chrono::seconds(10));
            if (!r || !r->starts_with("OK"))
                log::warn("Plugin {}: estado salvo nao foi aceito", info.name);
        }
        heartbeatSeen = std::chrono::steady_clock::now();
        lastHeartbeat = shm->heartbeat.load();
        info.running = true;
        if (prepared) {
            if (!prepareHost(error)) {
                stopHost();
                return false;
            }
            ready.store(true);
        }
        return true;
    }
};

PluginSlot::PluginSlot(std::string id) : id_(std::move(id)), impl_(std::make_unique<Impl>()) {}

PluginSlot::~PluginSlot() {
    std::lock_guard lock(impl_->control);
    impl_->stopHost();
}

bool PluginSlot::load(const std::string& path, const std::string& cid, std::string& error, const std::string& state) {
    std::lock_guard lock(impl_->control);
    impl_->stopHost();
    impl_->info = Info{};
    impl_->info.path = path;
    impl_->info.cid = cid;
    impl_->lastState = state;
    impl_->crashTimes.clear();
    impl_->timeouts.store(0);
    if (!impl_->startHost(state, error)) {
        impl_->info = Info{};
        return false;
    }
    impl_->info.loaded = true;
    log::info("Plugin {} ({}) carregado em {}", impl_->info.name, impl_->info.vendor, id_);
    return true;
}

void PluginSlot::unload() {
    std::lock_guard lock(impl_->control);
    impl_->stopHost();
    impl_->info = Info{};
    impl_->lastState.clear();
}

bool PluginSlot::openEditor(std::string& error) {
    std::lock_guard lock(impl_->control);
    if (!impl_->info.running) {
        error = "nenhum plugin ativo neste slot";
        return false;
    }
    const auto reply = impl_->client.request("EDITOR", std::chrono::seconds(10));
    if (!reply || !reply->starts_with("OK")) {
        error = reply ? reply->substr(reply->starts_with("ERROR ") ? 6 : 0) : "o host nao respondeu";
        return false;
    }
    return true;
}

std::optional<std::string> PluginSlot::saveState() {
    std::lock_guard lock(impl_->control);
    if (!impl_->info.loaded)
        return std::nullopt;
    if (impl_->info.running) {
        const auto reply = impl_->client.request("STATE GET", std::chrono::seconds(5));
        if (reply && reply->starts_with("OK "))
            impl_->lastState = reply->substr(3);
    }
    return impl_->lastState;
}

PluginSlot::Info PluginSlot::info() const {
    std::lock_guard lock(impl_->control);
    Info i = impl_->info;
    i.timeouts = impl_->timeouts.load();
    i.running = i.running && impl_->ready.load();
    return i;
}

void PluginSlot::supervise() {
    std::unique_lock lock(impl_->control, std::try_to_lock);
    if (!lock.owns_lock() || !impl_->info.loaded)
        return;
    auto& im = *impl_;
    const auto now = std::chrono::steady_clock::now();

    // A host stuck inside the plug-in stops its heartbeat: kill it.
    if (im.process && im.shm) {
        const auto beat = im.shm->heartbeat.load();
        if (beat != im.lastHeartbeat) {
            im.lastHeartbeat = beat;
            im.heartbeatSeen = now;
        } else if (now - im.heartbeatSeen > std::chrono::seconds(3)) {
            log::warn("Plugin {} travou (sem resposta ha 3 s): encerrando o host", im.info.name);
            TerminateProcess(im.process, 2);
            WaitForSingleObject(im.process, 1000);
        }
    }

    const bool dead = im.process == nullptr || WaitForSingleObject(im.process, 0) == WAIT_OBJECT_0;
    if (!dead)
        return;

    if (im.process) { // just died
        DWORD code = 0;
        GetExitCodeProcess(im.process, &code);
        im.stopHost();
        ++im.info.crashes;
        im.crashTimes.push_back(now);
        im.info.error = std::format("o plugin parou (codigo {:#x}); reiniciando", code);
        log::warn("Plugin {} em {} parou (codigo {:#x})", im.info.name, id_, code);
    }
    std::erase_if(im.crashTimes, [&](auto t) { return now - t > std::chrono::minutes(1); });
    if (im.crashTimes.size() >= 3) {
        im.info.error = "o plugin falhou 3 vezes em 1 minuto e foi desativado (o audio segue sem ele)";
        return; // stays loaded but not running; load() again to retry
    }
    std::string error;
    if (im.startHost(im.lastState, error)) {
        im.info.error = std::format("reiniciado apos falha ({}x)", im.info.crashes);
        log::info("Plugin {} reiniciado em {}", im.info.name, id_);
    } else {
        im.info.error = error;
    }
}

void PluginSlot::onPrepare(const dsp::ProcessSpec& spec) {
    std::lock_guard lock(impl_->control);
    impl_->spec = spec;
    impl_->prepared = true;
    impl_->dry.assign(static_cast<std::size_t>(protocol::kMaxChannels) * protocol::kMaxFrames, 0.0f);
    if (impl_->info.running) {
        impl_->ready.store(false);
        while (impl_->inProcess.load())
            std::this_thread::yield();
        std::string error;
        if (impl_->prepareHost(error))
            impl_->ready.store(true);
        else
            impl_->info.error = error;
    }
}

void PluginSlot::processBlock(dsp::AudioBlock& block) noexcept {
    auto& im = *impl_;
    if (!im.ready.load(std::memory_order_acquire))
        return;
    im.inProcess.store(true);
    if (!im.ready.load()) {
        im.inProcess.store(false);
        return;
    }
    auto* shm = im.shm;
    const int channels = std::min(block.numChannels(), protocol::kMaxChannels);
    const float wet = mix.get();

    for (int start = 0; start < block.numSamples(); start += protocol::kMaxFrames) {
        const int n = std::min(protocol::kMaxFrames, block.numSamples() - start);
        // Deadline: 75% of the block duration (at least 2 ms).
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::microseconds(std::max<long long>(
                                  2000, static_cast<long long>(n / im.spec.sampleRate * 750000.0)));
        auto waitFor = [&](std::uint32_t seq) {
            while (shm->doneSeq.load(std::memory_order_acquire) != seq) {
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                    deadline - std::chrono::steady_clock::now());
                if (left.count() < 0)
                    return false;
                WaitForSingleObject(im.done, static_cast<DWORD>(std::max<long long>(1, left.count())));
            }
            return true;
        };
        // Host still busy with an older block: give it the deadline to catch up,
        // unless it has been stuck for a while (hung) - then stay dry at once.
        if (shm->doneSeq.load(std::memory_order_acquire) != im.lastSent &&
            (im.stalled >= 3 || !waitFor(im.lastSent))) {
            im.timeouts.fetch_add(1, std::memory_order_relaxed);
            ++im.stalled;
            break;
        }
        for (int c = 0; c < channels; ++c)
            std::copy_n(block.channel(c) + start, n, shm->input + c * protocol::kMaxFrames);
        shm->frames = static_cast<std::uint32_t>(n);
        shm->channels = static_cast<std::uint32_t>(channels);
        const std::uint32_t seq = im.lastSent + 1;
        im.lastSent = seq;
        shm->requestSeq.store(seq, std::memory_order_release);
        SetEvent(im.request);
        if (!waitFor(seq)) {
            im.timeouts.fetch_add(1, std::memory_order_relaxed);
            ++im.stalled;
            break; // rest of this block plays dry
        }
        im.stalled = 0;
        for (int c = 0; c < channels; ++c) {
            float* out = block.channel(c) + start;
            const float* processed = shm->output + c * protocol::kMaxFrames;
            if (wet >= 1.0f) {
                std::copy_n(processed, n, out);
            } else {
                for (int i = 0; i < n; ++i)
                    out[i] += (processed[i] - out[i]) * wet;
            }
        }
    }
    im.inProcess.store(false);
}

// ---------------------------------------------------------------- discovery

std::vector<std::filesystem::path> defaultPluginFolders() {
    std::vector<std::filesystem::path> folders;
    if (const wchar_t* common = _wgetenv(L"CommonProgramFiles"))
        folders.emplace_back(std::filesystem::path(common) / L"VST3");
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"))
        folders.emplace_back(std::filesystem::path(local) / L"Programs" / L"Common" / L"VST3");
    return folders;
}

std::vector<PluginDescription> scanModule(const std::filesystem::path& module, std::string& error) {
    std::vector<PluginDescription> result;
    std::error_code exists;
    if (!std::filesystem::exists(module, exists)) {
        error = "arquivo nao encontrado";
        return result;
    }
    wchar_t tempDir[MAX_PATH];
    GetTempPathW(MAX_PATH, tempDir);
    const auto out = std::filesystem::path(tempDir) / std::format(L"eqx-scan-{}.json", widen(newInstanceName()));
    HANDLE process = launchHost(std::format(L"--scan \"{}\" --out \"{}\"", module.wstring(), out.wstring()), error);
    if (!process)
        return result;
    if (WaitForSingleObject(process, 15000) != WAIT_OBJECT_0) {
        TerminateProcess(process, 1);
        error = "o plugin demorou demais para responder (mais de 15 s)";
    }
    DWORD code = 0;
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    std::error_code ec;
    if (error.empty() && code != 0 && !std::filesystem::exists(out, ec))
        error = std::format("o host terminou com erro {:#x} ao abrir o plugin", code);
    if (std::filesystem::exists(out, ec)) {
        try {
            std::ifstream in(out);
            const auto j = nlohmann::json::parse(in);
            if (j.contains("error"))
                error = j["error"].get<std::string>();
            for (const auto& c : j.value("classes", nlohmann::json::array()))
                result.push_back({utf8(module), c.value("cid", ""), c.value("name", ""), c.value("vendor", ""),
                                  c.value("version", ""), c.value("category", "")});
        } catch (const std::exception& e) {
            error = std::format("resposta invalida do host: {}", e.what());
        }
        std::filesystem::remove(out, ec);
    }
    return result;
}

#else // ------------------------------------------------------------- other OS

struct PluginSlot::Impl {
    Info info;
};
PluginSlot::PluginSlot(std::string id) : id_(std::move(id)), impl_(std::make_unique<Impl>()) {}
PluginSlot::~PluginSlot() = default;
bool PluginSlot::load(const std::string&, const std::string&, std::string& error, const std::string&) {
    error = "plugins VST3 ainda nao suportados nesta plataforma";
    return false;
}
void PluginSlot::unload() {}
bool PluginSlot::openEditor(std::string& error) {
    error = "plugins VST3 ainda nao suportados nesta plataforma";
    return false;
}
std::optional<std::string> PluginSlot::saveState() { return std::nullopt; }
PluginSlot::Info PluginSlot::info() const { return impl_->info; }
void PluginSlot::supervise() {}
void PluginSlot::onPrepare(const dsp::ProcessSpec&) {}
void PluginSlot::processBlock(dsp::AudioBlock&) noexcept {}

std::vector<std::filesystem::path> defaultPluginFolders() {
#ifdef __APPLE__
    return {"/Library/Audio/Plug-Ins/VST3"};
#else
    return {"/usr/lib/vst3", "/usr/local/lib/vst3"};
#endif
}
std::vector<PluginDescription> scanModule(const std::filesystem::path&, std::string& error) {
    error = "plugins VST3 ainda nao suportados nesta plataforma";
    return {};
}

#endif

std::vector<PluginDescription> scanPlugins(const std::vector<std::filesystem::path>& folders,
                                           std::vector<std::string>& errors) {
    std::vector<PluginDescription> all;
    for (const auto& folder : folders) {
        std::error_code ec;
        if (!std::filesystem::is_directory(folder, ec))
            continue;
        for (auto it = std::filesystem::recursive_directory_iterator(
                 folder, std::filesystem::directory_options::skip_permission_denied, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec)
                break;
            const auto& p = it->path();
            if (p.extension() != ".vst3")
                continue;
            if (it->is_directory(ec))
                it.disable_recursion_pending(); // a bundle: the module is inside
            std::string error;
            auto found = scanModule(p, error);
            if (!error.empty())
                errors.push_back(std::format("{}: {}", utf8(p.filename()), error));
            all.insert(all.end(), found.begin(), found.end());
        }
    }
    return all;
}

} // namespace eqx::plugins
