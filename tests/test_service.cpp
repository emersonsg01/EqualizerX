#include "test_helpers.hpp"

#include "eqx/common/version.hpp"
#include "eqx/ipc/local_client.hpp"
#include "service.hpp"

#include <gtest/gtest.h>

using eqx::ipc::StartResult;
using eqx::service::Service;

TEST(ServiceCommands, PingReturnsPong) {
    Service service(eqx::test::uniqueEndpoint());
    EXPECT_EQ(service.handleCommand("PING"), "PONG");
    EXPECT_EQ(service.handleCommand("  ping  "), "PONG");
}

TEST(ServiceCommands, VersionNamesProductAndStudio) {
    Service service(eqx::test::uniqueEndpoint());
    const std::string version = service.handleCommand("VERSION");
    EXPECT_NE(version.find("EqualizerX"), std::string::npos);
    EXPECT_NE(version.find("Tesseract Studio"), std::string::npos);
    EXPECT_NE(version.find(std::string(eqx::version::kVersion)), std::string::npos);
}

TEST(ServiceCommands, StatusReportsRunning) {
    Service service(eqx::test::uniqueEndpoint());
    EXPECT_EQ(service.handleCommand("STATUS").rfind("RUNNING uptime_s=", 0), 0u);
}

TEST(ServiceCommands, UnknownCommandIsAnError) {
    Service service(eqx::test::uniqueEndpoint());
    EXPECT_EQ(service.handleCommand("FOO bar"), "ERROR unknown command: FOO");
}

TEST(ServiceCommands, ShutdownSetsFlag) {
    Service service(eqx::test::uniqueEndpoint());
    EXPECT_FALSE(service.shutdownRequested());
    EXPECT_EQ(service.handleCommand("SHUTDOWN"), "OK shutting down");
    EXPECT_TRUE(service.shutdownRequested());
}

TEST(ServiceEndToEnd, ClientControlsServiceOverIpc) {
    Service service(eqx::test::uniqueEndpoint());
    ASSERT_EQ(service.start(), StartResult::Ok);

    eqx::ipc::LocalClient client;
    ASSERT_TRUE(client.connect(service.endpointName()));
    EXPECT_EQ(client.request("PING"), "PONG");

    const auto status = client.request("STATUS");
    ASSERT_TRUE(status.has_value());
    EXPECT_NE(status->find("clients=1"), std::string::npos);

    EXPECT_EQ(client.request("SHUTDOWN"), "OK shutting down");
    EXPECT_TRUE(service.shutdownRequested());
    service.stop();
}
