// eqxctl - command-line control client for EqualizerXService.
//   eqxctl ping | version | status | shutdown | help
//   eqxctl --endpoint <name> <command>

#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/local_client.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    std::string endpoint(eqx::ipc::kServiceEndpoint);
    std::string command;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--endpoint" && i + 1 < argc) {
            endpoint = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::printf("Uso: eqxctl [--endpoint <nome>] <ping|version|status|shutdown|help>\n");
            return 0;
        } else {
            if (!command.empty())
                command += ' ';
            command += arg;
        }
    }
    if (command.empty())
        command = "STATUS";

    eqx::ipc::LocalClient client;
    if (!client.connect(endpoint, std::chrono::milliseconds(1500))) {
        std::fprintf(stderr, "EqualizerX Service nao esta em execucao (endpoint %s)\n",
                     endpoint.c_str());
        return 3;
    }

    const auto response = client.request(command);
    if (!response) {
        std::fprintf(stderr, "Sem resposta do servico\n");
        return 4;
    }

    std::printf("%s\n", response->c_str());
    return response->rfind("ERROR", 0) == 0 ? 1 : 0;
}
