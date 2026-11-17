#pragma once

// Minimal thread-safe logger for EqualizerX processes.
//
// NOT real-time safe: it allocates and locks. Never call it from the audio
// callback thread; the audio core will publish events through a lock-free
// queue instead (phase 02).

#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace eqx::log {

enum class Level { Debug = 0, Info, Warn, Error };

void setLevel(Level level) noexcept;
[[nodiscard]] Level level() noexcept;

// Also append log lines to a file. Returns false if the file cannot be opened.
bool setFile(const std::filesystem::path& path);

void write(Level level, std::string_view message);

[[nodiscard]] std::string_view toString(Level level) noexcept;

template <class... Args>
void debug(std::format_string<Args...> fmt, Args&&... args) {
    if (level() <= Level::Debug)
        write(Level::Debug, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void info(std::format_string<Args...> fmt, Args&&... args) {
    if (level() <= Level::Info)
        write(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void warn(std::format_string<Args...> fmt, Args&&... args) {
    if (level() <= Level::Warn)
        write(Level::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void error(std::format_string<Args...> fmt, Args&&... args) {
    write(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace eqx::log
