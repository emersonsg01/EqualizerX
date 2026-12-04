#include "service_launcher.hpp"

#include "eqx/ipc/endpoint.hpp"

#include <cstdlib>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <climits>
#include <fcntl.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace eqx::cli {
namespace {

std::filesystem::path serviceExecutable() {
#ifdef _WIN32
    return executableDirectory() / "TesseractEqualizerService.exe";
#else
    return executableDirectory() / "TesseractEqualizerService";
#endif
}

std::filesystem::path envPath(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? std::filesystem::path(value) : std::filesystem::path();
}

} // namespace

std::filesystem::path executableDirectory() {
#ifdef _WIN32
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (size < buffer.size()) {
            buffer.resize(size);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return std::filesystem::path(buffer).parent_path();
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size + 1, '\0');
    _NSGetExecutablePath(buffer.data(), &size);
    return std::filesystem::weakly_canonical(buffer.data()).parent_path();
#else
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

std::filesystem::path serviceLogPath() {
#ifdef _WIN32
    std::filesystem::path base = envPath("LOCALAPPDATA");
#elif defined(__APPLE__)
    std::filesystem::path base = envPath("HOME") / "Library" / "Application Support";
#else
    std::filesystem::path base = envPath("XDG_DATA_HOME");
    if (base.empty())
        base = envPath("HOME") / ".local" / "share";
#endif
    return base / "Tesseract Studio" / "Tesseract Equalizer" / "logs" / "service.log";
}

bool launchService(const std::string& endpoint, std::string& error) {
    const auto exe = serviceExecutable();
    if (!std::filesystem::exists(exe)) {
        error = "executavel nao encontrado: " + exe.string();
        return false;
    }
    const auto log = serviceLogPath();
    std::error_code ec;
    std::filesystem::create_directories(log.parent_path(), ec);

#ifdef _WIN32
    std::wstring commandLine = L"\"" + exe.wstring() + L"\" --log-file \"" + log.wstring() + L"\"";
    if (endpoint != eqx::ipc::kServiceEndpoint)
        commandLine += L" --endpoint \"" + std::filesystem::path(endpoint).wstring() + L"\"";

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const BOOL ok = CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                                   DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW,
                                   nullptr, exe.parent_path().c_str(), &startup, &process);
    if (!ok) {
        error = "CreateProcess falhou (erro " + std::to_string(GetLastError()) + ")";
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#else
    const pid_t pid = fork();
    if (pid < 0) {
        error = "fork falhou";
        return false;
    }
    if (pid == 0) {
        setsid(); // detach from the terminal session
        const int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
        }
        const std::string exeStr = exe.string();
        const std::string logStr = log.string();
        std::vector<const char*> args = {exeStr.c_str(), "--log-file", logStr.c_str()};
        if (endpoint != eqx::ipc::kServiceEndpoint) {
            args.push_back("--endpoint");
            args.push_back(endpoint.c_str());
        }
        args.push_back(nullptr);
        execv(exeStr.c_str(), const_cast<char* const*>(args.data()));
        _exit(127);
    }
    return true;
#endif
}

} // namespace eqx::cli
