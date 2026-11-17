#include "service.hpp"

#include "eqx/common/log.hpp"
#include "eqx/common/version.hpp"

#include <algorithm>
#include <cctype>
#include <format>

namespace eqx::service {
namespace {

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    return text;
}

std::string toUpper(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return result;
}

} // namespace

Service::Service(std::string endpointName)
    : startedAt_(std::chrono::steady_clock::now()),
      server_(std::move(endpointName), [this](std::string_view line) { return handleCommand(line); }) {}

ipc::StartResult Service::start() {
    startedAt_ = std::chrono::steady_clock::now();
    shutdownRequested_.store(false);
    return server_.start();
}

void Service::stop() { server_.stop(); }

std::string Service::handleCommand(std::string_view line) {
    const std::string_view trimmed = trim(line);
    const std::string_view verb = trimmed.substr(0, trimmed.find(' '));
    const std::string command = toUpper(verb);

    if (command == "PING")
        return "PONG";

    if (command == "VERSION")
        return std::format("{} {} ({})", version::kProductName, version::kVersion,
                           version::kCompanyName);

    if (command == "STATUS") {
        const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - startedAt_);
        return std::format("RUNNING uptime_s={} clients={}", uptime.count(),
                           server_.clientCount());
    }

    if (command == "SHUTDOWN") {
        log::info("Encerramento solicitado via IPC");
        shutdownRequested_.store(true);
        return "OK shutting down";
    }

    if (command == "HELP")
        return "COMMANDS PING VERSION STATUS SHUTDOWN HELP";

    return std::format("ERROR unknown command: {}", verb);
}

} // namespace eqx::service
