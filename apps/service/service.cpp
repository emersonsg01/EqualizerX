#include "service.hpp"

#include "eqx/common/log.hpp"
#include "eqx/common/version.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>

namespace eqx::service {
namespace {

// Separates entries of multi-item responses (eqxctl prints them on new lines).
constexpr std::string_view kEntrySeparator = " || ";

std::vector<std::string_view> tokenize(std::string_view line) {
    std::vector<std::string_view> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i])))
            ++i;
        const std::size_t start = i;
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
            ++i;
        if (i > start)
            tokens.push_back(line.substr(start, i - start));
    }
    return tokens;
}

std::string toUpper(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return result;
}

std::optional<float> parseFloat(std::string_view text) {
    float value = 0.0f;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc() || ptr != text.data() + text.size())
        return std::nullopt;
    return value;
}

std::vector<std::string> splitCommas(std::string_view text) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto comma = text.find(',', start);
        const auto part = text.substr(start, comma == std::string_view::npos ? std::string_view::npos
                                                                               : comma - start);
        if (!part.empty())
            parts.emplace_back(part);
        if (comma == std::string_view::npos)
            break;
        start = comma + 1;
    }
    return parts;
}

std::string error(std::string_view message) { return "ERROR " + std::string(message); }

// Minimal JSON writing for the machine-readable variants used by the desktop UI.
std::string jsonString(std::string_view text) {
    std::string out = "\"";
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20)
                out += std::format("\\u{:04x}", c);
            else
                out += ch; // UTF-8 passes through
        }
    }
    return out + "\"";
}

std::string jsonPeaks(const std::vector<float>& peaks) {
    std::string out = "[";
    for (std::size_t i = 0; i < peaks.size(); ++i)
        out += std::format("{}{:.1f}", i == 0 ? "" : ",", std::max(peaks[i], -120.0f));
    return out + "]";
}

std::string routeStatusJson(const audio::AudioEngine::RouteStatus& status) {
    std::string outputs;
    for (const auto& o : status.outputs) {
        outputs += std::format(
            "{}{{\"id\":{},\"name\":{},\"running\":{},\"sampleRate\":{},\"channels\":{},"
            "\"frames\":{},\"underruns\":{},\"overruns\":{},\"bufferMs\":{:.1f},\"peakDb\":{},"
            "\"error\":{}}}",
            outputs.empty() ? "" : ",", jsonString(o.deviceId), jsonString(o.deviceName), o.running,
            o.sampleRate, o.channels, o.frames, o.underruns, o.overruns, o.bufferMs,
            jsonPeaks(o.peakDb), jsonString(o.error));
    }
    return std::format("{{\"active\":{},\"source\":{},\"sourceConnected\":{},\"sourceError\":{},"
                       "\"sourceFrames\":{},\"sourcePeakDb\":{},\"outputs\":[{}]}}",
                       status.active, jsonString(status.source), status.sourceConnected,
                       jsonString(status.sourceError), status.sourceFrames,
                       jsonPeaks(status.sourcePeakDb), outputs);
}

} // namespace

Service::Service(std::string endpointName, std::unique_ptr<backends::AudioBackend> backend)
    : startedAt_(std::chrono::steady_clock::now()),
      engine_(backend ? std::move(backend) : backends::createSystemBackend()),
      server_(std::move(endpointName), [this](std::string_view line) { return handleCommand(line); }) {}

ipc::StartResult Service::start() {
    startedAt_ = std::chrono::steady_clock::now();
    shutdownRequested_.store(false);
    return server_.start();
}

void Service::stop() {
    server_.stop();
    engine_.stopRoute();
}

std::string Service::handleCommand(std::string_view line) {
    const auto tokens = tokenize(line);
    if (tokens.empty())
        return error("empty command");

    const std::string command = toUpper(tokens.front());
    const std::vector<std::string_view> args(tokens.begin() + 1, tokens.end());

    if (command == "PING")
        return "PONG";
    if (command == "VERSION")
        return std::format("{} {} ({})", version::kProductName, version::kVersion,
                           version::kCompanyName);
    if (command == "STATUS")
        return commandStatus();
    if (command == "DEVICES")
        return commandDevices(!args.empty() && toUpper(args[0]) == "JSON");
    if (command == "ROUTE")
        return commandRoute(args);
    if (command == "SET")
        return commandSet(args);
    if (command == "GET")
        return commandGet(args);
    if (command == "PARAMS")
        return commandParams(args);
    if (command == "SHUTDOWN") {
        log::info("Encerramento solicitado via IPC");
        shutdownRequested_.store(true);
        return "OK shutting down";
    }
    if (command == "HELP")
        return "COMMANDS PING VERSION STATUS DEVICES ROUTE SET GET PARAMS SHUTDOWN HELP";

    return std::format("ERROR unknown command: {}", tokens.front());
}

std::string Service::commandStatus() {
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - startedAt_);
    const auto route = engine_.routeStatus();
    return std::format("RUNNING uptime_s={} clients={} backend={} route={}", uptime.count(),
                       server_.clientCount(), engine_.backendName(),
                       route.active ? "active" : "idle");
}

std::string Service::commandDevices(bool json) {
    const auto devices = engine_.devices();
    if (json) {
        std::string body;
        for (std::size_t i = 0; i < devices.size(); ++i) {
            const auto& d = devices[i];
            body += std::format(
                "{}{{\"index\":{},\"direction\":\"{}\",\"name\":{},\"default\":{},\"channels\":{},"
                "\"sampleRate\":{},\"id\":{}}}",
                i == 0 ? "" : ",", i, backends::toString(d.direction), jsonString(d.name),
                d.isDefault, d.channels, d.sampleRate, jsonString(d.id));
        }
        return "OK {\"devices\":[" + body + "]}";
    }
    std::string response = std::format("OK {}", devices.size());
    for (std::size_t i = 0; i < devices.size(); ++i) {
        const auto& d = devices[i];
        response += std::format("{}{} | {} | {}{} | {}ch | {:.0f} Hz | {}", kEntrySeparator, i,
                                backends::toString(d.direction), d.name,
                                d.isDefault ? " (padrao)" : "", d.channels, d.sampleRate, d.id);
    }
    return response;
}

std::string Service::commandRoute(const std::vector<std::string_view>& args) {
    if (args.empty())
        return error("use ROUTE START <fonte> <saida[,saida...]> | ROUTE STOP | ROUTE STATUS");

    const std::string sub = toUpper(args[0]);
    if (sub == "START") {
        if (args.size() != 3)
            return error("use ROUTE START <fonte> <saida[,saida...]>");
        std::string message;
        if (!engine_.startRoute(std::string(args[1]), splitCommas(args[2]), message))
            return error(message);
        return std::format("OK route started: {} -> {}", args[1], args[2]);
    }
    if (sub == "STOP") {
        engine_.stopRoute();
        return "OK route stopped";
    }
    if (sub == "STATUS") {
        const auto status = engine_.routeStatus();
        if (args.size() > 1 && toUpper(args[1]) == "JSON")
            return "OK " + routeStatusJson(status);
        if (!status.active)
            return "IDLE";
        std::string response = std::format("ACTIVE source={}", status.source);
        if (!status.sourcePeakDb.empty()) {
            std::string peaks;
            for (float p : status.sourcePeakDb)
                peaks += std::format("{}{:.1f}", peaks.empty() ? "" : "/", std::max(p, -120.0f));
            response += std::format(" | frames={} peak={} dB", status.sourceFrames, peaks);
        }
        if (!status.sourceConnected)
            response += std::format(" (desconectada: {})", status.sourceError);
        for (const auto& o : status.outputs) {
            std::string peaks;
            for (float p : o.peakDb)
                peaks += std::format("{}{:.1f}", peaks.empty() ? "" : "/", std::max(p, -120.0f));
            response += std::format(
                "{}{} | {} | {:.0f} Hz {}ch | frames={} underruns={} overruns={}{} | peak={} dB{}",
                kEntrySeparator, o.deviceName, o.running ? "running" : "desconectado", o.sampleRate,
                o.channels, o.frames, o.underruns, o.overruns,
                o.bufferMs > 0.0 ? std::format(" buffer={:.0f}ms", o.bufferMs) : "",
                peaks.empty() ? "-" : peaks, o.error.empty() ? "" : " | erro: " + o.error);
        }
        return response;
    }
    return error("subcomando ROUTE desconhecido: " + std::string(args[0]));
}

std::string Service::commandSet(const std::vector<std::string_view>& args) {
    if (args.size() != 3)
        return error("use SET <dispositivo|all> <efeito.parametro> <valor>");
    const auto value = parseFloat(args[2]);
    if (!value)
        return error("valor invalido: " + std::string(args[2]));
    std::string message;
    if (!engine_.setParameter(std::string(args[0]), args[1], *value, message))
        return error(message);
    return "OK";
}

std::string Service::commandGet(const std::vector<std::string_view>& args) {
    if (args.size() != 2)
        return error("use GET <dispositivo> <efeito.parametro>");
    std::string message;
    const auto value = engine_.getParameter(std::string(args[0]), args[1], message);
    if (!value)
        return error(message);
    return std::format("OK {}", *value);
}

std::string Service::commandParams(const std::vector<std::string_view>& args) {
    const std::string device = args.empty() ? "default" : std::string(args[0]);
    const bool json = args.size() > 1 && toUpper(args[1]) == "JSON";
    std::string message;
    const auto params = engine_.describeParameters(device, message);
    if (params.empty())
        return error(message);
    if (json) {
        std::string body;
        for (const auto& p : params)
            body += std::format("{}{{\"path\":{},\"value\":{},\"min\":{},\"max\":{},\"unit\":{}}}",
                                body.empty() ? "" : ",", jsonString(p.path), p.value, p.minValue,
                                p.maxValue, jsonString(p.unit));
        return "OK {\"params\":[" + body + "]}";
    }
    std::string response = std::format("OK {}", params.size());
    for (const auto& p : params)
        response += std::format("{}{} = {} [{} .. {}]{}{}", kEntrySeparator, p.path, p.value,
                                p.minValue, p.maxValue, p.unit.empty() ? "" : " ", p.unit);
    return response;
}

} // namespace eqx::service
