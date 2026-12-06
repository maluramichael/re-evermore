#include "gfx/ppu_dump.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace evermore {
namespace {

bool read_file(const std::wstring& path, std::vector<std::uint8_t>& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? static_cast<std::size_t>(n) : 0);
    const bool ok = out.empty() || std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

std::string narrow_path(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s += c < 0x80 ? static_cast<char>(c) : '?';
    return s;
}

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
        const auto u8 = static_cast<std::uint8_t>(v);
        const auto u16 = static_cast<std::uint16_t>(v);
        const auto s16 = static_cast<std::int16_t>(v);
        auto indexed = [&](const char* name, std::size_t& i) {
            const std::size_t n = std::char_traits<char>::length(name);
            if (key.size() != n + 1 || key.compare(0, n, name) != 0 || key[n] < '0' || key[n] > '3') return false;
            i = static_cast<std::size_t>(key[n] - '0');
            return true;
        };
        std::size_t i = 0;
        if (key == "inidisp")
            r.inidisp = u8;
        else if (key == "obsel")
            r.obsel = u8;
        else if (key == "oamaddl")
            r.oamaddl = u8;
        else if (key == "oamaddh")
            r.oamaddh = u8;
        else if (key == "bgmode")
            r.bgmode = u8;
        else if (key == "mosaic")
            r.mosaic = u8;
        else if (indexed("bgsc", i))
            r.bgsc[i] = u8;
        else if (key == "bg12nba")
            r.bg12nba = u8;
        else if (key == "bg34nba")
            r.bg34nba = u8;
        else if (indexed("hofs", i))
            r.hofs[i] = u16;
        else if (indexed("vofs", i))
            r.vofs[i] = u16;
        else if (key == "m7sel")
            r.m7sel = u8;
        else if (key == "m7a")
            r.m7a = s16;
        else if (key == "m7b")
            r.m7b = s16;
        else if (key == "m7c")
            r.m7c = s16;
        else if (key == "m7d")
            r.m7d = s16;
        else if (key == "m7x")
            r.m7x = s16;
        else if (key == "m7y")
            r.m7y = s16;
        else if (key == "m7hofs")
            r.m7hofs = s16;
        else if (key == "m7vofs")
            r.m7vofs = s16;
        else if (key == "w12sel")
            r.w12sel = u8;
        else if (key == "w34sel")
            r.w34sel = u8;
        else if (key == "wobjsel")
            r.wobjsel = u8;
        else if (key == "wh0")
            r.wh0 = u8;
        else if (key == "wh1")
            r.wh1 = u8;
        else if (key == "wh2")
            r.wh2 = u8;
        else if (key == "wh3")
            r.wh3 = u8;
        else if (key == "wbglog")
            r.wbglog = u8;
        else if (key == "wobjlog")
            r.wobjlog = u8;
        else if (key == "tm")
            r.tm = u8;
        else if (key == "ts")
            r.ts = u8;
        else if (key == "tmw")
            r.tmw = u8;
        else if (key == "tsw")
            r.tsw = u8;
        else if (key == "cgwsel")
            r.cgwsel = u8;
        else if (key == "cgadsub")
            r.cgadsub = u8;
        else if (key == "fixed_color")
            r.fixed_color = u16;
        else if (key == "setini")
            r.setini = u8;
        else {
            error = "regs.txt: unbekannter Schlüssel " + key;
            return false;
        }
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
        return error = "vram.bin fehlt oder hat nicht 64 KB: " + narrow_path(dir), false;
    if (!read_file(dir + L"\\cgram.bin", cgram) || cgram.size() != 512)
        return error = "cgram.bin fehlt oder hat nicht 512 Byte", false;
    if (!read_file(dir + L"\\oam.bin", oam) || oam.size() != 544)
        return error = "oam.bin fehlt oder hat nicht 544 Byte", false;
    s.vram = std::move(vram);
    for (std::size_t i = 0; i < 256; ++i)
        s.cgram[i] = static_cast<std::uint16_t>(cgram[2 * i] | (cgram[2 * i + 1] << 8));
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
