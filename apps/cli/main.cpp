// eqxctl - command-line control client for TesseractEqualizerService.
//   eqxctl ping | version | status | shutdown | help
//   eqxctl --endpoint <name> <command>

#include "service_launcher.hpp"

#include "eqx/common/version.hpp"
#include "eqx/ipc/endpoint.hpp"
#include "eqx/ipc/local_client.hpp"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    std::string endpoint(eqx::ipc::kServiceEndpoint);
    std::string command;
    bool autoStart = true;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--endpoint" && i + 1 < argc) {
            endpoint = argv[++i];
        } else if (arg == "--no-start") {
            autoStart = false;
        } else if (arg == "--version") {
            std::printf("eqxctl (%s) %s\n%s\n%s\n", std::string(eqx::version::kProductName).c_str(),
                        std::string(eqx::version::kVersion).c_str(), std::string(eqx::version::kAuthor).c_str(),
                        std::string(eqx::version::kAuthorUrl).c_str());
            return 0;
        } else if (arg == "--help" || arg == "-h") {
            std::printf(
                "Uso: eqxctl [--endpoint <nome>] [--no-start] <comando>\n"
                "  O servico e iniciado automaticamente se nao estiver rodando (--no-start evita).\n"
                "  ping | version | status | help | shutdown\n"
                "  devices\n"
                "  route start <fonte> <saida[,saida...]>   fonte: tone:<hz> | capture:<disp> | "
                "loopback:<disp>\n"
                "  route stop | route status\n"
                "  set <disp|all> <efeito.parametro> <valor>\n"
                "  get <disp> <efeito.parametro>\n"
                "  params [disp]\n"
                "  <disp> = indice de 'devices', 'default', id ou parte do nome\n"
                "  --version          versao e autoria\n\n"
                "%s - %s\n%s\n", std::string(eqx::version::kProductName).c_str(),
                std::string(eqx::version::kAuthor).c_str(), std::string(eqx::version::kAuthorUrl).c_str());
            return 0;
        } else {
            if (!command.empty())
                command += ' ';
            command += arg;
        }
    }
    if (command.empty())
        command = "STATUS";

    std::string verb = command.substr(0, command.find(' '));
    for (char& c : verb)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    eqx::ipc::LocalClient client;
    if (!client.connect(endpoint, std::chrono::milliseconds(300))) {
        // Nothing to stop / query when the service is not running.
        if (!autoStart || verb == "SHUTDOWN" || verb == "PING") {
            std::fprintf(stderr, "Tesseract Equalizer Service nao esta em execucao (endpoint %s)\n",
                         endpoint.c_str());
            return 3;
        }

        std::fprintf(stderr, "Iniciando Tesseract Equalizer Service em segundo plano...\n");
        std::string error;
        if (!eqx::cli::launchService(endpoint, error)) {
            std::fprintf(stderr, "Nao foi possivel iniciar o servico: %s\n", error.c_str());
            return 3;
        }
        if (!client.connect(endpoint, std::chrono::milliseconds(5000))) {
            std::fprintf(stderr, "O servico nao respondeu. Veja o log em %s\n",
                         eqx::cli::serviceLogPath().string().c_str());
            return 3;
        }
    }

    const auto response = client.request(command);
    if (!response) {
        std::fprintf(stderr, "Sem resposta do servico\n");
        return 4;
    }

    // Multi-entry responses separate items with " || ": print one per line.
    std::string text = *response;
    for (std::size_t pos = 0; (pos = text.find(" || ", pos)) != std::string::npos;)
        text.replace(pos, 4, "\n  ");
    std::printf("%s\n", text.c_str());
    return response->rfind("ERROR", 0) == 0 ? 1 : 0;
}
