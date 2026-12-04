#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace eqx::service {

// Remote control over the local network (Android / TV app). Off by default.
//
//  TCP (default port 47800), one line per request, same commands as the local
//  IPC. A client must first identify itself:
//      HELLO EqualizerX-Remote 1        -> OK <computer name>
//      PAIR <6-digit code> <device name> -> OK <token>   (code shown on the PC
//                                                       while pairing is open)
//      AUTH <token>                      -> OK
//  Only then are other commands accepted. Commands that could harm the PC
//  (SHUTDOWN, loading plug-ins or files by path, remote settings) are refused.
//
//  HTTP on the same port, for web apps (webOS) that cannot open raw sockets:
//      POST /api/hello                   -> {"name": ...}
//      POST /api/pair  {"code","name"}   -> {"token": ...}
//      POST /api/cmd   (X-EQX-Token)     body = one command line -> {"reply": ...}
//      GET  /media/<i>?t=<token>          file <i> of the PC player queue (Range supported)
//  CORS is open; every call except hello/pair needs a paired token.
//
//  UDP (port 47801): "EQX_DISCOVER" -> "EQX_HERE <tcp port> <computer name>",
//  so the app finds PCs on the network without typing addresses.
//
// Paired devices (name + token) are kept in remote.json next to the settings.
class RemoteServer {
public:
    using Handler = std::function<std::string(std::string_view)>;
    // Index in the PC player's queue -> file path (UTF-8), for /media streaming.
    using MediaResolver = std::function<std::string(int)>;

    struct Status {
        bool enabled = false;
        bool running = false;
        bool pairing = false;
        int port = 47800;
        std::string code;                      // while pairing
        std::vector<std::string> devices;      // paired
        std::vector<std::string> connected;    // authenticated right now
        std::vector<std::string> addresses;    // this PC's IPv4 addresses
        std::string error;
    };

    RemoteServer(std::filesystem::path configFile, Handler handler, MediaResolver media = {});
    ~RemoteServer();

    bool setEnabled(bool enabled, std::string& error);
    void setPairing(bool open);    // opens for 5 minutes with a new code
    bool forget(const std::string& device); // "all" forgets every device
    [[nodiscard]] Status status() const;

    // Commands a remote client may not run.
    [[nodiscard]] static bool isAllowedRemotely(std::string_view line);

private:
    struct Device {
        std::string name;
        std::string token;
    };

    bool start(std::string& error);
    void stop();
    void acceptLoop();
    void discoveryLoop();
    void serveClient(std::uintptr_t socket, std::string peer);
    std::string handshake(std::string_view line, bool& authenticated, std::string& deviceName);
    // Same API over HTTP for web clients (LG webOS app, browsers): one request per connection.
    void serveHttp(std::uintptr_t socket, std::string request, const std::string& peer);
    bool validToken(const std::string& token, std::string* deviceName = nullptr) const;
    void load();
    void save();

    std::filesystem::path configFile_;
    Handler handler_;
    MediaResolver media_;
    mutable std::mutex mutex_;
    bool enabled_ = false;
    int port_ = 47800;
    std::vector<Device> devices_;
    std::vector<std::string> connected_;
    bool pairing_ = false;
    std::chrono::steady_clock::time_point pairingUntil_{};
    std::string code_;
    int failedAttempts_ = 0;
    std::string error_;

    std::atomic<bool> running_{false};
    std::uintptr_t listenSocket_ = ~std::uintptr_t{0};
    std::uintptr_t udpSocket_ = ~std::uintptr_t{0};
    std::thread acceptThread_, discoveryThread_;
    std::vector<std::thread> clients_;
    std::vector<std::uintptr_t> clientSockets_;
};

} // namespace eqx::service
