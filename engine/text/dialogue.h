#pragma once
// Secret of Evermore text from the Europe ROM (secret-of-evermore-re soe/dialogue.py, docs/text.md).
//
// Identified by the US routine that turns a text ID into a pointer ($8CCCF5, LDA #$0091 / LDY #$D000).
// The Europe routine at $8CD0B8 has the same bytes apart from LDA #$0092 / LDY #$8000.
// The decoder at $8CD147 uses a different method from the US ROM: 4-bit codes over a follow table with 14 bytes per
// preceding character. Nothing needs the ROM after decoding.
#include <cstdint>
#include <string>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t kTextPointerTable = 0x128000;  // $92:8000, 3 bytes per text ID (scripts: word / 3)
constexpr int kTextCount = 3080;                     // Europe. The pointer table ends at the follow table.
constexpr std::size_t kTextFollowTable = 0x12A418;   // $92:A418, 14 bytes per preceding character (Europe)
// The decoder operand ($8CD198: LDA $92xxxx,X) points to the edition's follow table. The German, French,
// and Spanish editions use the same code and differ only in this address (text/language.h).
constexpr std::size_t kTextFollowOperand = 0x0CD199;

struct TextPointer {
    std::size_t offset = 0;
    bool compressed = false;  // bit 7 of the third byte
};

TextPointer text_pointer(Bytes rom, int id);
// Decoder $8CD147 from file offset src: all bytes the game writes to its WRAM buffer, including the zero.
std::vector<std::uint8_t> text_expand(Bytes rom, std::size_t src);
// Bytes read by the text renderer for text ID id: decoded or unchanged through and including 0x00.
std::vector<std::uint8_t> text_raw(Bytes rom, int id);

// One text element as interpreted by the text renderer ($8CA198, $8CA761).
enum class TextTokenKind : std::uint8_t {
    Glyph,    // code: character 0x21-0x7F or 0xC0-0xF3 (glyph code - 0x20 or code - 0x59)
    Space,    // 0x20, width from the window
    Control,  // code: control byte (0x00 end, 0x09, 0x0A, 0x81-0x99, 0xA1-0xA8)
    Pause,    // 0x80 nn tt, arg = nn, arg2 = tt, duration text_pause_frames(nn, tt)
    Byte,     // byte of unknown meaning (absent from the Europe ROM)
};

struct TextToken {
    TextTokenKind kind = TextTokenKind::Byte;
    std::uint8_t code = 0;
    std::uint8_t arg = 0;
    std::uint8_t arg2 = 0;
};

// Frames of a pause 0x80 nn tt ($8CA5D1): ((tt << 8 | nn) >> 1) & 0x3FFF; usually tt = 0x80, for longer
// pauses 0x81 or 0x82. A button press can end the pause early.
constexpr int text_pause_frames(std::uint8_t nn, std::uint8_t tt) {
    return ((tt << 8 | nn) >> 1) & 0x3FFF;
}

// Split bytes up to and including the first 0x00, which is returned as Control 0x00.
std::vector<TextToken> text_tokens(const std::vector<std::uint8_t>& raw);
// Readable form, character by character identical to soe.dialogue.EuropeText.readable (UTF-8, control bytes as {NAME}).
std::string text_readable(const std::vector<std::uint8_t>& raw);
// Readable name of a control byte ("{BR}", "{NAME:Boy}", ...), empty for unknown bytes.
std::string text_control_name(std::uint8_t code);
// UTF-8 for a glyph (character codes 0x20-0x7F, 0xC0-0xF3), empty for other codes.
std::string text_glyph_utf8(std::uint8_t code);

}  // namespace evermore
