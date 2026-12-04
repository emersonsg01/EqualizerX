// TesseractEqualizerService - background process that owns audio processing.
// Phase 01: exposes the IPC control endpoint only.

#include "service.hpp"

#include "eqx/common/log.hpp"
#include "eqx/common/version.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <cstdio>
#include <string>
#include <string_view>
#include <thread>

namespace {

std::atomic<bool> g_stopRequested{false};

extern "C" void onSignal(int) { g_stopRequested.store(true); }

void printUsage() {
    std::printf("Uso: TesseractEqualizerService [opcoes]\n"
                "  --endpoint <nome>   Nome do endpoint IPC (padrao: %s)\n"
                "  --log-file <arq>    Grava o log tambem neste arquivo\n"
                "  --null-audio        Usa dispositivos virtuais de teste (sem audio real)\n"
                "  --settings <arq>    Arquivo de configuracoes (padrao: pasta do usuario)\n"
                "  --no-settings       Nao carrega nem salva configuracoes\n"
                "  --no-restore        Nao retoma a ultima rota ao iniciar\n"
                "  --verbose           Log detalhado (debug)\n"
                "  --version           Mostra a versao\n"
                "  --help              Mostra esta ajuda\n",
                std::string(eqx::ipc::kServiceEndpoint).c_str());
}

} // namespace

int main(int argc, char** argv) {
    using namespace eqx;

    std::string endpoint(ipc::kServiceEndpoint);
    bool nullAudio = false;
    bool useSettings = true;
    bool restoreRoute = true;
    std::filesystem::path settingsPath = audio::defaultSettingsPath();

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        }
        if (arg == "--version") {
            std::printf("%s Service %s\n%s\n%s\n", std::string(version::kProductName).c_str(),
                        std::string(version::kVersion).c_str(), std::string(version::kAuthor).c_str(),
                        std::string(version::kAuthorUrl).c_str());
            return 0;
        }
        if (arg == "--verbose") {
            log::setLevel(log::Level::Debug);
        } else if (arg == "--null-audio") {
            nullAudio = true;
        } else if (arg == "--settings" && i + 1 < argc) {
            settingsPath = argv[++i];
        } else if (arg == "--no-settings") {
            useSettings = false;
        } else if (arg == "--no-restore") {
            restoreRoute = false;
        } else if (arg == "--endpoint" && i + 1 < argc) {
            endpoint = argv[++i];
        } else if (arg == "--log-file" && i + 1 < argc) {
            // The file may be briefly locked (antivirus, an exiting instance): retry.
            const char* path = argv[++i];
            bool opened = false;
            for (int attempt = 0; attempt < 10 && !opened; ++attempt) {
                opened = log::setFile(path);
                if (!opened)
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            if (!opened)
                log::warn("Nao foi possivel abrir o arquivo de log {}", path);
        } else {
            log::error("Argumento desconhecido: {}", arg);
            printUsage();
            return 64;
        }
    }

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#ifdef SIGBREAK
    std::signal(SIGBREAK, onSignal);
#endif

    service::Service svc(endpoint, nullAudio ? backends::createNullBackend() : nullptr);
    switch (svc.start()) {
    case ipc::StartResult::Ok:
        break;
    case ipc::StartResult::AlreadyRunning:
        log::warn("Ja existe um Tesseract Equalizer Service em execucao no endpoint {}", endpoint);
        return 2;
    case ipc::StartResult::Error:
        log::error("Falha ao iniciar o endpoint IPC {}", endpoint);
        return 1;
    }

    log::info("{} Service {} iniciado ({}) - endpoint {}, audio {}", version::kProductName,
              version::kVersion, version::kCompanyName, endpoint, svc.engine().backendName());

    // Test devices (--null-audio) never touch the user's real settings.
    if (useSettings && !nullAudio) {
        std::string error;
        svc.engine().enablePersistence(settingsPath, error);
        svc.enableRemote(std::filesystem::path(settingsPath).parent_path() / "remote.json");
        if (restoreRoute)
            svc.engine().restoreSavedRoute(error);
    }

    while (!g_stopRequested.load() && !svc.shutdownRequested())
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    log::info("Encerrando o servico...");
    svc.stop();
    log::info("Servico encerrado");
    return 0;
}
