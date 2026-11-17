#include "eqx/common/log.hpp"
#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/line_buffer.hpp"
#include "eqx/ipc/local_server.hpp"
#include "platform_io.hpp"

#include <atomic>
#include <chrono>
#include <exception>
#include <list>
#include <mutex>
#include <thread>

namespace eqx::ipc {
namespace {

using namespace std::chrono_literals;

constexpr DWORD kPipeBufferSize = 64 * 1024;

HANDLE createPipeInstance(const std::wstring& path, bool firstInstance) {
    const DWORD openMode = PIPE_ACCESS_DUPLEX | (firstInstance ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    const DWORD pipeMode =
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS;
    return CreateNamedPipeW(path.c_str(), openMode, pipeMode, PIPE_UNLIMITED_INSTANCES,
                            kPipeBufferSize, kPipeBufferSize, 0, nullptr);
}

// Blocking pipe calls cannot be interrupted by closing the handle, so keep
// cancelling the thread's synchronous I/O until it reports it has finished.
void cancelAndJoin(std::thread& thread, const std::atomic<bool>& finished) {
    while (!finished.load()) {
        CancelSynchronousIo(thread.native_handle());
        std::this_thread::sleep_for(5ms);
    }
    if (thread.joinable())
        thread.join();
}

} // namespace

struct LocalServer::Impl {
    struct Session {
        HANDLE pipe = INVALID_HANDLE_VALUE;
        std::thread thread;
        std::atomic<bool> finished{false};
    };

    std::string name;
    std::wstring path;
    RequestHandler handler;

    std::atomic<bool> running{false};
    std::atomic<bool> acceptFinished{true};
    std::thread acceptThread;

    std::mutex sessionsMutex;
    std::list<std::unique_ptr<Session>> sessions;
    std::atomic<std::size_t> clients{0};

    void acceptLoop(HANDLE pipe) {
        while (running.load()) {
            if (pipe == INVALID_HANDLE_VALUE) {
                pipe = createPipeInstance(path, false);
                if (pipe == INVALID_HANDLE_VALUE) {
                    log::error("IPC: falha ao criar instancia do pipe {} (erro {})", name,
                               GetLastError());
                    std::this_thread::sleep_for(100ms);
                    continue;
                }
            }

            const bool connected =
                ConnectNamedPipe(pipe, nullptr) ? true : GetLastError() == ERROR_PIPE_CONNECTED;

            if (!running.load())
                break;

            if (connected) {
                // Create the next listening instance before serving this
                // client, so new clients never find the endpoint missing.
                HANDLE next = createPipeInstance(path, false);
                startSession(pipe);
                pipe = next;
            } else {
                CloseHandle(pipe);
                pipe = INVALID_HANDLE_VALUE;
            }
            reapFinishedSessions();
        }

        if (pipe != INVALID_HANDLE_VALUE)
            CloseHandle(pipe);
        acceptFinished.store(true);
    }

    void startSession(HANDLE pipe) {
        auto session = std::make_unique<Session>();
        session->pipe = pipe;
        Session* raw = session.get();
        clients.fetch_add(1);

        std::lock_guard lock(sessionsMutex);
        sessions.push_back(std::move(session));
        raw->thread = std::thread([this, raw] { sessionLoop(*raw); });
    }

    void sessionLoop(Session& session) {
        LineBuffer buffer;
        char data[4096];
        bool open = true;

        while (open && running.load()) {
            DWORD bytesRead = 0;
            if (!ReadFile(session.pipe, data, sizeof(data), &bytesRead, nullptr) || bytesRead == 0)
                break;

            if (!buffer.append(std::string_view(data, bytesRead))) {
                detail::writeAll(session.pipe, makeLine("ERROR line too long"));
                break;
            }

            while (auto line = buffer.nextLine()) {
                std::string response;
                try {
                    response = handler(*line);
                } catch (const std::exception& e) {
                    response = std::string("ERROR ") + e.what();
                }
                if (!detail::writeAll(session.pipe, makeLine(response))) {
                    open = false;
                    break;
                }
            }
        }

        DisconnectNamedPipe(session.pipe);
        CloseHandle(session.pipe);
        session.pipe = INVALID_HANDLE_VALUE;
        clients.fetch_sub(1);
        session.finished.store(true);
    }

    void reapFinishedSessions() {
        std::lock_guard lock(sessionsMutex);
        for (auto it = sessions.begin(); it != sessions.end();) {
            if ((*it)->finished.load()) {
                if ((*it)->thread.joinable())
                    (*it)->thread.join();
                it = sessions.erase(it);
            } else {
                ++it;
            }
        }
    }
};

LocalServer::LocalServer(std::string name, RequestHandler handler)
    : impl_(std::make_unique<Impl>()) {
    impl_->name = std::move(name);
    impl_->path = detail::widen(endpointPath(impl_->name));
    impl_->handler = std::move(handler);
}

LocalServer::~LocalServer() { stop(); }

StartResult LocalServer::start() {
    auto& d = *impl_;
    if (d.running.load())
        return StartResult::Ok;

    HANDLE first = createPipeInstance(d.path, true);
    if (first == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_ACCESS_DENIED || error == ERROR_PIPE_BUSY)
            return StartResult::AlreadyRunning;
        log::error("IPC: nao foi possivel criar o pipe {} (erro {})", d.name, error);
        return StartResult::Error;
    }

    d.running.store(true);
    d.acceptFinished.store(false);
    d.acceptThread = std::thread([&d, first] { d.acceptLoop(first); });
    return StartResult::Ok;
}

void LocalServer::stop() {
    auto& d = *impl_;
    if (!d.running.exchange(false))
        return;

    // Wake ConnectNamedPipe: cancel it and, as a fallback, connect a dummy client.
    while (!d.acceptFinished.load()) {
        CancelSynchronousIo(d.acceptThread.native_handle());
        HANDLE dummy = CreateFileW(d.path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                   OPEN_EXISTING, 0, nullptr);
        if (dummy != INVALID_HANDLE_VALUE)
            CloseHandle(dummy);
        std::this_thread::sleep_for(5ms);
    }
    if (d.acceptThread.joinable())
        d.acceptThread.join();

    std::list<std::unique_ptr<Impl::Session>> sessions;
    {
        std::lock_guard lock(d.sessionsMutex);
        sessions.swap(d.sessions);
    }
    for (auto& session : sessions)
        cancelAndJoin(session->thread, session->finished);
}

bool LocalServer::isRunning() const noexcept { return impl_->running.load(); }

std::size_t LocalServer::clientCount() const noexcept { return impl_->clients.load(); }

const std::string& LocalServer::name() const noexcept { return impl_->name; }

} // namespace eqx::ipc
