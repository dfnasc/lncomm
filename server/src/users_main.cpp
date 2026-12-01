// lncomm-users: gerencia os usuários do servidor lncomm.

#include "config.h"
#include "usersfile.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <getopt.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace lncomm;

namespace {

constexpr const char* kDefaultConfig = LNCOMM_CONFIG_DIR "/server.conf";

// Erro no uso da linha de comando (código de saída 2).
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Options {
    std::filesystem::path config = kDefaultConfig;
    bool admin = false;
    std::optional<std::string> channels;
    bool reload = false;
};

void printUsage()
{
    std::printf(
        "Uso: lncomm-users COMANDO [NOME] [opções]\n\n"
        "Comandos:\n"
        "  list                        lista os usuários, sem mostrar as chaves\n"
        "  show NOME                   mostra os dados do usuário, inclusive a chave\n"
        "  add NOME --admin            cadastra um administrador e gera a chave dele\n"
        "  add NOME --channels LISTA   cadastra um usuário comum e gera a chave dele\n"
        "  modify NOME --admin         transforma o usuário em administrador\n"
        "  modify NOME --channels LISTA\n"
        "                              transforma em usuário comum, com acesso somente\n"
        "                              aos canais da lista (substitui a lista atual)\n"
        "  new-key NOME                troca a chave; a anterior deixa de valer\n"
        "  remove NOME                 remove o usuário\n\n"
        "Opções:\n"
        "  -a, --admin                 administrador: acessa todos os canais\n"
        "  -C, --channels LISTA        canais separados por vírgula\n"
        "  -r, --reload                aplica a alteração no servidor em execução\n"
        "  -c, --config ARQUIVO        configuração do servidor, que indica onde está o\n"
        "                              arquivo de usuários (padrão:\n"
        "                              %s)\n"
        "  -h, --help                  mostra esta ajuda\n\n"
        "Use aspas em nomes com espaços:\n"
        "  sudo lncomm-users add \"Operador 1\" --channels \"Geral, Operações\" --reload\n",
        kDefaultConfig);
}

// Mesmas regras usadas na leitura do arquivo, mais as que evitam que o nome
// altere a estrutura dele.
std::string validName(const std::string& raw)
{
    const std::string name = trim(raw);
    if (name.empty())
        throw UsageError("o nome do usuário está vazio");
    if (name.size() > kMaxNameLength) {
        throw UsageError("o nome do usuário passa de " + std::to_string(kMaxNameLength)
                         + " bytes (letras acentuadas ocupam 2)");
    }
    const bool invalid = std::any_of(name.begin(), name.end(), [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return c == '[' || c == ']' || byte < 0x20 || byte == 0x7f;
    });
    if (invalid)
        throw UsageError("o nome não pode conter colchetes nem caracteres de controle");
    return name;
}

std::string optionValue(const IniSection& user, std::string_view key)
{
    for (const IniEntry& entry : user.entries) {
        if (entry.key == key)
            return entry.value;
    }
    return {};
}

std::string describeChannels(const IniSection& user)
{
    if (optionValue(user, "type") == kTypeAdmin)
        return "(todos)";
    const std::string channels = optionValue(user, "channels");
    return channels.empty() ? "(nenhum)" : channels;
}

// Completa com espaços contando caracteres UTF-8, e não bytes.
std::string padded(const std::string& text, std::size_t width)
{
    const auto length = std::size_t(std::count_if(
        text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; }));
    return text + std::string(width > length ? width - length : 0, ' ');
}

// Motivo pelo qual o servidor recusaria o arquivo, se houver.
std::optional<std::string> validationError(const UsersFile& file,
                                           const std::vector<std::string>& channels)
{
    try {
        std::istringstream in(file.contents());
        parseUsers(in, file.path(), channels);
        return std::nullopt;
    } catch (const ConfigError& error) {
        return error.what();
    }
}

bool reloadServer()
{
    std::fflush(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        // Recarrega (SIGHUP) se o serviço estiver ativo; senão, não faz nada.
        execlp("systemctl", "systemctl", "try-reload-or-restart", "lncomm-server.service",
               static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    return pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status)
        && WEXITSTATUS(status) == 0;
}

int listUsers(const UsersFile& file)
{
    const auto users = file.users();
    if (users.empty()) {
        std::printf("Nenhum usuário cadastrado.\n");
        return 0;
    }
    std::size_t width = 4;
    for (const IniSection& user : users)
        width = std::max(width, user.name.size());

    std::printf("%s  %s  %s\n", padded("NOME", width).c_str(), padded("TIPO", 13).c_str(),
                "CANAIS");
    for (const IniSection& user : users) {
        const bool validKey = optionValue(user, "key").size() >= kMinAccessKeyLength;
        std::printf("%s  %s  %s%s\n", padded(user.name, width).c_str(),
                    padded(optionValue(user, "type"), 13).c_str(), describeChannels(user).c_str(),
                    validKey ? "" : "  [chave inválida: use new-key]");
    }
    return 0;
}

int showUser(const UsersFile& file, const std::string& name)
{
    const IniSection user = file.get(name);
    std::printf("Nome:   %s\nTipo:   %s\nCanais: %s\nChave:  %s\n", user.name.c_str(),
                optionValue(user, "type").c_str(), describeChannels(user).c_str(),
                optionValue(user, "key").c_str());
    return 0;
}

int changeUser(const std::string& command, const std::string& name, const Options& options,
               const ServerConfig& server)
{
    const std::vector<std::string> known = loadChannels(server.channelsFile);

    std::vector<std::string> channels;
    if (options.channels) {
        try {
            channels = parseChannelList(*options.channels, known);
        } catch (const ConfigError& error) {
            std::string available;
            for (const std::string& channel : known)
                available += "\n  " + channel;
            throw ConfigError(std::string(error.what()) + "\nCanais disponíveis:" + available);
        }
        if (channels.empty())
            throw UsageError("informe pelo menos um canal em --channels");
    }

    // A trava vem antes da leitura, para não perder alterações simultâneas.
    const DirectoryLock lock(server.usersFile.parent_path());
    UsersFile file(server.usersFile);
    const auto errorBefore = validationError(file, known);

    std::string message;
    std::string newKey;
    if (command == "add") {
        newKey = generateAccessKey();
        file.add(name, newKey, options.admin, channels);
        message = "Usuário cadastrado: " + name;
    } else if (command == "modify") {
        file.setAccess(name, options.admin, channels);
        message = "Usuário alterado: " + name;
    } else if (command == "new-key") {
        newKey = generateAccessKey();
        file.setKey(name, newKey);
        message = "Chave trocada: " + name;
    } else {
        file.remove(name);
        // O servidor recusa um arquivo sem usuários e manteria o acesso de
        // quem foi removido.
        if (!errorBefore && file.users().empty()) {
            throw ConfigError("não é possível remover o único usuário, pois o servidor exige "
                              "pelo menos um; cadastre outro antes");
        }
        message = "Usuário removido: " + name;
    }

    // Nunca estraga um arquivo válido. Se ele já tinha problemas, permite
    // corrigi-los aos poucos (por exemplo, trocando chaves de exemplo).
    const auto errorAfter = validationError(file, known);
    if (errorAfter && !errorBefore)
        throw ConfigError("alteração cancelada, pois deixaria o arquivo inválido: " + *errorAfter);
    file.save();

    std::printf("%s\n", message.c_str());
    if (!newKey.empty())
        std::printf("Chave de acesso: %s\n", newKey.c_str());
    std::fflush(stdout);

    if (errorAfter) {
        std::fprintf(stderr,
                     "\nAviso: a alteração foi gravada, mas ainda não pode ser aplicada. O "
                     "servidor recusa o arquivo\naté que este problema seja corrigido:\n  %s\n",
                     errorAfter->c_str());
        return options.reload ? 1 : 0;
    }
    if (!options.reload) {
        std::fprintf(stderr,
                     "\nPara aplicar no servidor em execução: sudo systemctl reload "
                     "lncomm-server\n");
        return 0;
    }
    if (!reloadServer()) {
        std::fprintf(stderr,
                     "\nErro: a alteração foi gravada, mas não foi possível recarregar o "
                     "serviço lncomm-server.\n");
        return 1;
    }
    std::printf("Configuração aplicada (se o serviço estiver em execução).\n");
    return 0;
}

int run(int argc, char** argv)
{
    const option longOptions[] = {
        {"admin", no_argument, nullptr, 'a'},
        {"channels", required_argument, nullptr, 'C'},
        {"reload", no_argument, nullptr, 'r'},
        {"config", required_argument, nullptr, 'c'},
        {"help", no_argument, nullptr, 'h'},
        {nullptr, 0, nullptr, 0},
    };

    Options options;
    for (int opt; (opt = getopt_long(argc, argv, "aC:rc:h", longOptions, nullptr)) != -1;) {
        switch (opt) {
        case 'a':
            options.admin = true;
            break;
        case 'C':
            options.channels = optarg;
            break;
        case 'r':
            options.reload = true;
            break;
        case 'c':
            options.config = optarg;
            break;
        case 'h':
            printUsage();
            return 0;
        default: // getopt já mostrou o erro
            throw UsageError("opção inválida");
        }
    }

    const std::vector<std::string> arguments(argv + optind, argv + argc);
    if (arguments.empty())
        throw UsageError("informe um comando");
    const std::string& command = arguments[0];

    const bool setsAccess = command == "add" || command == "modify";
    const bool changes = setsAccess || command == "new-key" || command == "remove";
    if (!changes && command != "list" && command != "show")
        throw UsageError("comando desconhecido: " + command);

    const std::size_t expected = command == "list" ? 1 : 2;
    if (arguments.size() < expected)
        throw UsageError("informe o nome do usuário");
    if (arguments.size() > expected) {
        throw UsageError("argumento inesperado: " + arguments[expected]
                         + " (use aspas em nomes e listas com espaços)");
    }
    if (setsAccess && options.admin == options.channels.has_value())
        throw UsageError("informe --admin ou --channels (apenas um dos dois)");
    if (!setsAccess && (options.admin || options.channels))
        throw UsageError("--admin e --channels só valem para add e modify");
    if (!changes && options.reload)
        throw UsageError("--reload só vale para comandos que alteram usuários");

    const ServerConfig server = loadServerConfig(std::filesystem::absolute(options.config));
    if (command == "list")
        return listUsers(UsersFile(server.usersFile));

    // Só nomes novos são validados: um nome fora das regras, mas já presente
    // no arquivo, ainda pode ser consultado ou removido.
    const std::string name = command == "add" ? validName(arguments[1]) : trim(arguments[1]);
    if (command == "show")
        return showUser(UsersFile(server.usersFile), name);
    return changeUser(command, name, options, server);
}

} // namespace

int main(int argc, char** argv)
{
    try {
        return run(argc, argv);
    } catch (const UsageError& error) {
        std::fprintf(stderr, "Erro: %s\nVeja a ajuda com: lncomm-users --help\n", error.what());
        return 2;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Erro: %s\n", error.what());
        if (geteuid() != 0 && std::strstr(error.what(), std::strerror(EACCES)) != nullptr)
            std::fprintf(stderr, "Execute o comando com sudo.\n");
        return 1;
    }
}
