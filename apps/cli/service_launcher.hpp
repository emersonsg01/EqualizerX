#pragma once

#include <filesystem>
#include <string>

namespace eqx::cli {

// Directory of the running executable (EqualizerXService lives next to eqxctl).
[[nodiscard]] std::filesystem::path executableDirectory();

// Per-user log file shared with the desktop app:
//   Windows: %LOCALAPPDATA%\Tesseract Studio\EqualizerX\logs\service.log
//   macOS:   ~/Library/Application Support/Tesseract Studio/EqualizerX/logs/service.log
//   Linux:   ~/.local/share/Tesseract Studio/EqualizerX/logs/service.log
[[nodiscard]] std::filesystem::path serviceLogPath();

// Starts EqualizerXService in the background, detached from this console.
bool launchService(const std::string& endpoint, std::string& error);

} // namespace eqx::cli
