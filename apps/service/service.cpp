#include "service.hpp"

#include "eqx/common/log.hpp"
#include "eqx/common/version.hpp"
#include "eqx/plugins/plugin_protocol.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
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

// Everything from token `index` to the end of the line (names and paths with spaces).
std::string restOfLine(std::string_view line, const std::vector<std::string_view>& args, std::size_t index) {
    if (index >= args.size())
        return {};
    const auto start = static_cast<std::size_t>(args[index].data() - line.data());
    auto rest = line.substr(start);
    while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.back())))
        rest.remove_suffix(1);
    return std::string(rest);
}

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

std::string jsonBools(const std::vector<bool>& values) {
    std::string out = "[";
    for (std::size_t i = 0; i < values.size(); ++i)
        out += std::format("{}{}", i == 0 ? "" : ",", static_cast<bool>(values[i]));
    return out + "]";
}

std::string routeStatusJson(const audio::AudioEngine::RouteStatus& status) {
    std::string outputs;
    for (const auto& o : status.outputs) {
        outputs += std::format(
            "{}{{\"id\":{},\"name\":{},\"running\":{},\"sampleRate\":{},\"channels\":{},"
            "\"frames\":{},\"underruns\":{},\"overruns\":{},\"bufferMs\":{:.1f},\"sourceRate\":{},"
            "\"sourceChannels\":{},\"driftPpm\":{:.0f},\"syncDelayMs\":{:.0f},\"latencyMs\":{:.1f},"
            "\"gainDb\":{:.1f},\"mute\":{},\"channelGainDb\":{},\"channelMute\":{},"
            "\"peakDb\":{},\"error\":{}}}",
            outputs.empty() ? "" : ",", jsonString(o.deviceId), jsonString(o.deviceName), o.running,
            o.sampleRate, o.channels, o.frames, o.underruns, o.overruns, o.bufferMs, o.sourceRate,
            o.sourceChannels, o.driftPpm, o.syncDelayMs, o.latencyMs, o.outputGainDb, o.outputMute,
            jsonPeaks(o.channelGainDb), jsonBools(o.channelMute), jsonPeaks(o.peakDb),
            jsonString(o.error));
    }
    // clickStartNs as a string: it exceeds the 2^53 integer precision of JSON numbers.
    return std::format("{{\"active\":{},\"masterGainDb\":{:.1f},\"masterMute\":{},\"source\":{},"
                       "\"sourceName\":{},\"sourceConnected\":{},\"sourceError\":{},"
                       "\"sourceFrames\":{},\"sourcePeakDb\":{},\"clickStartNs\":\"{}\",\"clickBpm\":{},"
                       "\"outputs\":[{}]}}",
                       status.active, status.masterGainDb, status.masterMute, jsonString(status.source),
                       jsonString(status.sourceName), status.sourceConnected,
                       jsonString(status.sourceError), status.sourceFrames,
                       jsonPeaks(status.sourcePeakDb), status.clickStartNs, status.clickBpm, outputs);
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
    // The engine's destructor stops the route and saves pending settings; calling
    // stopRoute() here would record "stopped by the user" and the route would not
    // come back on the next start.
    server_.stop();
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
    if (command == "APPS") {
        const auto apps = engine_.applications();
        const bool json = !args.empty() && toUpper(args[0]) == "JSON";
        std::string body = json ? "" : std::format("OK {}", apps.size());
        for (const auto& a : apps) {
            if (json)
                body += std::format("{}{{\"pid\":{},\"name\":{},\"title\":{},\"playing\":{}}}",
                                    body.empty() ? "" : ",", a.processId, jsonString(a.processName),
                                    jsonString(a.windowTitle), a.playing);
            else
                body += std::format("{}{} | {}{} | {}", kEntrySeparator, a.processId, a.processName,
                                    a.playing ? " (tocando)" : "", a.windowTitle);
        }
        return json ? "OK {\"apps\":[" + body + "]}" : body;
    }
    if (command == "SPECTRUM") { // SPECTRUM <device>: JSON for the visualizer
        if (args.empty())
            return error("use SPECTRUM <dispositivo>");
        std::string message;
        const auto snap = engine_.spectrum(std::string(args[0]), message);
        if (!snap)
            return error(message);
        auto list = [](const std::vector<float>& v, int decimals) {
            std::string out;
            for (float x : v)
                out += std::format("{}{:.{}f}", out.empty() ? "" : ",", x, decimals);
            return out;
        };
        return std::format("OK {{\"rate\":{},\"rms\":{:.1f},\"freqs\":[{}],\"bands\":[{}],\"wave\":[{}]}}",
                           snap->sampleRate, snap->rmsDb, list(snap->bandHz, 0), list(snap->bandDb, 1),
                           list(snap->wave, 3));
    }
    if (command == "PLUGINS")
        return commandPlugins(args);
    if (command == "PLUGIN")
        return commandPlugin(line, args);
    if (command == "PRESET")
        return commandPreset(line, args);
    if (command == "PLAYER")
        return commandPlayer(line, args);
    if (command == "REMOTE")
        return commandRemote(args);
    if (command == "MEASURE") {
        if (args.size() != 2)
            return error("use MEASURE <saida> <microfone>");
        std::string message;
        double confidence = 0.0;
        const auto latency = engine_.measureLatency(std::string(args[0]), std::string(args[1]), message, &confidence);
        if (!latency)
            return error(message);
        return std::format("OK latency_ms={:.1f} confidence={:.0f}", *latency, confidence);
    }
    if (command == "SHUTDOWN") {
        log::info("Encerramento solicitado via IPC");
        shutdownRequested_.store(true);
        return "OK shutting down";
    }
    if (command == "HELP")
        return "COMMANDS PING VERSION STATUS DEVICES APPS ROUTE SET GET PARAMS SPECTRUM PLUGINS PLUGIN PRESET PLAYER REMOTE MEASURE SHUTDOWN HELP";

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
            std::string conversion;
            if (o.sourceRate > 0.0 && (o.sourceRate != o.sampleRate || o.sourceChannels != o.channels))
                conversion = std::format(" (de {:.0f} Hz {}ch)", o.sourceRate, o.sourceChannels);
            response += std::format(
                "{}{} | {} | {:.0f} Hz {}ch{} | frames={} underruns={} overruns={}{}{} | peak={} dB{}",
                kEntrySeparator, o.deviceName, o.running ? "running" : "desconectado", o.sampleRate,
                o.channels, conversion, o.frames, o.underruns, o.overruns,
                o.bufferMs > 0.0 ? std::format(" buffer={:.0f}ms", o.bufferMs) : "",
                (o.sourceRate > 0.0 ? std::format(" drift={:+.0f}ppm fill={:+.1f}ms", o.driftPpm, o.fillErrorMs) : "") +
                    std::format(" latencia~{:.0f}ms{}", o.latencyMs,
                                o.syncDelayMs > 0.0 ? std::format(" (sync {:.0f}ms)", o.syncDelayMs) : ""),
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

std::string Service::commandPlugins(const std::vector<std::string_view>& args) {
    bool rescan = false, json = false;
    for (auto a : args) {
        rescan |= toUpper(a) == "SCAN";
        json |= toUpper(a) == "JSON";
    }
    std::vector<std::string> errors;
    const auto found = engine_.plugins(rescan, errors);
    if (json) {
        std::string body;
        for (const auto& p : found)
            body += std::format("{}{{\"path\":{},\"cid\":{},\"name\":{},\"vendor\":{},\"version\":{},\"category\":{}}}",
                                body.empty() ? "" : ",", jsonString(p.path), jsonString(p.cid), jsonString(p.name),
                                jsonString(p.vendor), jsonString(p.version), jsonString(p.category));
        std::string errs;
        for (const auto& e : errors)
            errs += (errs.empty() ? "" : ",") + jsonString(e);
        return "OK {\"plugins\":[" + body + "],\"errors\":[" + errs + "]}";
    }
    std::string out = std::format("OK {}", found.size());
    for (const auto& p : found)
        out += std::format("{}{} | {} | {} | {} | {}", kEntrySeparator, p.name, p.vendor, p.category, p.cid, p.path);
    for (const auto& e : errors)
        out += std::format("{}falhou: {}", kEntrySeparator, e);
    return out;
}

std::string Service::commandPlugin(std::string_view line, const std::vector<std::string_view>& args) {
    if (args.empty())
        return error("use PLUGIN LOAD|UNLOAD|EDITOR|STATUS ...");
    const std::string sub = toUpper(args[0]);
    std::string message;
    if (sub == "LOAD") {
        if (args.size() < 5)
            return error("use PLUGIN LOAD <dispositivo> <slot> <cid|-> <caminho.vst3>");
        const std::string cid = args[3] == "-" ? std::string() : std::string(args[3]);
        if (!engine_.loadPlugin(std::string(args[1]), std::string(args[2]), restOfLine(line, args, 4), cid, message))
            return error(message);
        return "OK";
    }
    if (sub == "UNLOAD" || sub == "EDITOR") {
        if (args.size() != 3)
            return error(std::format("use PLUGIN {} <dispositivo> <slot>", sub));
        const bool ok = sub == "UNLOAD" ? engine_.unloadPlugin(std::string(args[1]), std::string(args[2]), message)
                                        : engine_.openPluginEditor(std::string(args[1]), std::string(args[2]), message);
        return ok ? "OK" : error(message);
    }
    if (sub == "STATUS") {
        if (args.size() < 2)
            return error("use PLUGIN STATUS <dispositivo> [JSON]");
        const auto status = engine_.pluginStatus(std::string(args[1]), message);
        if (!status)
            return error(message);
        const bool json = args.size() > 2 && toUpper(args[2]) == "JSON";
        std::string body;
        for (const auto& s : *status) {
            const auto& i = s.info;
            if (json)
                body += std::format("{}{{\"slot\":{},\"enabled\":{},\"mix\":{},\"loaded\":{},\"running\":{},"
                                    "\"name\":{},\"vendor\":{},\"path\":{},\"cid\":{},\"latency\":{},"
                                    "\"timeouts\":{},\"crashes\":{},\"error\":{}}}",
                                    body.empty() ? "" : ",", jsonString(s.slot), s.enabled, s.mix, i.loaded, i.running,
                                    jsonString(i.name), jsonString(i.vendor), jsonString(i.path), jsonString(i.cid),
                                    i.latency, i.timeouts, i.crashes, jsonString(i.error));
            else
                body += std::format("{}{} | {} | {}{}{}", kEntrySeparator, s.slot,
                                    i.loaded ? i.name : "(vazio)",
                                    !i.loaded ? "-" : i.running ? "ativo" : "parado",
                                    i.timeouts ? std::format(" | atrasos={}", i.timeouts) : "",
                                    i.error.empty() ? "" : " | " + i.error);
        }
        return json ? "OK {\"slots\":[" + body + "]}" : "OK" + body;
    }
    return error("use PLUGIN LOAD|UNLOAD|EDITOR|STATUS ...");
}

std::string Service::commandPreset(std::string_view line, const std::vector<std::string_view>& args) {
    if (args.empty())
        return error("use PRESET LIST|SAVE|APPLY|DELETE|EXPORT|IMPORT ...");
    const std::string sub = toUpper(args[0]);
    std::string message;
    if (sub == "LIST") {
        const auto names = engine_.presetNames();
        if (args.size() > 1 && toUpper(args[1]) == "JSON") {
            std::string body;
            for (const auto& n : names)
                body += (body.empty() ? "" : ",") + jsonString(n);
            return "OK {\"presets\":[" + body + "]}";
        }
        std::string out = std::format("OK {}", names.size());
        for (const auto& n : names)
            out += std::string(kEntrySeparator) + n;
        return out;
    }
    if (sub == "SAVE" || sub == "APPLY") {
        if (args.size() < 3)
            return error(std::format("use PRESET {} <dispositivo> <nome>", sub));
        const std::string name = restOfLine(line, args, 2);
        const bool ok = sub == "SAVE" ? engine_.savePreset(std::string(args[1]), name, message)
                                      : engine_.applyPreset(std::string(args[1]), name, message);
        return ok ? "OK" : error(message);
    }
    if (sub == "DELETE") {
        if (args.size() < 2)
            return error("use PRESET DELETE <nome>");
        return engine_.deletePreset(restOfLine(line, args, 1), message) ? "OK" : error(message);
    }
    if (sub == "EXPORT") { // base64 of the .eqxpreset file (JSON)
        if (args.size() < 2)
            return error("use PRESET EXPORT <nome>");
        const auto text = engine_.exportPreset(restOfLine(line, args, 1), message);
        return text ? "OK " + plugins::protocol::base64Encode(*text) : error(message);
    }
    if (sub == "IMPORT") { // PRESET IMPORT <nome...> <base64>
        if (args.size() < 3)
            return error("use PRESET IMPORT <nome> <arquivo-em-base64>");
        const std::string all = restOfLine(line, args, 1);
        const std::string name = all.substr(0, all.size() - args.back().size());
        std::string text;
        if (!plugins::protocol::base64Decode(args.back(), text))
            return error("conteudo invalido");
        auto trimmed = name;
        while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back())))
            trimmed.pop_back();
        return engine_.importPreset(trimmed, text, message) ? "OK" : error(message);
    }
    return error("use PRESET LIST|SAVE|APPLY|DELETE|EXPORT|IMPORT ...");
}

std::string Service::commandPlayer(std::string_view line, const std::vector<std::string_view>& args) {
    auto& player = engine_.player();
    const std::string sub = args.empty() ? "STATUS" : toUpper(args[0]);
    std::string message;
    if (sub == "STATUS") {
        const auto s = player.status();
        const bool json = args.size() > 1 && toUpper(args[1]) == "JSON";
        if (!json) {
            std::string title = s.index >= 0 && s.index < static_cast<int>(s.queue.size())
                                    ? s.queue[static_cast<std::size_t>(s.index)].title : "-";
            return std::format("OK {} | {} | {:.1f}/{:.1f} s | {} faixa(s){}", media::toString(s.state), title,
                               s.position, s.duration, s.queue.size(), s.error.empty() ? "" : " | " + s.error);
        }
        std::string queue;
        for (const auto& t : s.queue)
            queue += std::format("{}{{\"path\":{},\"title\":{},\"artist\":{},\"album\":{},\"duration\":{:.2f}}}",
                                 queue.empty() ? "" : ",", jsonString(t.path), jsonString(t.title),
                                 jsonString(t.artist), jsonString(t.album), t.duration);
        return std::format("OK {{\"state\":\"{}\",\"index\":{},\"position\":{:.2f},\"duration\":{:.2f},"
                           "\"volume\":{:.1f},\"repeat\":\"{}\",\"shuffle\":{},\"error\":{},\"queue\":[{}]}}",
                           media::toString(s.state), s.index, s.position, s.duration, s.volumeDb,
                           media::toString(s.repeat), s.shuffle, jsonString(s.error), queue);
    }
    if (sub == "ADD") {
        if (args.size() < 2)
            return error("use PLAYER ADD <arquivo ou pasta>");
        const int added = player.add(media::fromUtf8(restOfLine(line, args, 1)), message);
        if (added == 0)
            return error(message);
        return std::format("OK {}", added);
    }
    if (sub == "CLEAR") {
        player.clear();
        return "OK";
    }
    if (sub == "REMOVE" || sub == "SEEK" || sub == "VOLUME") {
        if (args.size() != 2)
            return error(std::format("use PLAYER {} <valor>", sub));
        const auto value = parseFloat(args[1]);
        if (!value)
            return error("valor invalido");
        if (sub == "REMOVE")
            return player.remove(static_cast<int>(*value)) ? "OK" : error("faixa inexistente");
        if (sub == "SEEK")
            return player.seek(*value) ? "OK" : error("nada tocando");
        player.setVolumeDb(*value);
        return "OK";
    }
    if (sub == "PLAY") {
        int index = -1;
        if (args.size() > 1) {
            const auto value = parseFloat(args[1]);
            if (!value)
                return error("indice invalido");
            index = static_cast<int>(*value);
        }
        return engine_.playerPlay(index, message) ? "OK" : error(message);
    }
    if (sub == "PAUSE") {
        player.pause();
        return "OK";
    }
    if (sub == "STOP") {
        player.stop();
        return "OK";
    }
    if (sub == "NEXT")
        return player.next() ? "OK" : error("fim da fila");
    if (sub == "PREV")
        return player.previous() ? "OK" : error("fila vazia");
    if (sub == "REPEAT") {
        const std::string mode = args.size() > 1 ? toUpper(args[1]) : "";
        if (mode == "OFF") player.setRepeat(media::Player::Repeat::Off);
        else if (mode == "ALL") player.setRepeat(media::Player::Repeat::All);
        else if (mode == "ONE") player.setRepeat(media::Player::Repeat::One);
        else return error("use PLAYER REPEAT off|all|one");
        return "OK";
    }
    if (sub == "SHUFFLE") {
        const std::string mode = args.size() > 1 ? toUpper(args[1]) : "";
        if (mode != "ON" && mode != "OFF")
            return error("use PLAYER SHUFFLE on|off");
        player.setShuffle(mode == "ON");
        return "OK";
    }
    if (sub == "RELEASE")
        return engine_.playerRelease(message) ? "OK" : error(message);
    if (sub == "FORMATS") {
        std::string out = "OK";
        for (const auto& e : media::supportedExtensions())
            out += " " + e;
        return out;
    }
    return error("use PLAYER STATUS|ADD|CLEAR|REMOVE|PLAY|PAUSE|STOP|NEXT|PREV|SEEK|VOLUME|REPEAT|SHUFFLE|RELEASE|FORMATS");
}

void Service::enableRemote(const std::filesystem::path& configFile) {
    remote_ = std::make_unique<RemoteServer>(
        configFile, [this](std::string_view line) { return handleCommand(line); },
        [this](int index) -> std::string { // the PC player's queue, streamed to TVs
            const auto st = engine_.player().status();
            return index >= 0 && index < static_cast<int>(st.queue.size())
                       ? st.queue[static_cast<std::size_t>(index)].path : std::string();
        });
}

std::string Service::commandRemote(const std::vector<std::string_view>& args) {
    if (!remote_)
        return error("controle remoto indisponivel nesta instancia");
    const std::string sub = args.empty() ? "STATUS" : toUpper(args[0]);
    const std::string value = args.size() > 1 ? toUpper(args[1]) : "";
    std::string message;
    if (sub == "ENABLE") {
        if (value != "ON" && value != "OFF")
            return error("use REMOTE ENABLE on|off");
        return remote_->setEnabled(value == "ON", message) ? "OK" : error(message);
    }
    if (sub == "PAIR") {
        if (value != "ON" && value != "OFF")
            return error("use REMOTE PAIR on|off");
        remote_->setPairing(value == "ON");
        return "OK";
    }
    if (sub == "FORGET") {
        if (args.size() < 2)
            return error("use REMOTE FORGET <aparelho|all>");
        return remote_->forget(std::string(args[1])) ? "OK" : error("aparelho nao encontrado");
    }
    if (sub == "STATUS") {
        const auto s = remote_->status();
        auto list = [](const std::vector<std::string>& v) {
            std::string out;
            for (const auto& x : v)
                out += (out.empty() ? "" : ",") + jsonString(x);
            return "[" + out + "]";
        };
        return std::format("OK {{\"enabled\":{},\"running\":{},\"port\":{},\"pairing\":{},\"code\":{},"
                           "\"devices\":{},\"connected\":{},\"addresses\":{},\"error\":{}}}",
                           s.enabled, s.running, s.port, s.pairing, jsonString(s.code), list(s.devices),
                           list(s.connected), list(s.addresses), jsonString(s.error));
    }
    return error("use REMOTE STATUS|ENABLE|PAIR|FORGET");
}

} // namespace eqx::service
