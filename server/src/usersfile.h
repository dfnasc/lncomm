#pragma once

#include "ini.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lncomm {

// Trava exclusiva contra execuções simultâneas da ferramenta. É aplicada ao
// diretório, pois o arquivo em si é substituído a cada gravação.
class DirectoryLock {
public:
    explicit DirectoryLock(const std::filesystem::path& directory);
    ~DirectoryLock();
    DirectoryLock(const DirectoryLock&) = delete;
    DirectoryLock& operator=(const DirectoryLock&) = delete;

private:
    int fd_;
};

// Editor de users.conf. Altera só as linhas necessárias, mantendo comentários
// e formatação. Todas as funções lançam ConfigError em caso de problema.
class UsersFile {
public:
    // Um arquivo inexistente é tratado como vazio e criado em save().
    explicit UsersFile(std::filesystem::path path);

    const std::filesystem::path& path() const { return path_; }
    std::string contents() const;

    std::vector<IniSection> users() const;
    std::optional<IniSection> find(std::string_view name) const;
    IniSection get(std::string_view name) const; // erro se não existir

    void add(const std::string& name, const std::string& key, bool admin,
             const std::vector<std::string>& channels);
    void setKey(const std::string& name, const std::string& key);
    void setAccess(const std::string& name, bool admin, const std::vector<std::string>& channels);
    void remove(const std::string& name);

    // Gravação atômica: o arquivo nunca fica incompleto, nem se faltar energia
    // ou espaço em disco. Preserva dono, grupo e permissões.
    void save() const;

private:
    void setOption(const std::string& name, const std::string& key, const std::string& value);
    void removeOption(const std::string& name, const std::string& key);

    std::filesystem::path path_;
    std::vector<std::string> lines_;
};

} // namespace lncomm
