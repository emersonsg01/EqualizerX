#include "eqx/common/log.hpp"
#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/line_buffer.hpp"
#include "eqx/ipc/local_server.hpp"
#include "platform_io.hpp"

#include <atomic>
#include <cstring>
#include <exception>
#include <list>
#include <mutex>
#include <thread>

#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace eqx::ipc {
namespace {

constexpr int kPollIntervalMs = 100;

bool fillAddress(const std::string& path, sockaddr_un& address) {
    std::memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path))
        return false;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    return true;
}

bool endpointAcceptsConnections(const std::string& path) {
    sockaddr_un address{};
    if (!fillAddress(path, address))
        return false;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return false;
    const bool ok = ::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    ::close(fd);
    return ok;
}

} // namespace

struct LocalServer::Impl {
    struct Session {
        int fd = -1;
        std::thread thread;
        std::atomic<bool> finished{false};
    };

    std::string name;
    std::string path;
    RequestHandler handler;

    std::atomic<bool> running{false};
    int listenFd = -1;
    std::thread acceptThread;

    std::mutex sessionsMutex;
    std::list<std::unique_ptr<Session>> sessions;
    std::atomic<std::size_t> clients{0};

    void acceptLoop() {
        while (running.load()) {
            pollfd pfd{listenFd, POLLIN, 0};
            const int ready = ::poll(&pfd, 1, kPollIntervalMs);
            if (ready > 0 && (pfd.revents & POLLIN)) {
                const int clientFd = ::accept(listenFd, nullptr, nullptr);
                if (clientFd >= 0) {
                    detail::disableSigpipe(clientFd);
                    startSession(clientFd);
                }
            }
            reapFinishedSessions();
        }
    }

    void startSession(int fd) {
        auto session = std::make_unique<Session>();
        session->fd = fd;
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
            pollfd pfd{session.fd, POLLIN, 0};
            const int ready = ::poll(&pfd, 1, kPollIntervalMs);
            if (ready <= 0)
                continue;

            const auto received = ::recv(session.fd, data, sizeof(data), 0);
            if (received <= 0)
                break;

            if (!buffer.append(std::string_view(data, static_cast<std::size_t>(received)))) {
                detail::sendAll(session.fd, makeLine("ERROR line too long"));
                break;
            }

            while (auto line = buffer.nextLine()) {
                std::string response;
                try {
                    response = handler(*line);
                } catch (const std::exception& e) {
                    response = std::string("ERROR ") + e.what();
                }
                if (!detail::sendAll(session.fd, makeLine(response))) {
                    open = false;
                    break;
                }
            }
        }

        ::close(session.fd);
        session.fd = -1;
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
    impl_->path = endpointPath(impl_->name);
    impl_->handler = std::move(handler);
}

LocalServer::~LocalServer() { stop(); }

StartResult LocalServer::start() {
    auto& d = *impl_;
    if (d.running.load())
        return StartResult::Ok;

    sockaddr_un address{};
    if (!fillAddress(d.path, address)) {
        log::error("IPC: caminho do socket muito longo: {}", d.path);
        return StartResult::Error;
    }

    if (endpointAcceptsConnections(d.path))
        return StartResult::AlreadyRunning;
    ::unlink(d.path.c_str()); // stale socket left by a crashed instance

    d.listenFd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (d.listenFd < 0) {
        log::error("IPC: socket() falhou: {}", std::strerror(errno));
        return StartResult::Error;
    }

    if (::bind(d.listenFd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        ::listen(d.listenFd, 16) != 0) {
        log::error("IPC: bind/listen em {} falhou: {}", d.path, std::strerror(errno));
        ::close(d.listenFd);
        d.listenFd = -1;
        return StartResult::Error;
    }
    ::chmod(d.path.c_str(), S_IRUSR | S_IWUSR); // current user only

    d.running.store(true);
    d.acceptThread = std::thread([&d] { d.acceptLoop(); });
    return StartResult::Ok;
}

void LocalServer::stop() {
    auto& d = *impl_;
    if (!d.running.exchange(false))
        return;

    if (d.acceptThread.joinable())
        d.acceptThread.join();

    std::list<std::unique_ptr<Impl::Session>> sessions;
    {
        std::lock_guard lock(d.sessionsMutex);
        sessions.swap(d.sessions);
    }
    for (auto& session : sessions) {
        if (session->thread.joinable())
            session->thread.join();
    }

    ::close(d.listenFd);
    d.listenFd = -1;
    ::unlink(d.path.c_str());
}

bool LocalServer::isRunning() const noexcept { return impl_->running.load(); }

std::size_t LocalServer::clientCount() const noexcept { return impl_->clients.load(); }

const std::string& LocalServer::name() const noexcept { return impl_->name; }

} // namespace eqx::ipc
