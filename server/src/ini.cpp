#include "ini.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>

namespace lncomm {

namespace fs = std::filesystem;

std::string trim(std::string_view text)
{
    constexpr std::string_view blanks = " \t\r\n";
    const auto first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos)
        return {};
    return std::string(text.substr(first, text.find_last_not_of(blanks) - first + 1));
}

void failAt(const fs::path& file, int line, const std::string& message)
{
    throw ConfigError(file.string() + ":" + std::to_string(line) + ": " + message);
}

std::ifstream openForReading(const fs::path& file)
{
    errno = 0;
    std::ifstream in(file);
    if (!in) {
        const int error = errno;
        throw ConfigError("não foi possível abrir " + file.string()
                          + (error != 0 ? std::string(": ") + std::strerror(error) : ""));
    }
    return in;
}

void forEachLine(std::istream& in, const fs::path& file,
                 const std::function<void(const std::string&, int)>& fn)
{
    std::string raw;
    for (int number = 1; std::getline(in, raw); ++number) {
        std::string_view view = raw;
        if (number == 1 && view.starts_with("\xEF\xBB\xBF"))
            view.remove_prefix(3); // BOM UTF-8 de editores do Windows
        const std::string line = trim(view);
        if (!line.empty() && line[0] != '#' && line[0] != ';')
            fn(line, number);
    }
    if (in.bad())
        throw ConfigError("erro de leitura em " + file.string());
}

std::vector<IniSection> parseIni(std::istream& in, const fs::path& file)
{
    std::vector<IniSection> sections;
    forEachLine(in, file, [&](const std::string& line, int number) {
        if (line.front() == '[') {
            if (line.back() != ']')
                failAt(file, number, "seção sem ']'");
            const std::string name = trim(std::string_view(line).substr(1, line.size() - 2));
            if (name.empty())
                failAt(file, number, "nome de seção vazio");
            sections.push_back({name, number, {}});
            return;
        }

        const auto equals = line.find('=');
        if (equals == std::string::npos)
            failAt(file, number, "esperado 'opção = valor'");
        if (sections.empty())
            failAt(file, number, "opção fora de uma seção");
        const std::string key = trim(std::string_view(line).substr(0, equals));
        auto& entries = sections.back().entries;
        if (std::any_of(entries.begin(), entries.end(),
                        [&](const IniEntry& entry) { return entry.key == key; })) {
            failAt(file, number, "opção repetida: " + key);
        }
        entries.push_back({key, trim(std::string_view(line).substr(equals + 1)), number});
    });
    return sections;
}

} // namespace lncomm
