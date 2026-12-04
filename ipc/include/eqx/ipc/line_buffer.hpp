#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace eqx::ipc {

// Accumulates bytes from a stream and splits them into '\n'-terminated lines.
// A trailing '\r' is stripped so CRLF clients also work.
class LineBuffer {
public:
    static constexpr std::size_t kMaxLineLength = 8 * 1024 * 1024; // plug-in states travel as one line

    // Returns false when a line exceeds kMaxLineLength; the buffer is cleared.
    [[nodiscard]] bool append(std::string_view data);

    [[nodiscard]] std::optional<std::string> nextLine();

    void clear() noexcept { buffer_.clear(); }
    [[nodiscard]] std::size_t pendingBytes() const noexcept { return buffer_.size(); }

private:
    std::string buffer_;
};

// Turn a message into a single wire line: embedded CR/LF become spaces and a
// terminating '\n' is appended.
[[nodiscard]] std::string makeLine(std::string_view message);

} // namespace eqx::ipc
