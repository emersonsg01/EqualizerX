#include "test_helpers.hpp"

#include "eqx/ipc/local_client.hpp"
#include "eqx/ipc/local_server.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using eqx::ipc::LocalClient;
using eqx::ipc::LocalServer;
using eqx::ipc::StartResult;

namespace {

std::string echo(std::string_view request) { return "ECHO " + std::string(request); }

} // namespace

TEST(LocalIpc, ClientReceivesResponse) {
    LocalServer server(eqx::test::uniqueEndpoint(), echo);
    ASSERT_EQ(server.start(), StartResult::Ok);

    LocalClient client;
    ASSERT_TRUE(client.connect(server.name()));
    EXPECT_EQ(client.request("hello"), "ECHO hello");
    EXPECT_EQ(client.request("again"), "ECHO again");
}

TEST(LocalIpc, ConnectFailsQuicklyWhenNoServer) {
    LocalClient client;
    const auto begin = std::chrono::steady_clock::now();
    EXPECT_FALSE(client.connect(eqx::test::uniqueEndpoint(), 200ms));
    EXPECT_LT(std::chrono::steady_clock::now() - begin, 2s);
    EXPECT_FALSE(client.isConnected());
}

TEST(LocalIpc, SecondServerOnSameEndpointReportsAlreadyRunning) {
    const std::string endpoint = eqx::test::uniqueEndpoint();
    LocalServer first(endpoint, echo);
    ASSERT_EQ(first.start(), StartResult::Ok);

    LocalServer second(endpoint, echo);
    EXPECT_EQ(second.start(), StartResult::AlreadyRunning);
}

TEST(LocalIpc, ServesManyClientsConcurrently) {
    LocalServer server(eqx::test::uniqueEndpoint(), echo);
    ASSERT_EQ(server.start(), StartResult::Ok);

    constexpr int kClients = 8;
    constexpr int kRequests = 25;
    std::vector<std::thread> threads;
    std::atomic<int> successes{0};

    for (int c = 0; c < kClients; ++c) {
        threads.emplace_back([&, c] {
            LocalClient client;
            if (!client.connect(server.name(), 2000ms))
                return;
            for (int r = 0; r < kRequests; ++r) {
                const std::string message = std::to_string(c) + ":" + std::to_string(r);
                if (client.request(message) == "ECHO " + message)
                    successes.fetch_add(1);
            }
        });
    }
    for (auto& t : threads)
        t.join();

    EXPECT_EQ(successes.load(), kClients * kRequests);
}

TEST(LocalIpc, StopWithConnectedClientDoesNotHang) {
    LocalServer server(eqx::test::uniqueEndpoint(), echo);
    ASSERT_EQ(server.start(), StartResult::Ok);

    LocalClient client;
    ASSERT_TRUE(client.connect(server.name()));
    ASSERT_TRUE(client.request("ping").has_value());

    const auto begin = std::chrono::steady_clock::now();
    server.stop();
    EXPECT_LT(std::chrono::steady_clock::now() - begin, 3s);
    EXPECT_FALSE(server.isRunning());
    EXPECT_FALSE(client.request("after stop", 500ms).has_value());
}

TEST(LocalIpc, CanRestartOnSameEndpoint) {
    const std::string endpoint = eqx::test::uniqueEndpoint();
    {
        LocalServer server(endpoint, echo);
        ASSERT_EQ(server.start(), StartResult::Ok);
    }
    LocalServer server(endpoint, echo);
    ASSERT_EQ(server.start(), StartResult::Ok);

    LocalClient client;
    ASSERT_TRUE(client.connect(endpoint));
    EXPECT_EQ(client.request("x"), "ECHO x");
}

TEST(LocalIpc, HandlerExceptionBecomesErrorResponse) {
    LocalServer server(eqx::test::uniqueEndpoint(),
                       [](std::string_view) -> std::string { throw std::runtime_error("boom"); });
    ASSERT_EQ(server.start(), StartResult::Ok);

    LocalClient client;
    ASSERT_TRUE(client.connect(server.name()));
    EXPECT_EQ(client.request("anything"), "ERROR boom");
}

TEST(LocalIpc, TracksClientCount) {
    LocalServer server(eqx::test::uniqueEndpoint(), echo);
    ASSERT_EQ(server.start(), StartResult::Ok);
    EXPECT_EQ(server.clientCount(), 0u);

    {
        LocalClient client;
        ASSERT_TRUE(client.connect(server.name()));
        ASSERT_TRUE(client.request("hi").has_value());
        EXPECT_EQ(server.clientCount(), 1u);
    }

    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (server.clientCount() != 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(10ms);
    EXPECT_EQ(server.clientCount(), 0u);
}
