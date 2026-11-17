#include "eqx/ipc/line_buffer.hpp"

namespace eqx::ipc {

bool LineBuffer::append(std::string_view data) {
    buffer_.append(data);

    const auto lastNewline = buffer_.rfind('\n');
    const std::size_t partial =
        lastNewline == std::string::npos ? buffer_.size() : buffer_.size() - lastNewline - 1;
    if (partial > kMaxLineLength) {
        buffer_.clear();
        return false;
    }
    return true;
}

std::optional<std::string> LineBuffer::nextLine() {
    const auto pos = buffer_.find('\n');
    if (pos == std::string::npos)
        return std::nullopt;

    std::string line = buffer_.substr(0, pos);
    buffer_.erase(0, pos + 1);
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    return line;
}

std::string makeLine(std::string_view message) {
    std::string line(message);
    for (char& c : line) {
        if (c == '\n' || c == '\r')
            c = ' ';
    }
    line.push_back('\n');
    return line;
}

} // namespace eqx::ipc
