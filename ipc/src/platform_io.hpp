#pragma once

// Internal helpers shared by the platform-specific IPC implementations.

#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <sys/socket.h>
#endif

namespace eqx::ipc::detail {

#ifdef _WIN32

inline std::wstring widen(std::string_view text) {
    if (text.empty())
        return {};
    const int size =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

inline bool writeAll(HANDLE handle, std::string_view data) {
    while (!data.empty()) {
        DWORD written = 0;
        if (!WriteFile(handle, data.data(), static_cast<DWORD>(data.size()), &written, nullptr))
            return false;
        data.remove_prefix(written);
    }
    return true;
}

#else

inline bool sendAll(int fd, std::string_view data) {
#ifdef MSG_NOSIGNAL
    constexpr int kFlags = MSG_NOSIGNAL;
#else
    constexpr int kFlags = 0; // macOS: SO_NOSIGPIPE is set on the socket instead
#endif
    while (!data.empty()) {
        const auto sent = ::send(fd, data.data(), data.size(), kFlags);
        if (sent < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

inline void disableSigpipe([[maybe_unused]] int fd) {
#ifdef SO_NOSIGPIPE
    int on = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
}

#endif

} // namespace eqx::ipc::detail
