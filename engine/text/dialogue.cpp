#include "text/dialogue.h"

#include "text/rom_read.h"

#include <cstdio>
#include <stdexcept>

namespace evermore {
namespace {

// Schutz gegen kaputte Zeiger, weit über dem längsten Text (477 Byte).
constexpr std::size_t kExpandLimit = 0x50 * 64;

// Glyphen ab 0xC0 (Schrift 0 bei $C4:0000): Akzente und Sonderzeichen in Glyphenreihenfolge.
constexpr const char* kAccents[] = {
    "¡", "¿", "ª", "º", "«", "»", "ß", "☺", "À", "Á", "Â", "Ä", "È", "É", "Ê", "Ë", "Ì", "Í",
    "Î", "Ï", "Ç", "ç", "Ñ", "ñ", "Ò", "Ó", "Ô", "Ö", "Ù", "Ú", "Û", "Ü", "à", "á", "â", "ä",
    "è", "é", "ê", "ë", "ì", "í", "î", "ï", "ò", "ó", "ô", "ö", "ù", "ú", "û", "ü",
};
static_assert(sizeof(kAccents) / sizeof(kAccents[0]) == 0xF4 - 0xC0,
              "sizeof(kAccents) / sizeof(kAccents[0]) == 0xF4 - 0xC0");

bool is_glyph(std::uint8_t b) {
    return (b >= 0x21 && b <= 0x7F) || (b >= 0xC0 && b <= 0xF3);
}

std::size_t follow_table(Bytes rom) {
    return (kTextPointerTable & ~std::size_t{0xFFFF}) + rom_u16(rom, kTextFollowOperand);
}

}  // namespace

TextPointer text_pointer(Bytes rom, int id) {
    if (id < 0 || kTextPointerTable + 3 * static_cast<std::size_t>(id) >= follow_table(rom))
        throw std::out_of_range("text id out of range");
    const std::size_t o = kTextPointerTable + 3 * static_cast<std::size_t>(id);
    const unsigned b0 = rom_u8(rom, o), b1 = rom_u8(rom, o + 1), b2 = rom_u8(rom, o + 2);
    // $8CD0B8: Adresse = Wort & 0x7FFF, Bank = 0xC0 + ((b2 << 1 | b1 >> 7) & 0xFF), Bit 7 von b2 = gepackt.
    const unsigned addr = (b0 | b1 << 8) & 0x7FFF;
    const unsigned bank = (0xC0 + ((b2 << 1 | b1 >> 7) & 0xFF)) & 0xFF;
    return {static_cast<std::size_t>((bank & 0x3F) << 16 | addr), (b2 & 0x80) != 0};
}

std::vector<std::uint8_t> text_expand(Bytes rom, std::size_t src) {
    // $8CD147: Nibbles, im Byte zuerst das untere. 1-13 Folgetabelle[14*prev + n], 14 einmal Eintrag 0,
    // 15 zweimal Eintrag 0 (mit neuem prev), 0 ein Literal: nach einem oberen Nibble das ganze nächste Byte
    // (mit Prüfung auf 0), nach einem unteren das obere Nibble dieses Bytes und das untere des nächsten
    // (ohne Prüfung auf 0). Jedes ausgegebene Byte wird das neue prev, prev beginnt bei 0.
    std::vector<std::uint8_t> out;
    unsigned prev = 0;
    const std::size_t table = follow_table(rom);
    std::size_t o = src;
    unsigned cur = rom_u8(rom, o);
    bool high = false;
    unsigned nib = cur & 0x0F;
    auto follow = [&](unsigned slot) { return rom_u8(rom, table + 14 * prev + slot); };
    while (out.size() < kExpandLimit) {
        if (nib == 0) {
            if (high) {
                const std::uint8_t ch = rom_u8(rom, ++o);
                out.push_back(ch);
                if (ch == 0) break;
                prev = ch;
            } else {
                const auto ch = static_cast<std::uint8_t>(((rom_u8(rom, o) | rom_u8(rom, o + 1) << 8) >> 4) & 0xFF);
                out.push_back(ch);
                prev = ch;
                cur = rom_u8(rom, ++o);
            }
        } else if (nib < 14) {
            const std::uint8_t ch = follow(nib);
            out.push_back(ch);
            if (ch == 0) break;
            prev = ch;
        } else {
            bool stop = false;
            for (unsigned k = 0; k < nib - 13; ++k) {
                const std::uint8_t ch = follow(0);
                out.push_back(ch);
                if (ch == 0) {
                    stop = true;
                    break;
                }
                prev = ch;
            }
            if (stop) break;
        }
        if (!high) {
            high = true;
            nib = cur >> 4;
        } else {
            cur = rom_u8(rom, ++o);
            high = false;
            nib = cur & 0x0F;
        }
    }
    return out;
}

std::vector<std::uint8_t> text_raw(Bytes rom, int id) {
    const TextPointer p = text_pointer(rom, id);
    if (p.compressed) return text_expand(rom, p.offset);
    std::vector<std::uint8_t> out;
    for (std::size_t o = p.offset;; ++o) {
        out.push_back(rom_u8(rom, o));
        if (out.back() == 0) break;
    }
    return out;
}

std::vector<TextToken> text_tokens(const std::vector<std::uint8_t>& raw) {
    std::vector<TextToken> out;
    for (std::size_t i = 0; i < raw.size();) {
        const std::uint8_t b = raw[i++];
        if (b == 0x20) {
            out.push_back({TextTokenKind::Space, b, 0});
        } else if (is_glyph(b)) {
            out.push_back({TextTokenKind::Glyph, b, 0});
        } else if (b == 0x80) {
            // 0x80 nn tt: der Setzer kopiert genau drei Bytes ($8CA3C7).
            out.push_back({TextTokenKind::Pause, b, i < raw.size() ? raw[i] : std::uint8_t{0},
                           i + 1 < raw.size() ? raw[i + 1] : std::uint8_t{0}});
            i += 2;
        } else if (!text_control_name(b).empty()) {
            out.push_back({TextTokenKind::Control, b, 0});
            if (b == 0x00) break;
        } else {
            out.push_back({TextTokenKind::Byte, b, 0});
        }
    }
    return out;
}

std::string text_control_name(std::uint8_t code) {
    switch (code) {
        case 0x00:
            return "{END}";
        case 0x09:
            return "{TAB}";
        case 0x0A:
            return "{BR}";
        case 0x81:
            return "{NAME:Boy}";
        case 0x82:
            return "{NAME:Dog}";
        case 0x83:
            return "{NAME:Player3}";
        case 0x84:
            return "{NAME:Player4}";
        case 0x85:
            return "{WAIT}";
        case 0x86:
            return "{PAGE}";
        case 0x87:
            return "{CLEAR}";
        case 0x8A:
            return "{CHOICE2}";
        case 0x8B:
            return "{CHOICE}";
        case 0x8E:
            return "{SHADOW}";
        case 0x8F:
            return "{NOSHADOW}";
        case 0x90:
            return "{BOLD}";
        case 0x91:
            return "{UNBOLD}";
        case 0x92:
            return "{CENTER}";
        case 0x93:
            return "{LEFT}";
        case 0x94:
            return "{RIGHT}";
        case 0x96:
            return "{SLOW}";
        case 0x97:
            return "{FAST}";
        case 0x98:
            return "{INVERT}";
        case 0x99:
            return "{UNINVERT}";
        default:
            break;
    }
    if (code >= 0xA1 && code <= 0xA8) return "{VALUE:" + std::to_string(code - 0xA0) + "}";
    return {};
}

std::string text_glyph_utf8(std::uint8_t code) {
    switch (code) {
        case 0x5E:
            return "→";
        case 0x5F:
            return "…";
        case 0x60:
            return "‘";
        case 0x7B:
            return "“";
        case 0x7D:
            return "”";
        case 0x7E:
            return "{OK}";
        case 0x7F:
            return "←";
        default:
            break;
    }
    if (code >= 0x20 && code <= 0x7F) return std::string(1, static_cast<char>(code));
    if (code >= 0xC0 && code <= 0xF3) return kAccents[code - 0xC0];
    return {};
}

std::string text_readable(const std::vector<std::uint8_t>& raw) {
    std::string s;
    char buf[16];
    for (const TextToken& t : text_tokens(raw)) {
        switch (t.kind) {
            case TextTokenKind::Glyph:
            case TextTokenKind::Space:
                s += text_glyph_utf8(t.code);
                break;
            case TextTokenKind::Pause:
                if (t.arg2 == 0x80)
                    std::snprintf(buf, sizeof buf, "{PAUSE:%02X}", t.arg);
                else
                    std::snprintf(buf, sizeof buf, "{PAUSE:%02X:%02X}", t.arg, t.arg2);
                s += buf;
                break;
            case TextTokenKind::Control:
                s += text_control_name(t.code);
                break;
            case TextTokenKind::Byte:
                std::snprintf(buf, sizeof buf, "{$%02X}", t.code);
                s += buf;
                break;
        }
    }
    return s;
}

}  // namespace evermore
