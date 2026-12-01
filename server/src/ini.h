#pragma once

#include <filesystem>
#include <functional>
#include <istream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace lncomm {

class ConfigError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Os números de linha começam em 1 e se referem ao arquivo original.
struct IniEntry {
    std::string key;
    std::string value;
    int line = 0;
};

struct IniSection {
    std::string name;
    int line = 0;
    std::vector<IniEntry> entries;
};

std::string trim(std::string_view text);

// Lança ConfigError no formato "arquivo:linha: mensagem".
[[noreturn]] void failAt(const std::filesystem::path& file, int line, const std::string& message);

// Abre um arquivo para leitura; em caso de erro, lança ConfigError com o motivo.
std::ifstream openForReading(const std::filesystem::path& file);

// Chama fn(linha, número) para cada linha que não seja vazia nem comentário.
// "file" só é usado nas mensagens de erro.
void forEachLine(std::istream& in, const std::filesystem::path& file,
                 const std::function<void(const std::string&, int)>& fn);

std::vector<IniSection> parseIni(std::istream& in, const std::filesystem::path& file);

} // namespace lncomm
