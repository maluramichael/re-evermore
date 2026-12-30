#include <cctype>
#include <fstream>
#include <sstream>
#include <vector>

#include "core/utf8.h"
#include "platform/ini.h"

namespace evermore {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string strip(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> read_lines(const std::string& path) {
    std::vector<std::string> lines;
    std::ifstream in(path, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

bool is_comment(const std::string& stripped) {
    return stripped.empty() || stripped[0] == ';' || stripped[0] == '#';
}

// Abschnittsname der Zeile "[name]", sonst leer.
bool section_of(const std::string& stripped, std::string& name) {
    if (stripped.size() < 2 || stripped.front() != '[') return false;
    const std::size_t close = stripped.find(']');
    if (close == std::string::npos) return false;
    name = lower(strip(stripped.substr(1, close - 1)));
    return true;
}

// Schlüssel der Zeile "key = value", sonst false.
bool pair_of(const std::string& stripped, std::string& key, std::string& value) {
    const std::size_t eq = stripped.find('=');
    if (eq == std::string::npos) return false;
    key = lower(strip(stripped.substr(0, eq)));
    value = strip(stripped.substr(eq + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
    return true;
}

}  // namespace

std::wstring ini_read(const std::wstring& file, const wchar_t* section, const wchar_t* key, const wchar_t* fallback) {
    const std::string want_section = lower(narrow(section)), want_key = lower(narrow(key));
    bool inside = false;
    for (const std::string& raw : read_lines(narrow(file))) {
        const std::string s = strip(raw);
        if (is_comment(s)) continue;
        std::string name, k, v;
        if (section_of(s, name)) {
            inside = name == want_section;
        } else if (inside && pair_of(s, k, v) && k == want_key) {
            return widen(v);
        }
    }
    return fallback;
}

int ini_read_int(const std::wstring& file, const wchar_t* section, const wchar_t* key, int fallback) {
    const std::string v = narrow(ini_read(file, section, key, L""));
    if (v.empty()) return fallback;
    try {
        std::size_t used = 0;
        const int n = std::stoi(v, &used);
        return used == v.size() ? n : fallback;
    } catch (const std::exception&) {
        return fallback;
    }
}

bool ini_write(const std::wstring& file, const wchar_t* section, const wchar_t* key, const std::wstring& value) {
    const std::string path = narrow(file), want_section = lower(narrow(section)), want_key = lower(narrow(key));
    std::vector<std::string> lines = read_lines(path);
    const std::string entry = narrow(key) + "=" + narrow(value);
    std::size_t section_end = lines.size();  // hinter der letzten Zeile des Abschnitts
    bool found_section = false, replaced = false;
    for (std::size_t i = 0; i < lines.size() && !replaced; ++i) {
        const std::string s = strip(lines[i]);
        if (is_comment(s)) continue;
        std::string name, k, v;
        if (section_of(s, name)) {
            if (found_section) {
                section_end = i;
                break;
            }
            found_section = name == want_section;
        } else if (found_section && pair_of(s, k, v) && k == want_key) {
            lines[i] = entry;
            replaced = true;
        }
    }
    if (!replaced) {
        if (found_section) {
            while (section_end > 0 && strip(lines[section_end - 1]).empty()) --section_end;
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(section_end), entry);
        } else {
            if (!lines.empty() && !strip(lines.back()).empty()) lines.emplace_back();
            lines.push_back("[" + narrow(section) + "]");
            lines.push_back(entry);
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    for (const std::string& l : lines) out << l << '\n';
    return static_cast<bool>(out);
}

bool ini_make_unicode(const std::wstring&) {
    return true;
}

}  // namespace evermore
