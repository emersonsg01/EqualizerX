// Network remote control: pairing, token, blocked commands, discovery.
#include "test_helpers.hpp"

#include "remote_server.hpp"
#include "service.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
#define CLOSE_SOCKET closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_t = int;
#define CLOSE_SOCKET close
#endif

using namespace eqx;
using namespace std::chrono_literals;

namespace {

constexpr int kPort = 47950;

class Client {
public:
    Client() {
        s_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(kPort);
        inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        connected_ = ::connect(s_, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0;
    }
    ~Client() { CLOSE_SOCKET(s_); }
    bool connected() const { return connected_; }
    std::string ask(const std::string& line) {
        const std::string data = line + "\n";
        ::send(s_, data.data(), static_cast<int>(data.size()), 0);
        std::string reply;
        char c;
        while (::recv(s_, &c, 1, 0) == 1 && c != '\n')
            reply += c;
        return reply;
    }

private:
    sock_t s_;
    bool connected_ = false;
};

struct Config {
    std::filesystem::path path = std::filesystem::temp_directory_path() / (test::uniqueEndpoint() + "-remote.json");
    Config() { std::ofstream(path) << R"({"enabled": true, "port": 47950, "devices": []})"; }
    ~Config() { std::error_code ec; std::filesystem::remove(path, ec); }
};

} // namespace

TEST(Remote, PairAuthenticateAndRefuseDangerousCommands) {
    Config config;
    service::Service svc(test::uniqueEndpoint(), backends::createNullBackend());
    svc.enableRemote(config.path);
    std::string token;
    {
        Client c;
        ASSERT_TRUE(c.connected());
        EXPECT_TRUE(c.ask("HELLO EqualizerX-Remote 1").starts_with("OK "));
        EXPECT_TRUE(c.ask("STATUS").starts_with("ERROR")); // not authenticated
        EXPECT_TRUE(c.ask("PAIR 123456 Celular").starts_with("ERROR")); // pairing closed

        EXPECT_EQ(svc.handleCommand("REMOTE PAIR on"), "OK");
        const auto status = svc.handleCommand("REMOTE STATUS");
        const auto at = status.find("\"code\":\"");
        ASSERT_NE(at, std::string::npos) << status;
        const std::string code = status.substr(at + 8, 6);
        EXPECT_TRUE(c.ask("PAIR 000000x Celular").starts_with("ERROR")); // wrong
        const auto paired = c.ask("PAIR " + code + " Celular");
        ASSERT_TRUE(paired.starts_with("OK ")) << paired;
        token = paired.substr(3);
        EXPECT_TRUE(c.ask("STATUS").starts_with("RUNNING"));
        EXPECT_TRUE(c.ask("SET 0 eq.band3.gain 2").starts_with("OK"));
        EXPECT_TRUE(c.ask("SHUTDOWN").starts_with("ERROR"));
        EXPECT_TRUE(c.ask("REMOTE ENABLE off").starts_with("ERROR"));
        EXPECT_TRUE(c.ask("PLAYER ADD C:/Windows").starts_with("ERROR"));
        EXPECT_FALSE(svc.shutdownRequested());
    }
    {
        Client c; // reconnect with the token
        EXPECT_EQ(c.ask("AUTH " + token), "OK");
        EXPECT_TRUE(c.ask("GET 0 eq.band3.gain").starts_with("OK 2"));
        EXPECT_NE(svc.handleCommand("REMOTE STATUS").find("Celular"), std::string::npos);
    }
    {
        Client c;
        EXPECT_TRUE(c.ask("AUTH deadbeef").starts_with("ERROR"));
    }
    EXPECT_EQ(svc.handleCommand("REMOTE FORGET Celular"), "OK");
    Client c;
    EXPECT_TRUE(c.ask("AUTH " + token).starts_with("ERROR")); // forgotten
    EXPECT_EQ(svc.handleCommand("REMOTE ENABLE off"), "OK");
}

TEST(Remote, DisabledByDefault) {
    const auto path = std::filesystem::temp_directory_path() / (test::uniqueEndpoint() + "-none.json");
    service::RemoteServer remote(path, [](std::string_view) { return std::string("OK"); });
    EXPECT_FALSE(remote.status().enabled);
    EXPECT_FALSE(remote.status().running);
}

namespace {

// One HTTP request; returns the whole response (the server closes the connection).
std::string http(const std::string& request) {
    sock_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(kPort);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        CLOSE_SOCKET(s);
        return {};
    }
    ::send(s, request.data(), static_cast<int>(request.size()), 0);
    std::string out;
    char buf[4096];
    int n;
    while ((n = ::recv(s, buf, sizeof(buf), 0)) > 0)
        out.append(buf, static_cast<std::size_t>(n));
    CLOSE_SOCKET(s);
    return out;
}

std::string post(const std::string& path, const std::string& body, const std::string& token = "") {
    return http("POST " + path + " HTTP/1.1\r\nHost: x\r\nContent-Type: text/plain\r\n" +
                (token.empty() ? "" : "X-EQX-Token: " + token + "\r\n") +
                "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
}

} // namespace

TEST(Remote, HttpApiForWebApps) {
    Config config;
    service::Service svc(test::uniqueEndpoint(), backends::createNullBackend());
    svc.enableRemote(config.path);

    EXPECT_NE(post("/api/hello", "").find("\"name\""), std::string::npos);
    EXPECT_NE(http("OPTIONS /api/cmd HTTP/1.1\r\n\r\n").find("Access-Control-Allow-Origin: *"), std::string::npos);
    EXPECT_NE(post("/api/cmd", "STATUS").find("403"), std::string::npos); // no token

    (void)svc.handleCommand("REMOTE PAIR on");
    const auto status = svc.handleCommand("REMOTE STATUS");
    const std::string code = status.substr(status.find("\"code\":\"") + 8, 6);
    const auto paired = post("/api/pair", R"({"code":")" + code + R"(","name":"TV LG"})");
    const auto at = paired.find("\"token\":\"");
    ASSERT_NE(at, std::string::npos) << paired;
    const std::string token = paired.substr(at + 9, 32);

    EXPECT_NE(post("/api/cmd", "STATUS", token).find("RUNNING"), std::string::npos);
    EXPECT_NE(post("/api/cmd", "SHUTDOWN", token).find("nao permitido"), std::string::npos);
    EXPECT_FALSE(svc.shutdownRequested());

    // A WAV in the PC player's queue, streamed with a byte range.
    const auto wav = std::filesystem::temp_directory_path() / (test::uniqueEndpoint() + "-tv.wav");
    {
        std::ofstream out(wav, std::ios::binary);
        out.write("RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x01\x00\x80\xbb\x00\x00\x00\x77\x01\x00\x02\x00\x10\x00data\x00\x00\x00\x00", 44);
    }
    ASSERT_TRUE(svc.handleCommand("PLAYER ADD " + wav.string()).starts_with("OK")) << wav.string();
    EXPECT_NE(http("GET /media/0 HTTP/1.1\r\n\r\n").find("403"), std::string::npos); // no token
    const auto part = http("GET /media/0?t=" + token + " HTTP/1.1\r\nRange: bytes=0-3\r\n\r\n");
    EXPECT_NE(part.find("206 Partial Content"), std::string::npos) << part;
    EXPECT_NE(part.find("Content-Range: bytes 0-3/44"), std::string::npos);
    EXPECT_EQ(part.substr(part.size() - 4), "RIFF");
    EXPECT_NE(http("GET /media/9?t=" + token + " HTTP/1.1\r\n\r\n").find("404"), std::string::npos);
    (void)svc.handleCommand("REMOTE ENABLE off");
    std::filesystem::remove(wav);
}
