#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/line_buffer.hpp"
#include "eqx/ipc/local_client.hpp"
#include "platform_io.hpp"

#include <algorithm>
#include <cstring>
#include <thread>

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace eqx::ipc {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct LocalClient::Impl {
    int fd = -1;
    LineBuffer buffer;
};

LocalClient::LocalClient() : impl_(std::make_unique<Impl>()) {}

LocalClient::~LocalClient() { disconnect(); }

bool LocalClient::connect(std::string_view name, std::chrono::milliseconds timeout) {
    disconnect();
    const std::string path = endpointPath(name);

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path))
        return false;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);

    const auto deadline = Clock::now() + timeout;
    for (;;) {
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0)
            return false;
        if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) {
            detail::disableSigpipe(fd);
            impl_->fd = fd;
            impl_->buffer.clear();
            return true;
        }
        const int error = errno;
        ::close(fd);

        const auto now = Clock::now();
        if (now >= deadline || (error != ENOENT && error != ECONNREFUSED && error != EAGAIN))
            return false;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        std::this_thread::sleep_for(std::min<std::chrono::milliseconds>(20ms, remaining));
    }
}

void LocalClient::disconnect() noexcept {
    if (impl_->fd >= 0) {
        ::close(impl_->fd);
        impl_->fd = -1;
    }
    impl_->buffer.clear();
}

bool LocalClient::isConnected() const noexcept { return impl_->fd >= 0; }

std::optional<std::string> LocalClient::request(std::string_view line,
                                                std::chrono::milliseconds timeout) {
    if (!isConnected())
        return std::nullopt;

    if (!detail::sendAll(impl_->fd, makeLine(line))) {
        disconnect();
        return std::nullopt;
    }

    const auto deadline = Clock::now() + timeout;
    for (;;) {
        if (auto response = impl_->buffer.nextLine())
            return response;

        const auto now = Clock::now();
        if (now >= deadline) {
            disconnect(); // a late response would desynchronize the protocol
            return std::nullopt;
        }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);

        pollfd pfd{impl_->fd, POLLIN, 0};
        const int ready = ::poll(&pfd, 1, static_cast<int>(std::max<long long>(1, remaining.count())));
        if (ready < 0 && errno != EINTR) {
            disconnect();
            return std::nullopt;
        }
        if (ready <= 0)
            continue;

        char data[4096];
        const auto received = ::recv(impl_->fd, data, sizeof(data), 0);
        if (received <= 0 ||
            !impl_->buffer.append(std::string_view(data, static_cast<std::size_t>(received)))) {
            disconnect();
            return std::nullopt;
        }
    }
}

} // namespace eqx::ipc
