#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/line_buffer.hpp"
#include "eqx/ipc/local_client.hpp"
#include "platform_io.hpp"

#include <algorithm>
#include <thread>

namespace eqx::ipc {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct LocalClient::Impl {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    LineBuffer buffer;
};

LocalClient::LocalClient() : impl_(std::make_unique<Impl>()) {}

LocalClient::~LocalClient() { disconnect(); }

bool LocalClient::connect(std::string_view name, std::chrono::milliseconds timeout) {
    disconnect();
    const std::wstring path = detail::widen(endpointPath(name));
    const auto deadline = Clock::now() + timeout;

    for (;;) {
        HANDLE pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                  OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            DWORD mode = PIPE_READMODE_BYTE;
            SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr);
            impl_->pipe = pipe;
            impl_->buffer.clear();
            return true;
        }

        const DWORD error = GetLastError();
        const auto now = Clock::now();
        if (now >= deadline)
            return false;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);

        if (error == ERROR_PIPE_BUSY) {
            WaitNamedPipeW(path.c_str(), static_cast<DWORD>(std::max<long long>(1, remaining.count())));
        } else if (error == ERROR_FILE_NOT_FOUND) {
            std::this_thread::sleep_for(std::min<std::chrono::milliseconds>(20ms, remaining));
        } else {
            return false;
        }
    }
}

void LocalClient::disconnect() noexcept {
    if (impl_->pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(impl_->pipe);
        impl_->pipe = INVALID_HANDLE_VALUE;
    }
    impl_->buffer.clear();
}

bool LocalClient::isConnected() const noexcept { return impl_->pipe != INVALID_HANDLE_VALUE; }

std::optional<std::string> LocalClient::request(std::string_view line,
                                                std::chrono::milliseconds timeout) {
    if (!isConnected())
        return std::nullopt;

    if (!detail::writeAll(impl_->pipe, makeLine(line))) {
        disconnect();
        return std::nullopt;
    }

    const auto deadline = Clock::now() + timeout;
    for (;;) {
        if (auto response = impl_->buffer.nextLine())
            return response;

        DWORD available = 0;
        if (!PeekNamedPipe(impl_->pipe, nullptr, 0, nullptr, &available, nullptr)) {
            disconnect();
            return std::nullopt;
        }

        if (available > 0) {
            char data[4096];
            DWORD bytesRead = 0;
            const DWORD toRead = std::min<DWORD>(available, sizeof(data));
            if (!ReadFile(impl_->pipe, data, toRead, &bytesRead, nullptr) ||
                !impl_->buffer.append(std::string_view(data, bytesRead))) {
                disconnect();
                return std::nullopt;
            }
            continue;
        }

        if (Clock::now() >= deadline) {
            disconnect(); // a late response would desynchronize the protocol
            return std::nullopt;
        }
        std::this_thread::sleep_for(1ms);
    }
}

} // namespace eqx::ipc
