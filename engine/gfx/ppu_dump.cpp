#include "gfx/ppu_dump.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <vector>

#include "core/bytes.h"
#include "platform/win32_util.h"

namespace evermore {
namespace {

struct FileCloser {
    void operator()(FILE* f) const { std::fclose(f); }
};

bool read_file(const std::wstring& path, std::vector<std::uint8_t>& out) {
    FILE* raw = nullptr;
    if (_wfopen_s(&raw, path.c_str(), L"rb") != 0 || !raw) return false;
    const std::unique_ptr<FILE, FileCloser> f(raw);
    std::fseek(f.get(), 0, SEEK_END);
    const long n = std::ftell(f.get());
    std::fseek(f.get(), 0, SEEK_SET);
    out.resize(n > 0 ? static_cast<std::size_t>(n) : 0);
    return out.empty() || std::fread(out.data(), 1, out.size(), f.get()) == out.size();
}

// Setzt ein Registerfeld aus dem Wert der Zeile, abgeschnitten auf die Breite des Felds (wie bisher per static_cast).
template <auto Field>
void set_field(PpuRegs& r, long v) {
    using T = std::remove_reference_t<decltype(r.*Field)>;
    r.*Field = static_cast<T>(v);
}

template <auto Array, std::size_t Index>
void set_element(PpuRegs& r, long v) {
    using T = typename std::remove_reference_t<decltype(r.*Array)>::value_type;
    (r.*Array)[Index] = static_cast<T>(v);
}

// Schlüssel von regs.txt in den Feldnamen von PpuRegs; Arrays als name0 bis name3.
struct RegKey {
    std::string_view key;
    void (*set)(PpuRegs&, long);
};
constexpr RegKey kRegKeys[] = {
    {"inidisp", set_field<&PpuRegs::inidisp>}, {"obsel", set_field<&PpuRegs::obsel>},
    {"oamaddl", set_field<&PpuRegs::oamaddl>}, {"oamaddh", set_field<&PpuRegs::oamaddh>},
    {"bgmode", set_field<&PpuRegs::bgmode>},   {"mosaic", set_field<&PpuRegs::mosaic>},
    {"bg12nba", set_field<&PpuRegs::bg12nba>}, {"bg34nba", set_field<&PpuRegs::bg34nba>},
    {"m7sel", set_field<&PpuRegs::m7sel>},     {"w12sel", set_field<&PpuRegs::w12sel>},
    {"w34sel", set_field<&PpuRegs::w34sel>},   {"wobjsel", set_field<&PpuRegs::wobjsel>},
    {"wh0", set_field<&PpuRegs::wh0>},         {"wh1", set_field<&PpuRegs::wh1>},
    {"wh2", set_field<&PpuRegs::wh2>},         {"wh3", set_field<&PpuRegs::wh3>},
    {"wbglog", set_field<&PpuRegs::wbglog>},   {"wobjlog", set_field<&PpuRegs::wobjlog>},
    {"tm", set_field<&PpuRegs::tm>},           {"ts", set_field<&PpuRegs::ts>},
    {"tmw", set_field<&PpuRegs::tmw>},         {"tsw", set_field<&PpuRegs::tsw>},
    {"cgwsel", set_field<&PpuRegs::cgwsel>},   {"cgadsub", set_field<&PpuRegs::cgadsub>},
    {"setini", set_field<&PpuRegs::setini>},   {"m7a", set_field<&PpuRegs::m7a>},
    {"m7b", set_field<&PpuRegs::m7b>},         {"m7c", set_field<&PpuRegs::m7c>},
    {"m7d", set_field<&PpuRegs::m7d>},         {"m7x", set_field<&PpuRegs::m7x>},
    {"m7y", set_field<&PpuRegs::m7y>},         {"m7hofs", set_field<&PpuRegs::m7hofs>},
    {"m7vofs", set_field<&PpuRegs::m7vofs>},   {"fixed_color", set_field<&PpuRegs::fixed_color>},
    {"bgsc0", set_element<&PpuRegs::bgsc, 0>}, {"bgsc1", set_element<&PpuRegs::bgsc, 1>},
    {"bgsc2", set_element<&PpuRegs::bgsc, 2>}, {"bgsc3", set_element<&PpuRegs::bgsc, 3>},
    {"hofs0", set_element<&PpuRegs::hofs, 0>}, {"hofs1", set_element<&PpuRegs::hofs, 1>},
    {"hofs2", set_element<&PpuRegs::hofs, 2>}, {"hofs3", set_element<&PpuRegs::hofs, 3>},
    {"vofs0", set_element<&PpuRegs::vofs, 0>}, {"vofs1", set_element<&PpuRegs::vofs, 1>},
    {"vofs2", set_element<&PpuRegs::vofs, 2>}, {"vofs3", set_element<&PpuRegs::vofs, 3>},
};

}  // namespace

bool parse_ppu_regs(const std::string& text, PpuRegs& r, std::string& error) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            error = "regs.txt: Zeile ohne '=': " + line;
            return false;
        }
        const std::string key = line.substr(0, eq);
        const long v = std::strtol(line.c_str() + eq + 1, nullptr, 0);
        const auto it =
            std::find_if(std::begin(kRegKeys), std::end(kRegKeys), [&](const RegKey& k) { return k.key == key; });
        if (it == std::end(kRegKeys)) {
            error = "regs.txt: unbekannter Schlüssel " + key;
            return false;
        }
        it->set(r, v);
    }
    return true;
}

bool load_ppu_dump(const std::wstring& dir, PpuState& out, std::string& error) {
    std::vector<std::uint8_t> regs;
    PpuState s;
    if (!load_ppu_memory(dir, s, error)) return false;
    if (!read_file(dir + L"\\regs.txt", regs)) return error = "regs.txt fehlt", false;
    if (!parse_ppu_regs(std::string(regs.begin(), regs.end()), s.regs, error)) return false;
    out = std::move(s);
    return true;
}

bool load_ppu_memory(const std::wstring& dir, PpuState& s, std::string& error) {
    std::vector<std::uint8_t> vram, cgram, oam;
    if (!read_file(dir + L"\\vram.bin", vram) || vram.size() != 0x10000)
        return error = "vram.bin fehlt oder hat nicht 64 KB: " + narrow(dir), false;
    if (!read_file(dir + L"\\cgram.bin", cgram) || cgram.size() != 512)
        return error = "cgram.bin fehlt oder hat nicht 512 Byte", false;
    if (!read_file(dir + L"\\oam.bin", oam) || oam.size() != 544)
        return error = "oam.bin fehlt oder hat nicht 544 Byte", false;
    s.vram = std::move(vram);
    for (std::size_t i = 0; i < 256; ++i) s.cgram[i] = read_u16(cgram, 2 * i);
    for (std::size_t i = 0; i < 544; ++i) s.oam[i] = oam[i];
    return true;
}

namespace {

// Inhalt des JSON-Objekts nach "name": { ... } (ohne verschachtelte Objekte), leer wenn nicht vorhanden.
std::string json_object(const std::string& json, const std::string& name) {
    const std::size_t k = json.find("\"" + name + "\":");
    if (k == std::string::npos) return {};
    const std::size_t a = json.find('{', k), b = a == std::string::npos ? a : json.find('}', a);
    return a == std::string::npos || b == std::string::npos ? std::string() : json.substr(a + 1, b - a - 1);
}

// "key": 12 und "key": [1, 2, 3, 4] als regs.txt-Zeilen (Arrays als key0..key3).
std::string json_to_regs(const std::string& text) {
    std::string obj, out;
    for (char c : text)
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t') obj += c;  // Schlüssel haben keine Leerzeichen
    std::size_t p = 0;
    while ((p = obj.find('"', p)) != std::string::npos) {
        const std::size_t e = obj.find('"', p + 1);
        if (e == std::string::npos) break;
        const std::string key = obj.substr(p + 1, e - p - 1);
        const std::size_t colon = obj.find(':', e);
        if (colon == std::string::npos) break;  // Schlüssel ohne Wert: kein weiteres Paar
        std::size_t v = colon + 1;
        while (v < obj.size() && obj[v] == ' ') ++v;
        if (v < obj.size() && obj[v] == '[') {
            const std::size_t close = obj.find(']', v);
            std::istringstream in(obj.substr(v + 1, close - v - 1));
            std::string item;
            for (int i = 0; std::getline(in, item, ','); ++i) out += key + std::to_string(i) + "=" + item + "\n";
            p = close;
        } else {
            std::size_t end = obj.find_first_of(",}", v);
            out += key + "=" + obj.substr(v, end == std::string::npos ? std::string::npos : end - v) + "\n";
            p = end == std::string::npos ? obj.size() : end;
        }
    }
    return out;
}

}  // namespace

bool load_oracle_checkpoint(const std::wstring& dir, PpuState& out, bool& static_frame, std::string& error) {
    std::vector<std::uint8_t> raw;
    PpuState s;
    if (!load_ppu_memory(dir, s, error)) return false;
    if (!read_file(dir + L"\\state.json", raw)) return error = "state.json fehlt", false;
    const std::string json(raw.begin(), raw.end());
    const std::string regs = json_object(json, "ppu_regs");
    if (regs.empty()) return error = "state.json ohne ppu_regs", false;
    if (!parse_ppu_regs(json_to_regs(regs) + json_to_regs(json_object(json, "ppu_regs_extra")), s.regs, error))
        return false;
    // Ohne HDMA und ohne Schreibzugriffe im Bild gilt ppu_regs für jede Zeile.
    const bool no_mid = json.find("\"midframe_writes\": []") != std::string::npos;
    const std::size_t h = json.find("\"hdmaen_frame\":");
    const bool no_hdma = h != std::string::npos && std::strtol(json.c_str() + h + 15, nullptr, 10) == 0;
    static_frame = no_mid && no_hdma;
    out = std::move(s);
    return true;
}

bool load_mesen_screen(const std::wstring& path, bool overscan, Image& out, std::string& error) {
    std::vector<std::uint8_t> raw;
    if (!read_file(path, raw)) return error = "screen.bin fehlt", false;
    if (raw.size() != 256u * 239u * 4u) return error = "screen.bin hat nicht 256 x 239 Pixel (Hochauflösung?)", false;
    const int rows = overscan ? 239 : 224, top = overscan ? 0 : 7;
    Image img(256, rows);
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < 256; ++x) {
            const std::size_t o = (static_cast<std::size_t>(y + top) * 256 + static_cast<std::size_t>(x)) * 4;
            img.at(x, y) = 0xFF000000u | raw[o + 2] << 16 | raw[o + 1] << 8 | raw[o];
        }
    }
    out = std::move(img);
    return true;
}

int dump_mid_frame_writes(const std::wstring& path) {
    std::vector<std::uint8_t> raw;
    if (!read_file(path, raw)) return 0;
    std::istringstream in(std::string(raw.begin(), raw.end()));
    int scanline = 0, worst = 0;
    std::string rest;
    while (in >> scanline) {
        std::getline(in, rest);
        if (scanline >= 1 && scanline <= 224 && scanline > worst) worst = scanline;
    }
    return worst;
}

}  // namespace evermore
