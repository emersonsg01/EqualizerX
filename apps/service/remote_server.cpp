#include "remote_server.hpp"

#include "eqx/common/log.hpp"
#include "eqx/media/decoder.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <random>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
using socket_t = SOCKET;
constexpr socket_t kInvalid = INVALID_SOCKET;
#define closeSocket closesocket
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using socket_t = int;
constexpr socket_t kInvalid = -1;
#define closeSocket close
#endif

namespace eqx::service {
namespace {

constexpr int kDiscoveryPort = 47801;
constexpr std::size_t kMaxLine = 1 << 20;

std::string upper(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

std::string randomDigits(int n) {
    std::random_device rd;
    std::uniform_int_distribution<int> digit(0, 9);
    std::string s;
    for (int i = 0; i < n; ++i)
        s += static_cast<char>('0' + digit(rd));
    return s;
}

std::string randomToken() {
    std::random_device rd;
    std::string s;
    for (int i = 0; i < 4; ++i)
        s += std::format("{:08x}", rd());
    return s;
}

std::string computerName() {
#ifdef _WIN32
    char name[256];
    DWORD size = sizeof(name);
    if (GetComputerNameA(name, &size))
        return std::string(name, size);
#else
    char name[256];
    if (gethostname(name, sizeof(name)) == 0)
        return name;
#endif
    return "PC";
}

bool sendLine(socket_t s, const std::string& line) {
    const std::string data = line + "\n";
    std::size_t sent = 0;
    while (sent < data.size()) {
        const int n = ::send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0)
            return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

struct WinsockInit {
    WinsockInit() {
#ifdef _WIN32
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
#endif
    }
};

} // namespace

RemoteServer::RemoteServer(std::filesystem::path configFile, Handler handler, MediaResolver media)
    : configFile_(std::move(configFile)), handler_(std::move(handler)), media_(std::move(media)) {
    static WinsockInit winsock;
    load();
    if (enabled_) {
        std::string error;
        if (!start(error))
            log::warn("Controle remoto nao iniciou: {}", error);
    }
}

RemoteServer::~RemoteServer() { stop(); }

void RemoteServer::load() {
    std::ifstream in(configFile_);
    if (!in)
        return;
    try {
        const auto j = nlohmann::json::parse(in);
        enabled_ = j.value("enabled", false);
        port_ = j.value("port", 47800);
        for (const auto& d : j.value("devices", nlohmann::json::array()))
            devices_.push_back({d.value("name", ""), d.value("token", "")});
    } catch (const std::exception& e) {
        log::warn("remote.json invalido: {}", e.what());
    }
}

void RemoteServer::save() {
    nlohmann::json j;
    j["enabled"] = enabled_;
    j["port"] = port_;
    j["devices"] = nlohmann::json::array();
    for (const auto& d : devices_)
        j["devices"].push_back({{"name", d.name}, {"token", d.token}});
    std::error_code ec;
    std::filesystem::create_directories(configFile_.parent_path(), ec);
    auto tmp = configFile_;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << j.dump(2);
    }
    std::filesystem::rename(tmp, configFile_, ec);
}

bool RemoteServer::setEnabled(bool enabled, std::string& error) {
    {
        std::lock_guard lock(mutex_);
        enabled_ = enabled;
        save();
    }
    if (!enabled) {
        stop();
        return true;
    }
    return running_.load() || start(error);
}

void RemoteServer::setPairing(bool open) {
    std::lock_guard lock(mutex_);
    pairing_ = open;
    failedAttempts_ = 0;
    if (open) {
        code_ = randomDigits(6);
        pairingUntil_ = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    } else {
        code_.clear();
    }
}

bool RemoteServer::forget(const std::string& device) {
    std::lock_guard lock(mutex_);
    const auto before = devices_.size();
    if (device == "all")
        devices_.clear();
    else
        std::erase_if(devices_, [&](const Device& d) { return d.name == device; });
    save();
    return devices_.size() != before;
}

RemoteServer::Status RemoteServer::status() const {
    std::lock_guard lock(mutex_);
    Status s;
    s.enabled = enabled_;
    s.running = running_.load();
    s.port = port_;
    s.pairing = pairing_ && std::chrono::steady_clock::now() < pairingUntil_;
    if (s.pairing)
        s.code = code_;
    for (const auto& d : devices_)
        s.devices.push_back(d.name);
    s.connected = connected_;
    s.error = error_;
#ifdef _WIN32
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buffer(size);
    auto* addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, addrs, &size) == NO_ERROR) {
        for (auto* a = addrs; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
                continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                char text[INET_ADDRSTRLEN];
                auto* sin = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr);
                inet_ntop(AF_INET, &sin->sin_addr, text, sizeof(text));
                if (std::string(text).rfind("169.254.", 0) != 0)
                    s.addresses.emplace_back(text);
            }
        }
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (auto* a = list; a; a = a->ifa_next)
            if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET) {
                char text[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, text, sizeof(text));
                if (std::string(text) != "127.0.0.1")
                    s.addresses.emplace_back(text);
            }
        freeifaddrs(list);
    }
#endif
    return s;
}

bool RemoteServer::isAllowedRemotely(std::string_view line) {
    const std::string l = upper(line);
    for (const char* blocked : {"SHUTDOWN", "REMOTE", "PLUGIN LOAD", "PLUGIN EDITOR", "PLUGINS", "PLAYER ADD",
                                "PRESET IMPORT", "MEASURE"})
        if (l.rfind(blocked, 0) == 0)
            return false;
    return true;
}

bool RemoteServer::start(std::string& error) {
    socket_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kInvalid) {
        error = "nao foi possivel criar o socket";
        return false;
    }
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<std::uint16_t>(port_));
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(s, 8) != 0) {
        closeSocket(s);
        error = std::format("porta {} ocupada", port_);
        std::lock_guard lock(mutex_);
        error_ = error;
        return false;
    }
    socket_t u = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in uaddr{};
    uaddr.sin_family = AF_INET;
    uaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    uaddr.sin_port = htons(kDiscoveryPort);
    if (u != kInvalid && ::bind(u, reinterpret_cast<sockaddr*>(&uaddr), sizeof(uaddr)) != 0) {
        closeSocket(u);
        u = kInvalid;
        log::warn("Descoberta UDP indisponivel (porta {} ocupada)", kDiscoveryPort);
    }
    listenSocket_ = static_cast<std::uintptr_t>(s);
    udpSocket_ = static_cast<std::uintptr_t>(u);
    running_ = true;
    {
        std::lock_guard lock(mutex_);
        error_.clear();
    }
    acceptThread_ = std::thread([this] { acceptLoop(); });
    if (u != kInvalid)
        discoveryThread_ = std::thread([this] { discoveryLoop(); });
    log::info("Controle remoto ativo na porta {}", port_);
    return true;
}

void RemoteServer::stop() {
    if (!running_.exchange(false))
        return;
    closeSocket(static_cast<socket_t>(listenSocket_));
    if (udpSocket_ != ~std::uintptr_t{0})
        closeSocket(static_cast<socket_t>(udpSocket_));
    {
        std::lock_guard lock(mutex_);
        for (auto c : clientSockets_)
            closeSocket(static_cast<socket_t>(c)); // unblocks recv
    }
    if (acceptThread_.joinable())
        acceptThread_.join();
    if (discoveryThread_.joinable())
        discoveryThread_.join();
    for (auto& t : clients_)
        if (t.joinable())
            t.join();
    clients_.clear();
    clientSockets_.clear();
    connected_.clear();
    listenSocket_ = udpSocket_ = ~std::uintptr_t{0};
    log::info("Controle remoto desligado");
}

void RemoteServer::acceptLoop() {
    const auto listener = static_cast<socket_t>(listenSocket_);
    while (running_.load()) {
        sockaddr_in peer{};
        socklen_t len = sizeof(peer);
        const socket_t c = ::accept(listener, reinterpret_cast<sockaddr*>(&peer), &len);
        if (c == kInvalid)
            break; // closed by stop()
        char text[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &peer.sin_addr, text, sizeof(text));
        std::lock_guard lock(mutex_);
        clientSockets_.push_back(static_cast<std::uintptr_t>(c));
        clients_.emplace_back([this, c, ip = std::string(text)] { serveClient(static_cast<std::uintptr_t>(c), ip); });
    }
}

void RemoteServer::discoveryLoop() {
    const auto u = static_cast<socket_t>(udpSocket_);
    char buffer[256];
    while (running_.load()) {
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        const int n = ::recvfrom(u, buffer, sizeof(buffer) - 1, 0, reinterpret_cast<sockaddr*>(&from), &len);
        if (n <= 0)
            break;
        if (std::string_view(buffer, static_cast<std::size_t>(n)).rfind("EQX_DISCOVER", 0) != 0)
            continue;
        const std::string reply = std::format("EQX_HERE {} {}", port_, computerName());
        ::sendto(u, reply.data(), static_cast<int>(reply.size()), 0, reinterpret_cast<sockaddr*>(&from), len);
    }
}

std::string RemoteServer::handshake(std::string_view line, bool& authenticated, std::string& deviceName) {
    const std::string l(line);
    if (l.rfind("HELLO", 0) == 0)
        return "OK " + computerName();
    std::lock_guard lock(mutex_);
    if (l.rfind("AUTH ", 0) == 0) {
        const std::string token = l.substr(5);
        for (const auto& d : devices_)
            if (!token.empty() && d.token == token) {
                authenticated = true;
                deviceName = d.name;
                return "OK";
            }
        return "ERROR token invalido; pareie de novo";
    }
    if (l.rfind("PAIR ", 0) == 0) {
        const auto space = l.find(' ', 5);
        const std::string code = l.substr(5, space == std::string::npos ? std::string::npos : space - 5);
        std::string name = space == std::string::npos ? "Android" : l.substr(space + 1);
        name = name.substr(0, 64);
        if (!pairing_ || std::chrono::steady_clock::now() >= pairingUntil_)
            return "ERROR o pareamento nao esta aberto no PC (Configuracoes > Controle remoto)";
        if (code != code_) {
            if (++failedAttempts_ >= 5) { // brute force: invalidate the code
                code_ = randomDigits(6);
                failedAttempts_ = 0;
            }
            return "ERROR codigo incorreto";
        }
        const std::string token = randomToken();
        std::erase_if(devices_, [&](const Device& d) { return d.name == name; });
        devices_.push_back({name, token});
        pairing_ = false;
        code_.clear();
        save();
        authenticated = true;
        deviceName = name;
        log::info("Controle remoto pareado: {}", name);
        return "OK " + token;
    }
    return "ERROR autentique-se primeiro (PAIR ou AUTH)";
}

void RemoteServer::serveClient(std::uintptr_t raw, std::string peer) {
    const auto s = static_cast<socket_t>(raw);
#ifdef _WIN32
    DWORD timeout = 120000; // idle clients are dropped after 2 min
#else
    timeval timeout{120, 0};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    bool authenticated = false;
    std::string device;
    std::string buffer;
    char chunk[4096];
    while (running_.load()) {
        const int n = ::recv(s, chunk, sizeof(chunk), 0);
        if (n <= 0)
            break;
        buffer.append(chunk, static_cast<std::size_t>(n));
        if (buffer.size() > kMaxLine)
            break;
        if (!authenticated && (buffer.rfind("GET ", 0) == 0 || buffer.rfind("POST ", 0) == 0 ||
                               buffer.rfind("OPTIONS ", 0) == 0 || buffer.rfind("HEAD ", 0) == 0)) {
            serveHttp(raw, std::move(buffer), peer);
            break;
        }
        std::size_t nl;
        bool ok = true;
        while (ok && (nl = buffer.find('\n')) != std::string::npos) {
            std::string line = buffer.substr(0, nl);
            buffer.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            std::string reply;
            if (!authenticated) {
                reply = handshake(line, authenticated, device);
                if (authenticated) {
                    std::lock_guard lock(mutex_);
                    connected_.push_back(device);
                    log::info("Controle remoto conectado: {} ({})", device, peer);
                }
            } else if (!isAllowedRemotely(line)) {
                reply = "ERROR comando nao permitido pelo controle remoto";
            } else {
                reply = handler_(line);
            }
            ok = sendLine(s, reply);
        }
        if (!ok)
            break;
    }
    if (authenticated) {
        std::lock_guard lock(mutex_);
        if (auto it = std::find(connected_.begin(), connected_.end(), device); it != connected_.end())
            connected_.erase(it);
    }
    std::lock_guard lock(mutex_);
    if (auto it = std::find(clientSockets_.begin(), clientSockets_.end(), raw); it != clientSockets_.end()) {
        clientSockets_.erase(it);
        closeSocket(s);
    }
}

// ---------------------------------------------------------------- HTTP

namespace {

std::string jsonEscape(std::string_view text) {
    std::string out;
    for (const char ch : text) {
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(ch) < 0x20)
                out += std::format("\\u{:04x}", static_cast<int>(ch));
            else
                out += ch;
        }
    }
    return out;
}

bool sendAll(socket_t s, std::string_view data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const int n = ::send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0)
            return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

constexpr std::string_view kCors =
    "Access-Control-Allow-Origin: *\r\n"
    "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
    "Access-Control-Allow-Headers: Content-Type, X-EQX-Token, Range\r\n"
    "Access-Control-Expose-Headers: Content-Range, Content-Length\r\n";

void respond(socket_t s, int status, std::string_view body, std::string_view type = "application/json") {
    const char* text = status == 200 ? "OK" : status == 204 ? "No Content" : status == 400 ? "Bad Request"
                     : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : "Error";
    sendAll(s, std::format("HTTP/1.1 {} {}\r\nContent-Type: {}; charset=utf-8\r\nContent-Length: {}\r\n"
                           "Cache-Control: no-store\r\nConnection: close\r\n{}\r\n",
                           status, text, type, body.size(), kCors));
    sendAll(s, body);
}

std::string mimeFor(const std::filesystem::path& p) {
    std::string ext = media::toUtf8(p.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".m4a" || ext == ".aac" || ext == ".alac") return "audio/mp4";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".wav") return "audio/wav";
    if (ext == ".ogg" || ext == ".opus") return "audio/ogg";
    if (ext == ".wma") return "audio/x-ms-wma";
    if (ext == ".mp4" || ext == ".m4v") return "video/mp4";
    if (ext == ".webm") return "video/webm";
    if (ext == ".mkv") return "video/x-matroska";
    if (ext == ".mov") return "video/quicktime";
    return "application/octet-stream";
}

std::string queryParam(std::string_view target, std::string_view name) {
    const auto q = target.find('?');
    if (q == std::string_view::npos)
        return {};
    std::string_view query = target.substr(q + 1);
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto pair = query.substr(0, amp);
        const auto eq = pair.find('=');
        if (eq != std::string_view::npos && pair.substr(0, eq) == name)
            return std::string(pair.substr(eq + 1));
        if (amp == std::string_view::npos)
            break;
        query = query.substr(amp + 1);
    }
    return {};
}

} // namespace

bool RemoteServer::validToken(const std::string& token, std::string* deviceName) const {
    if (token.empty())
        return false;
    std::lock_guard lock(mutex_);
    for (const auto& d : devices_)
        if (d.token == token) {
            if (deviceName)
                *deviceName = d.name;
            return true;
        }
    return false;
}

void RemoteServer::serveHttp(std::uintptr_t raw, std::string request, const std::string& peer) {
    const auto s = static_cast<socket_t>(raw);
    // Headers (and the body, up to Content-Length).
    char chunk[8192];
    std::size_t headerEnd;
    while ((headerEnd = request.find("\r\n\r\n")) == std::string::npos) {
        const int n = ::recv(s, chunk, sizeof(chunk), 0);
        if (n <= 0 || request.size() > 64 * 1024)
            return;
        request.append(chunk, static_cast<std::size_t>(n));
    }
    std::istringstream head(request.substr(0, headerEnd));
    std::string method, target, version;
    head >> method >> target >> version;
    std::map<std::string, std::string> headers;
    std::string line;
    std::getline(head, line);
    while (std::getline(head, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        std::string key = line.substr(0, colon);
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::string value = line.substr(colon + 1);
        while (!value.empty() && value.front() == ' ')
            value.erase(0, 1);
        headers[key] = value;
    }
    const std::size_t length = headers.count("content-length") ? std::stoul(headers["content-length"]) : 0;
    std::string body = request.substr(headerEnd + 4);
    while (body.size() < length && body.size() < kMaxLine) {
        const int n = ::recv(s, chunk, sizeof(chunk), 0);
        if (n <= 0)
            return;
        body.append(chunk, static_cast<std::size_t>(n));
    }
    const std::string path = target.substr(0, target.find('?'));

    if (method == "OPTIONS") {
        respond(s, 204, "");
        return;
    }
    if (path == "/api/hello") {
        respond(s, 200, std::format(R"({{"name":"{}","api":1}})", jsonEscape(computerName())));
        return;
    }
    if (path == "/api/pair" && method == "POST") {
        std::string code, name = "TV";
        try {
            const auto j = nlohmann::json::parse(body);
            code = j.value("code", "");
            name = j.value("name", name);
        } catch (const std::exception&) {
            respond(s, 400, R"({"error":"JSON invalido"})");
            return;
        }
        bool authenticated = false;
        std::string device;
        const std::string reply = handshake("PAIR " + code + " " + name, authenticated, device);
        if (authenticated)
            respond(s, 200, std::format(R"({{"token":"{}"}})", reply.substr(3)));
        else
            respond(s, 403, std::format(R"({{"error":"{}"}})", jsonEscape(reply.substr(6))));
        return;
    }

    // Everything else needs a token (header, or ?t= for <audio src>).
    std::string token = headers.count("x-eqx-token") ? headers["x-eqx-token"] : queryParam(target, "t");
    std::string device;
    if (!validToken(token, &device)) {
        respond(s, 403, R"({"error":"token invalido; pareie de novo"})");
        return;
    }
    if (path == "/api/cmd" && method == "POST") {
        while (!body.empty() && (body.back() == '\n' || body.back() == '\r'))
            body.pop_back();
        const std::string reply = isAllowedRemotely(body) ? handler_(body)
                                                          : "ERROR comando nao permitido pelo controle remoto";
        respond(s, 200, std::format(R"({{"reply":"{}"}})", jsonEscape(reply)));
        return;
    }
    if (path.rfind("/media/", 0) == 0 && media_) {
        int index = -1;
        try { index = std::stoi(path.substr(7)); } catch (...) {}
        const std::string file = index >= 0 ? media_(index) : std::string();
        const auto fsPath = media::fromUtf8(file);
        std::error_code ec;
        const auto size = file.empty() ? 0 : std::filesystem::file_size(fsPath, ec);
        if (file.empty() || ec) {
            respond(s, 404, R"({"error":"faixa nao encontrada"})");
            return;
        }
        std::uint64_t first = 0, last = size - 1;
        bool partial = false;
        if (headers.count("range")) { // bytes=a-b
            const std::string& r = headers["range"];
            const auto eq = r.find('='), dash = r.find('-');
            if (eq != std::string::npos && dash != std::string::npos) {
                try {
                    if (dash > eq + 1)
                        first = std::stoull(r.substr(eq + 1, dash - eq - 1));
                    if (dash + 1 < r.size())
                        last = std::min<std::uint64_t>(std::stoull(r.substr(dash + 1)), size - 1);
                    partial = first <= last;
                } catch (...) {}
            }
        }
        if (first > last)
            first = 0;
        std::ifstream in(fsPath, std::ios::binary);
        in.seekg(static_cast<std::streamoff>(first));
        const std::uint64_t count = last - first + 1;
        std::string headerText = std::format(
            "HTTP/1.1 {}\r\nContent-Type: {}\r\nContent-Length: {}\r\nAccept-Ranges: bytes\r\n{}"
            "Connection: close\r\n{}\r\n",
            partial ? "206 Partial Content" : "200 OK", mimeFor(fsPath), count,
            partial ? std::format("Content-Range: bytes {}-{}/{}\r\n", first, last, size) : "", kCors);
        if (!sendAll(s, headerText) || method == "HEAD")
            return;
        std::vector<char> data(64 * 1024);
        std::uint64_t left = count;
        while (left > 0 && running_.load()) {
            in.read(data.data(), static_cast<std::streamsize>(std::min<std::uint64_t>(left, data.size())));
            const auto got = in.gcount();
            if (got <= 0 || !sendAll(s, std::string_view(data.data(), static_cast<std::size_t>(got))))
                break;
            left -= static_cast<std::uint64_t>(got);
        }
        return;
    }
    (void)peer;
    respond(s, 404, R"({"error":"caminho desconhecido"})");
}

} // namespace eqx::service
