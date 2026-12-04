#include "test_helpers.hpp"

#include "eqx/common/version.hpp"
#include "eqx/ipc/local_client.hpp"
#include "service.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

using namespace std::chrono_literals;
using eqx::ipc::StartResult;
using eqx::service::Service;

namespace {

Service makeService() {
    return Service(eqx::test::uniqueEndpoint(), eqx::backends::createNullBackend());
}

bool startsWith(const std::string& text, std::string_view prefix) {
    return text.rfind(prefix, 0) == 0;
}

} // namespace

TEST(ServiceCommands, PingReturnsPong) {
    Service service = makeService();
    EXPECT_EQ(service.handleCommand("PING"), "PONG");
    EXPECT_EQ(service.handleCommand("  ping  "), "PONG");
}

TEST(ServiceCommands, VersionNamesProductAndStudio) {
    Service service = makeService();
    const std::string version = service.handleCommand("VERSION");
    EXPECT_NE(version.find("Tesseract Equalizer"), std::string::npos);
    EXPECT_NE(version.find("Tesseract Studio"), std::string::npos);
    EXPECT_NE(version.find(std::string(eqx::version::kVersion)), std::string::npos);
}

TEST(ServiceCommands, StatusReportsRunningBackendAndRoute) {
    Service service = makeService();
    const std::string status = service.handleCommand("STATUS");
    EXPECT_TRUE(startsWith(status, "RUNNING uptime_s=")) << status;
    EXPECT_NE(status.find("backend=null"), std::string::npos) << status;
    EXPECT_NE(status.find("route=idle"), std::string::npos) << status;
}

TEST(ServiceCommands, UnknownCommandIsAnError) {
    Service service = makeService();
    EXPECT_EQ(service.handleCommand("FOO bar"), "ERROR unknown command: FOO");
    EXPECT_TRUE(startsWith(service.handleCommand(""), "ERROR"));
}

TEST(ServiceCommands, ShutdownSetsFlag) {
    Service service = makeService();
    EXPECT_FALSE(service.shutdownRequested());
    EXPECT_EQ(service.handleCommand("SHUTDOWN"), "OK shutting down");
    EXPECT_TRUE(service.shutdownRequested());
}

TEST(ServiceCommands, DevicesListsEveryDevice) {
    Service service = makeService();
    const std::string devices = service.handleCommand("devices");
    EXPECT_TRUE(startsWith(devices, "OK 6")) << devices;
    EXPECT_NE(devices.find("Null Output A (padrao)"), std::string::npos) << devices;
    EXPECT_NE(devices.find("null:capture:0"), std::string::npos) << devices;
}

TEST(ServiceCommands, RouteLifecycle) {
    Service service = makeService();
    EXPECT_EQ(service.handleCommand("ROUTE STATUS"), "IDLE");
    EXPECT_TRUE(startsWith(service.handleCommand("route start tone:440 0,1"), "OK"));

    std::this_thread::sleep_for(200ms);
    const std::string status = service.handleCommand("ROUTE STATUS");
    EXPECT_TRUE(startsWith(status, "ACTIVE source=tone:440")) << status;
    EXPECT_NE(status.find("Null Output A | running"), std::string::npos) << status;
    EXPECT_NE(status.find("Null Output B | running"), std::string::npos) << status;

    EXPECT_EQ(service.handleCommand("ROUTE STOP"), "OK route stopped");
    EXPECT_EQ(service.handleCommand("ROUTE STATUS"), "IDLE");
}

TEST(ServiceCommands, RouteErrorsAreReported) {
    Service service = makeService();
    EXPECT_TRUE(startsWith(service.handleCommand("ROUTE START tone:440"), "ERROR"));
    const std::string feedback = service.handleCommand("ROUTE START loopback:0 0");
    EXPECT_TRUE(startsWith(feedback, "ERROR realimentacao")) << feedback;
}

TEST(ServiceCommands, SetGetAndParams) {
    Service service = makeService();
    EXPECT_EQ(service.handleCommand("SET default eq.band5.gain 6.5"), "OK");
    EXPECT_EQ(service.handleCommand("GET default eq.band5.gain"), "OK 6.5");
    EXPECT_EQ(service.handleCommand("SET all output.gain -3"), "OK");
    EXPECT_EQ(service.handleCommand("GET 1 output.gain"), "OK -3");

    EXPECT_TRUE(startsWith(service.handleCommand("SET default eq.band5.gain abc"), "ERROR"));
    EXPECT_TRUE(startsWith(service.handleCommand("SET default nope.x 1"), "ERROR"));

    const std::string params = service.handleCommand("PARAMS default");
    EXPECT_TRUE(startsWith(params, "OK ")) << params;
    EXPECT_NE(params.find("eq.band16.frequency"), std::string::npos);
    EXPECT_NE(params.find("loudness.mode"), std::string::npos);
    EXPECT_NE(params.find("surround.enabled = 0"), std::string::npos);
}

TEST(ServiceCommands, JsonVariantsForTheDesktopUi) {
    Service service = makeService();

    const std::string devices = service.handleCommand("DEVICES JSON");
    EXPECT_TRUE(startsWith(devices, "OK {\"devices\":[{\"index\":0,\"direction\":\"render\","
                                    "\"name\":\"Null Output A\",\"default\":true"))
        << devices;

    EXPECT_EQ(service.handleCommand("ROUTE STATUS JSON").rfind("OK {\"active\":false", 0), 0u);
    ASSERT_TRUE(startsWith(service.handleCommand("ROUTE START tone:440 0"), "OK"));
    std::this_thread::sleep_for(100ms);
    const std::string route = service.handleCommand("ROUTE STATUS JSON");
    EXPECT_TRUE(startsWith(route, "OK {\"active\":true,\"masterGainDb\":0.0,\"masterMute\":false,"
                                  "\"source\":\"tone:440\""))
        << route;
    EXPECT_NE(route.find("\"channelGainDb\":[0.0,0.0]"), std::string::npos) << route;
    EXPECT_NE(route.find("\"name\":\"Null Output A\",\"running\":true"), std::string::npos) << route;

    const std::string params = service.handleCommand("PARAMS 0 JSON");
    EXPECT_TRUE(startsWith(params, "OK {\"params\":[{\"path\":\"eq.enabled\",\"value\":1"))
        << params;
    EXPECT_NE(params.find("{\"path\":\"eq.band1.gain\",\"value\":0,\"min\":-24,\"max\":24,"
                          "\"unit\":\"dB\"}"),
              std::string::npos)
        << params;
}

TEST(ServiceEndToEnd, ClientControlsServiceOverIpc) {
    Service service = makeService();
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
