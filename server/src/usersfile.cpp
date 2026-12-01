#include "usersfile.h"

#include "config.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lncomm {
namespace {

namespace fs = std::filesystem;

[[noreturn]] void failErrno(const std::string& action, const fs::path& path)
{
    const int error = errno;
    throw ConfigError("não foi possível " + action + " " + path.string() + ": "
                      + std::strerror(error));
}

std::string join(const std::vector<std::string>& items)
{
    std::string text;
    for (const std::string& item : items)
        text += (text.empty() ? "" : ", ") + item;
    return text;
}

std::string optionLine(std::string_view key, std::string_view value)
{
    return std::string(key) + " = " + std::string(value);
}

// Arquivo temporário no mesmo diretório do destino, apagado se não for usado.
class TemporaryFile {
public:
    explicit TemporaryFile(const fs::path& target)
        : path_(target.string() + ".XXXXXX")
    {
        fd_ = mkostemp(path_.data(), O_CLOEXEC); // criado com permissão 0600
        if (fd_ < 0)
            failErrno("criar um arquivo temporário para", target);
    }

    ~TemporaryFile()
    {
        if (fd_ >= 0)
            close(fd_);
        if (!path_.empty())
            unlink(path_.c_str());
    }

    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    int fd() const { return fd_; }

    void write(std::string_view data)
    {
        while (!data.empty()) {
            const ssize_t count = ::write(fd_, data.data(), data.size());
            if (count >= 0)
                data.remove_prefix(std::size_t(count));
            else if (errno != EINTR)
                failErrno("gravar", path_);
        }
    }

    void replace(const fs::path& target)
    {
        if (fsync(fd_) != 0)
            failErrno("gravar", path_);
        if (rename(path_.c_str(), target.c_str()) != 0)
            failErrno("substituir", target);
        path_.clear();
    }

private:
    std::string path_;
    int fd_ = -1;
};

} // namespace

DirectoryLock::DirectoryLock(const fs::path& directory)
    : fd_(open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC))
{
    if (fd_ < 0)
        failErrno("abrir", directory);
    while (flock(fd_, LOCK_EX) != 0) {
        if (errno != EINTR) {
            const int error = errno;
            close(fd_);
            errno = error;
            failErrno("travar", directory);
        }
    }
}

DirectoryLock::~DirectoryLock()
{
    close(fd_);
}

UsersFile::UsersFile(fs::path path)
    : path_(std::move(path))
{
    struct stat info {};
    if (lstat(path_.c_str(), &info) != 0) {
        if (errno == ENOENT)
            return;
        failErrno("acessar", path_);
    }

    std::ifstream in = openForReading(path_);
    for (std::string line; std::getline(in, line);)
        lines_.push_back(line);
    if (in.bad())
        throw ConfigError("erro de leitura em " + path_.string());
    users(); // recusa desde já arquivos com erros de sintaxe
}

std::string UsersFile::contents() const
{
    std::string text;
    for (const std::string& line : lines_)
        text += line + '\n';
    return text;
}

std::vector<IniSection> UsersFile::users() const
{
    std::istringstream in(contents());
    return parseIni(in, path_);
}

std::optional<IniSection> UsersFile::find(std::string_view name) const
{
    std::optional<IniSection> found;
    for (IniSection& section : users()) {
        if (section.name != name)
            continue;
        if (found)
            failAt(path_, section.line, "usuário repetido: " + section.name);
        found = std::move(section);
    }
    return found;
}

IniSection UsersFile::get(std::string_view name) const
{
    auto section = find(name);
    if (!section)
        throw ConfigError("usuário não encontrado: " + std::string(name));
    return *std::move(section);
}

void UsersFile::add(const std::string& name, const std::string& key, bool admin,
                    const std::vector<std::string>& channels)
{
    if (find(name))
        throw ConfigError("o usuário já existe: " + name);

    if (!lines_.empty() && !trim(lines_.back()).empty())
        lines_.emplace_back();
    lines_.push_back("[" + name + "]");
    lines_.push_back(optionLine("key", key));
    lines_.push_back(optionLine("type", admin ? kTypeAdmin : kTypeCommon));
    if (!admin)
        lines_.push_back(optionLine("channels", join(channels)));
}

void UsersFile::setKey(const std::string& name, const std::string& key)
{
    setOption(name, "key", key);
}

void UsersFile::setAccess(const std::string& name, bool admin,
                          const std::vector<std::string>& channels)
{
    setOption(name, "type", std::string(admin ? kTypeAdmin : kTypeCommon));
    if (admin)
        removeOption(name, "channels");
    else
        setOption(name, "channels", join(channels));
}

void UsersFile::remove(const std::string& name)
{
    // Vai até a última opção. Comentários depois dela são mantidos, pois
    // costumam se referir ao usuário seguinte.
    const IniSection section = get(name);
    const int lastLine = section.entries.empty() ? section.line : section.entries.back().line;
    const auto first = lines_.begin() + (section.line - 1);
    auto last = lines_.begin() + lastLine;
    while (last != lines_.end() && trim(*last).empty())
        ++last;
    lines_.erase(first, last);
}

void UsersFile::setOption(const std::string& name, const std::string& key,
                          const std::string& value)
{
    const IniSection section = get(name);
    for (const IniEntry& entry : section.entries) {
        if (entry.key == key) {
            lines_[std::size_t(entry.line - 1)] = optionLine(key, value);
            return;
        }
    }
    const int lastLine = section.entries.empty() ? section.line : section.entries.back().line;
    lines_.insert(lines_.begin() + lastLine, optionLine(key, value));
}

void UsersFile::removeOption(const std::string& name, const std::string& key)
{
    const IniSection section = get(name);
    for (const IniEntry& entry : section.entries) {
        if (entry.key == key) {
            lines_.erase(lines_.begin() + (entry.line - 1));
            return;
        }
    }
}

void UsersFile::save() const
{
    // Se for um link simbólico, substitui o arquivo de destino, e não o link.
    std::error_code error;
    const fs::path target = fs::weakly_canonical(path_, error);
    if (error)
        throw ConfigError("caminho inválido " + path_.string() + ": " + error.message());
    const fs::path directory = target.parent_path();

    // Um arquivo novo herda o dono e o grupo do diretório (root:lncomm), para
    // que o serviço consiga lê-lo.
    struct stat info {};
    mode_t mode = 0640;
    if (stat(target.c_str(), &info) == 0)
        mode = info.st_mode & 0777;
    else if (errno != ENOENT || stat(directory.c_str(), &info) != 0)
        failErrno("acessar", target);

    TemporaryFile file(target);
    file.write(contents());
    // Nesta ordem porque fchown() pode limpar bits de permissão.
    if (fchown(file.fd(), info.st_uid, info.st_gid) != 0)
        failErrno("preservar o dono de", target);
    if (fchmod(file.fd(), mode) != 0)
        failErrno("preservar as permissões de", target);
    file.replace(target);

    // Garante que a substituição também esteja em disco. O arquivo novo já
    // está em uso, então uma falha aqui não invalida a alteração.
    const int directoryFd = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directoryFd >= 0) {
        fsync(directoryFd);
        close(directoryFd);
    }
}

} // namespace lncomm
