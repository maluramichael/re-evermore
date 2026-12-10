#pragma once
// Texte von Secret of Evermore aus der Europa-ROM (secret-of-evermore-re soe/dialogue.py, docs/text.md).
//
// Gefunden am Code, nicht an Daten: die US-Routine, die aus einer Text-ID einen Zeiger macht ($8CCCF5,
// LDA #$0091 / LDY #$D000), steht byte-gleich in der Europa-ROM bei $8CD0B8 mit LDA #$0092 / LDY #$8000.
// Der Entpacker daneben ($8CD147) ist ein anderes Verfahren als in der US-ROM: 4-Bit-Codes über einer
// Folgetabelle mit 14 Bytes je Vorgängerzeichen. Nach dem Entpacken braucht nichts mehr die ROM.
#include <cstdint>
#include <string>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t kTextPointerTable = 0x128000;  // $92:8000, 3 Byte je Text-ID (Skripte: Wort / 3)
constexpr int kTextCount = 3080;                     // Europa; die Zeigertabelle endet an der Folgetabelle
constexpr std::size_t kTextFollowTable = 0x12A418;   // $92:A418, 14 Byte je Vorgängerzeichen (Europa)
// Operand des Entpackers ($8CD198: LDA $92xxxx,X): wo die Folgetabelle der Fassung liegt. Deutschland,
// Frankreich und Spanien haben denselben Code, nur diese Adresse ist anders (text/language.h).
constexpr std::size_t kTextFollowOperand = 0x0CD199;

struct TextPointer {
    std::size_t offset = 0;   // Dateioffset
    bool compressed = false;  // Bit 7 des dritten Bytes
};

TextPointer text_pointer(Bytes rom, int id);
// Entpacker $8CD147 ab Dateioffset src: alle Bytes, die das Spiel in den WRAM-Puffer schreibt, mit der Null.
std::vector<std::uint8_t> text_expand(Bytes rom, std::size_t src);
// Bytes, die der Textsetzer für Text-ID id liest: entpackt oder unverändert bis einschließlich 0x00.
std::vector<std::uint8_t> text_raw(Bytes rom, int id);

// Ein Baustein eines Textes, wie ihn der Setzer ($8CA198, $8CA761) auswertet.
enum class TextTokenKind : std::uint8_t {
    Glyph,    // code: Zeichen 0x21-0x7F oder 0xC0-0xF3 (Glyphe code - 0x20 bzw. code - 0x59)
    Space,    // 0x20, Breite aus dem Fenster
    Control,  // code: Steuerbyte (0x00 Ende, 0x09, 0x0A, 0x81-0x99, 0xA1-0xA8)
    Pause,    // 0x80 nn tt, arg = nn, arg2 = tt; Dauer text_pause_frames(nn, tt)
    Byte,     // Byte ohne bekannte Bedeutung (kommt in der Europa-ROM nicht vor)
};

struct TextToken {
    TextTokenKind kind = TextTokenKind::Byte;
    std::uint8_t code = 0;
    std::uint8_t arg = 0;
    std::uint8_t arg2 = 0;
};

// Bilder einer Pause 0x80 nn tt ($8CA5D1): ((tt << 8 | nn) >> 1) & 0x3FFF; meist tt = 0x80, für längere
// Pausen 0x81 oder 0x82. Ein Knopfdruck beendet sie vorher.
constexpr int text_pause_frames(std::uint8_t nn, std::uint8_t tt) {
    return ((tt << 8 | nn) >> 1) & 0x3FFF;
}

// Zerlegt die Bytes bis zur ersten 0x00 (die als Control 0x00 mitkommt).
std::vector<TextToken> text_tokens(const std::vector<std::uint8_t>& raw);
// Lesbare Form, Zeichen für Zeichen gleich soe.dialogue.EuropeText.readable (UTF-8, Steuerbytes als {NAME}).
std::string text_readable(const std::vector<std::uint8_t>& raw);
// Lesbarer Name eines Steuerbytes ("{BR}", "{NAME:Boy}" ...), leer, wenn unbekannt.
std::string text_control_name(std::uint8_t code);
// UTF-8 einer Glyphe (Zeichencode 0x20-0x7F, 0xC0-0xF3), leer für andere Codes.
std::string text_glyph_utf8(std::uint8_t code);

}  // namespace evermore
