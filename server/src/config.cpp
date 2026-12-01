#include "config.h"

#include "log.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <set>

#include <sys/stat.h>

namespace lncomm {
namespace {

namespace fs = std::filesystem;

UserConfig parseUser(const fs::path& file, const IniSection& section,
                     const std::vector<std::string>& channels)
{
    if (section.name.size() > kMaxNameLength)
        failAt(file, section.line, "nome de usuário longo demais");

    UserConfig user;
    user.name = section.name;
    bool hasKey = false;
    bool hasType = false;
    bool hasChannels = false;
    for (const IniEntry& entry : section.entries) {
        if (entry.key == "key") {
            if (entry.value.size() < kMinAccessKeyLength) {
                failAt(file, entry.line,
                       "a chave de '" + user.name + "' precisa de pelo menos "
                           + std::to_string(kMinAccessKeyLength)
                           + " caracteres (gere uma com: lncomm-users new-key)");
            }
            user.secrets = deriveAccessSecrets(entry.value);
            hasKey = true;
        } else if (entry.key == "type") {
            if (entry.value == kTypeAdmin)
                user.admin = true;
            else if (entry.value != kTypeCommon)
                failAt(file, entry.line, "type deve ser 'administrador' ou 'comum'");
            hasType = true;
        } else if (entry.key == "channels") {
            try {
                user.channels = parseChannelList(entry.value, channels);
            } catch (const ConfigError& error) {
                failAt(file, entry.line, error.what());
            }
            hasChannels = true;
        } else {
            failAt(file, entry.line, "opção desconhecida: " + entry.key);
        }
    }

    if (!hasKey || !hasType)
        failAt(file, section.line, "o usuário '" + user.name + "' precisa de 'key' e 'type'");
    if (!user.admin && !hasChannels)
        failAt(file, section.line, "o usuário comum '" + user.name + "' precisa de 'channels'");
    if (user.admin)
        user.channels.clear();
    return user;
}

} // namespace

ServerConfig loadServerConfig(const fs::path& path)
{
    ServerConfig config;
    fs::path channelsFile = "channels.conf";
    fs::path usersFile = "users.conf";

    std::ifstream in = openForReading(path);
    for (const IniSection& section : parseIni(in, path)) {
        if (section.name != "server")
            failAt(path, section.line, "seção desconhecida: " + section.name);
        for (const IniEntry& entry : section.entries) {
            if (entry.key == "bind") {
                config.bind = entry.value;
            } else if (entry.key == "port") {
                const char* begin = entry.value.data();
                const char* end = begin + entry.value.size();
                const auto [parsed, error] = std::from_chars(begin, end, config.port);
                if (error != std::errc{} || parsed != end || config.port == 0)
                    failAt(path, entry.line, "porta inválida: " + entry.value);
            } else if (entry.key == "channels_file") {
                channelsFile = entry.value;
            } else if (entry.key == "users_file") {
                usersFile = entry.value;
            } else {
                failAt(path, entry.line, "opção desconhecida: " + entry.key);
            }
        }
    }

    // operator/ mantém o segundo caminho quando ele é absoluto.
    const fs::path base = path.parent_path();
    config.channelsFile = base / channelsFile;
    config.usersFile = base / usersFile;
    return config;
}

std::vector<std::string> loadChannels(const fs::path& file)
{
    std::vector<std::string> channels;
    std::ifstream in = openForReading(file);
    forEachLine(in, file, [&](const std::string& name, int line) {
        if (name.find(',') != std::string::npos)
            failAt(file, line, "o nome do canal não pode conter vírgula");
        if (name.size() > kMaxNameLength)
            failAt(file, line, "nome de canal longo demais");
        if (std::find(channels.begin(), channels.end(), name) != channels.end())
            failAt(file, line, "canal repetido: " + name);
        channels.push_back(name);
    });
    if (channels.empty())
        throw ConfigError(file.string() + ": nenhum canal definido");
    return channels;
}

std::vector<std::string> parseChannelList(std::string_view text,
                                          const std::vector<std::string>& known)
{
    std::vector<std::string> result;
    while (!text.empty()) {
        const auto comma = text.find(',');
        const std::string name = trim(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        if (name.empty())
            continue;
        if (std::find(known.begin(), known.end(), name) == known.end())
            throw ConfigError("canal inexistente: " + name);
        if (std::find(result.begin(), result.end(), name) == result.end())
            result.push_back(name);
    }
    return result;
}

std::vector<UserConfig> parseUsers(std::istream& in, const fs::path& file,
                                   const std::vector<std::string>& channels)
{
    std::vector<UserConfig> users;
    std::set<std::string> names;
    std::set<KeyId> keyIds;
    for (const IniSection& section : parseIni(in, file)) {
        UserConfig user = parseUser(file, section, channels);
        if (!names.insert(user.name).second)
            failAt(file, section.line, "usuário repetido: " + user.name);
        if (!keyIds.insert(user.secrets.id).second) {
            failAt(file, section.line,
                   "a chave de '" + user.name + "' já pertence a outro usuário");
        }
        users.push_back(std::move(user));
    }
    if (users.empty()) {
        throw ConfigError(file.string()
                          + ": nenhum usuário definido (cadastre um com: lncomm-users add)");
    }
    return users;
}

Config loadConfig(const fs::path& path)
{
    const ServerConfig server = loadServerConfig(path);

    struct stat info {};
    if (stat(server.usersFile.c_str(), &info) == 0 && (info.st_mode & (S_IROTH | S_IWOTH)) != 0) {
        logMessage(LOG_WARNING,
                   "%s contém chaves e está acessível a outros usuários; use chmod 0640",
                   server.usersFile.c_str());
    }

    Config config;
    config.bind = server.bind;
    config.port = server.port;
    config.channels = loadChannels(server.channelsFile);
    std::ifstream users = openForReading(server.usersFile);
    config.users = parseUsers(users, server.usersFile, config.channels);
    return config;
}

std::string generateAccessKey()
{
    constexpr char digits[] = "0123456789abcdef";
    std::array<std::uint8_t, 16> random;
    crypto::randomBytes(random);
    std::string key;
    for (const auto byte : random) {
        key += digits[byte >> 4];
        key += digits[byte & 15];
    }
    return key;
}

} // namespace lncomm
