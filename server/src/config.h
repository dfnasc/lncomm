#pragma once

#include "ini.h"

#include "lncomm/protocol.h"

#include <cstdint>
#include <filesystem>
#include <istream>
#include <string>
#include <string_view>
#include <vector>

namespace lncomm {

// Valores da opção "type" em users.conf.
inline constexpr std::string_view kTypeAdmin = "administrador";
inline constexpr std::string_view kTypeCommon = "comum";

struct UserConfig {
    std::string name;
    AccessSecrets secrets; // derivados da chave; a chave em si não é mantida
    bool admin = false;
    std::vector<std::string> channels; // vazio para administradores
};

// Conteúdo de server.conf, com os caminhos já resolvidos.
struct ServerConfig {
    std::string bind = "0.0.0.0";
    std::uint16_t port = kDefaultPort;
    std::filesystem::path channelsFile;
    std::filesystem::path usersFile;
};

struct Config {
    std::string bind;
    std::uint16_t port = 0;
    std::vector<std::string> channels;
    std::vector<UserConfig> users;
};

// Todas as funções lançam ConfigError em caso de problema.

ServerConfig loadServerConfig(const std::filesystem::path& path);
std::vector<std::string> loadChannels(const std::filesystem::path& file);

// Separa e valida uma lista de canais ("A, B"), sem itens vazios ou repetidos.
std::vector<std::string> parseChannelList(std::string_view text,
                                          const std::vector<std::string>& known);

// "file" só é usado nas mensagens de erro.
std::vector<UserConfig> parseUsers(std::istream& in, const std::filesystem::path& file,
                                   const std::vector<std::string>& channels);

// Carrega e valida server.conf e os arquivos de canais e usuários.
Config loadConfig(const std::filesystem::path& path);

// Nova chave de acesso aleatória: 128 bits em hexadecimal.
std::string generateAccessKey();

} // namespace lncomm
