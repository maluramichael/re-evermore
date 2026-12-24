#include "text/language.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>

#include "core/bytes.h"
#include "re/filesystem.h"
#include "re/string_view.h"
#include "rom/rom_check.h"
#include "text/dialogue.h"
#include "text/rom_read.h"

namespace evermore {
namespace {

constexpr std::size_t kScriptHead = 0x138000;  // $93:8000, Kopf der Skripttabelle
constexpr std::size_t kMapEnter = kScriptHead + 0x1B;
constexpr int kMaps = 127;
constexpr std::uintmax_t kRomSize = 3 << 20;

// Menütexte und Namen stehen in jeder Fassung als ein Block von 0-Strings in gleicher Reihenfolge, nur woanders. Der
// Titel "Window Prefs" ist der gemeinsame Bezugspunkt. Geprüft: alle 162 Namen der Ringtabelle in DE, FR und ES.
constexpr std::size_t kMenuBegin = 0x50700, kMenuTitle = 0x51F79, kMenuEnd = 0x52260;
constexpr std::pair<re::string_view, std::size_t> kMenuTitles[] = {
    {"german", 0x520AF}, {"french", 0x41DF3}, {"spanish", 0x421A9}};

void pair_menu(TextLanguage& lang, Bytes base) {
    const auto* title = std::find_if(std::begin(kMenuTitles), std::end(kMenuTitles),
                                     [&](const auto& t) { return t.first == lang.name; });
    if (title == std::end(kMenuTitles) || base.size() < kMenuEnd) return;
    const auto next = [](Bytes rom, std::size_t at) {
        while (rom_u8(rom, at) != 0) ++at;
        return at + 1;
    };
    const auto previous = [](Bytes rom, std::size_t at) {
        for (--at; rom_u8(rom, at - 1) != 0; --at) {
        }
        return at;
    };
    const auto pair = [&](std::size_t e, std::size_t l) {
        lang.menu[static_cast<std::uint32_t>(e)] = static_cast<std::uint32_t>(l);
    };
    for (std::size_t e = kMenuTitle, l = title->second; e < kMenuEnd; e = next(base, e), l = next(lang.rom, l))
        pair(e, l);
    for (std::size_t e = kMenuTitle, l = title->second; e > kMenuBegin;) {
        e = previous(base, e);
        l = previous(lang.rom, l);
        pair(e, l);
    }
}

// 3-Byte-Zeiger der Skripttabellen -> Dateioffset, 0: kein Skript.
std::uint32_t script_at(Bytes rom, std::size_t entry) {
    const std::uint32_t v = rom_u16(rom, entry) | static_cast<std::uint32_t>(rom_u8(rom, entry + 2)) << 16;
    if (!v) return 0;
    return static_cast<std::uint32_t>(kScriptHead + (v & 0x7FFF) + ((v & 0xFF8000) << 1));
}

// Alle Skriptanfänge in Tabellenreihenfolge: die große Zeigertabelle (bis zum ersten Skript) und die Karten-
// Startskripte.
std::vector<std::uint32_t> script_starts(Bytes rom) {
    std::vector<std::uint32_t> out;
    std::size_t end = std::numeric_limits<std::size_t>::max();
    for (std::size_t a = kScriptHead + rom_u16(rom, kScriptHead); a < end; a += 3) {
        const std::uint32_t t = script_at(rom, a);
        out.push_back(t);
        if (t > a) end = std::min<std::size_t>(end, t);
    }
    for (int m = 0; m < kMaps; ++m) out.push_back(script_at(rom, kMapEnter + 5 * static_cast<std::size_t>(m)));
    return out;
}

// Sucht ein paar Bytes um die erwartete Stelle denselben Befehl; es gewinnt die Stelle, deren Nachbarbytes am besten
// passen (eine Sprache hat vereinzelt einen Befehl mehr), bei Gleichstand die nähere. So gemessen: alle Textbefehle
// aller Skripte in DE, FR und ES richtig.
struct Match {
    static constexpr int kReach = 8;
    std::size_t at = 0;
    int score = -1, distance = 0;

    void look(const TextLanguage& lang, Bytes base, std::size_t pos, std::size_t around) {
        for (int s = -kReach; s <= kReach; ++s) {
            const std::size_t m = around + static_cast<std::size_t>(s);
            if (rom_u8(lang.rom, m) != rom_u8(base, pos)) continue;
            int equal = 0;
            for (int k = -kReach; k < kReach + 3; ++k)
                if (k != 1 && k != 2)  // das Textwort selbst darf abweichen
                    equal += rom_u8(lang.rom, m + static_cast<std::size_t>(k)) ==
                             rom_u8(base, pos + static_cast<std::size_t>(k));
            const int d = s < 0 ? -s : s;
            if (equal > score || (equal == score && d < distance)) at = m, score = equal, distance = d;
        }
    }
};

}  // namespace

TextLanguage make_text_language(Bytes base, const char* name, std::vector<std::uint8_t> rom) {
    TextLanguage lang{name, std::move(rom), {}};
    const auto from = script_starts(base), to = script_starts(lang.rom);
    for (std::size_t i = 0; i < std::min(from.size(), to.size()); ++i)
        if (from[i] && to[i]) lang.scripts.emplace_back(from[i], to[i]);
    std::sort(lang.scripts.begin(), lang.scripts.end());
    pair_menu(lang, base);
    return lang;
}

std::vector<TextLanguage> find_text_languages(Bytes base, const re::fs::path& dir) {
    std::vector<TextLanguage> out;
    std::error_code ec;
    for (const auto& f : re::fs::directory_iterator(dir, ec)) {
        const auto ext = f.path().extension();
        if (ext != L".sfc" && ext != L".smc") continue;
        // nicht file_size: clang-tidy meldet dabei einen Fehlalarm in der STL von MSVC
        const auto size =
            static_cast<std::uintmax_t>(std::ifstream(f.path(), std::ios::binary | std::ios::ate).tellg());
        if (size != kRomSize && size != kRomSize + 512) continue;  // alle Fassungen: 3 MiB, mit oder ohne Kopierkopf
        std::vector<std::uint8_t> rom;
        const RomCheck c = load_rom(f.path().wstring(), rom);
        if (!c.language || rom.empty()) continue;
        const auto same = [&c](const TextLanguage& l) { return std::strcmp(l.name, c.language) == 0; };
        if (std::none_of(out.begin(), out.end(), same))
            out.push_back(make_text_language(base, c.language, std::move(rom)));
    }
    std::sort(out.begin(), out.end(),
              [](const TextLanguage& a, const TextLanguage& b) { return std::strcmp(a.name, b.name) < 0; });
    return out;
}

re::string_view translated(std::uint32_t snes) {
    const TextLanguage* lang = text_language();
    if (!lang) return {};
    const auto at = lang->menu.find(static_cast<std::uint32_t>(hirom_to_file(snes)));
    if (at == lang->menu.end()) return {};
    return {reinterpret_cast<const char*>(lang->rom.data() + at->second)};
}

std::vector<std::uint8_t> localized(std::vector<std::uint8_t> english, std::uint32_t snes) {
    const re::string_view text = translated(snes);
    if (text.empty()) return english;
    std::vector<std::uint8_t> out(text.begin(), text.end());
    out.push_back(0);
    return out;
}

void select_text_language(evermore::span<const TextLanguage> languages, re::string_view name) {
    text_language() = nullptr;
    for (const TextLanguage& l : languages)
        if (name == l.name) text_language() = &l;
}

std::vector<std::uint8_t> language_text(const TextLanguage& lang, Bytes base, std::uint32_t operand) {
    const auto pos = static_cast<std::uint32_t>(hirom_to_file(operand) - 1);  // das Befehlsbyte
    const auto next = std::upper_bound(lang.scripts.begin(), lang.scripts.end(), pos,
                                       [](std::uint32_t p, const auto& s) { return p < s.first; });
    if (next == lang.scripts.begin()) return {};
    const std::uint8_t op = rom_u8(base, pos);
    if (op != 0x51 && op != 0x52) return {};  // SHOW_TEXT, SHOW_TEXT_UNWIN2
    Match best;
    best.look(lang, base, pos, std::prev(next)->second + (pos - std::prev(next)->first));
    if (next != lang.scripts.end()) best.look(lang, base, pos, next->second - (next->first - pos));
    return best.score < 0 ? std::vector<std::uint8_t>{} : text_raw(lang.rom, rom_u16(lang.rom, best.at + 1) / 3);
}

}  // namespace evermore
