#include "config.h"
#include "log.h"
#include "server.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include <getopt.h>
#include <unistd.h>

namespace {

// LNCOMM_CONFIG_DIR vem do CMake, que instala os arquivos no mesmo diretório.
constexpr const char* kDefaultConfig = LNCOMM_CONFIG_DIR "/server.conf";

void printUsage(const char* program)
{
    std::printf("Uso: %s [opções]\n\n"
                "  -c, --config ARQUIVO   arquivo de configuração (padrão: %s)\n"
                "  -d, --daemon           executa em segundo plano e registra no syslog\n"
                "                         (não use com systemd)\n"
                "  -p, --pidfile ARQUIVO  grava o PID no arquivo\n"
                "  -t, --check            valida a configuração e sai\n"
                "  -g, --gen-key          gera uma chave de acesso e sai\n"
                "  -h, --help             mostra esta ajuda\n\n"
                "Sinais: SIGHUP recarrega canais e usuários; SIGTERM/SIGINT encerram.\n",
                program, kDefaultConfig);
}

void blockSignals()
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGHUP);
    sigprocmask(SIG_BLOCK, &signals, nullptr);
}

} // namespace

int main(int argc, char** argv)
{
    const option options[] = {
        {"config", required_argument, nullptr, 'c'},
        {"daemon", no_argument, nullptr, 'd'},
        {"pidfile", required_argument, nullptr, 'p'},
        {"check", no_argument, nullptr, 't'},
        {"gen-key", no_argument, nullptr, 'g'},
        {"help", no_argument, nullptr, 'h'},
        {nullptr, 0, nullptr, 0},
    };

    std::filesystem::path configPath = kDefaultConfig;
    std::filesystem::path pidPath;
    bool daemonize = false;
    bool checkOnly = false;
    for (int opt; (opt = getopt_long(argc, argv, "c:dp:tgh", options, nullptr)) != -1;) {
        switch (opt) {
        case 'c':
            configPath = optarg;
            break;
        case 'd':
            daemonize = true;
            break;
        case 'p':
            pidPath = optarg;
            break;
        case 't':
            checkOnly = true;
            break;
        case 'g':
            std::printf("%s\n", lncomm::generateAccessKey().c_str());
            return 0;
        case 'h':
            printUsage(argv[0]);
            return 0;
        default:
            printUsage(argv[0]);
            return 2;
        }
    }
    if (optind < argc) {
        printUsage(argv[0]);
        return 2;
    }

    try {
        // daemon() muda o diretório atual para "/", por isso os caminhos
        // precisam ser absolutos.
        configPath = std::filesystem::absolute(configPath);
        if (!pidPath.empty())
            pidPath = std::filesystem::absolute(pidPath);

        const lncomm::Config config = lncomm::loadConfig(configPath);
        if (checkOnly) {
            std::printf("Configuração válida: %zu canais, %zu usuários.\n",
                        config.channels.size(), config.users.size());
            return 0;
        }

        blockSignals();
        // Abre a porta antes do fork para que erros apareçam no terminal.
        lncomm::Server server(configPath, config);

        if (daemonize) {
            if (daemon(0, 0) != 0) {
                lncomm::logMessage(LOG_ERR, "daemon: %s", std::strerror(errno));
                return 1;
            }
            lncomm::logToSyslog();
        }
        if (!pidPath.empty()) {
            std::ofstream pidFile(pidPath, std::ios::trunc);
            pidFile << getpid() << '\n';
            if (!pidFile.flush()) {
                lncomm::logMessage(LOG_ERR, "não foi possível gravar %s", pidPath.c_str());
                return 1;
            }
        }

        server.run();

        if (!pidPath.empty()) {
            std::error_code ignored;
            std::filesystem::remove(pidPath, ignored);
        }
    } catch (const std::exception& error) {
        lncomm::logMessage(LOG_ERR, "%s", error.what());
        return 1;
    }
    return 0;
}
