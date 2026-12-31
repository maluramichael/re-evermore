#pragma once
// Script text windows: the window structure $034D (+ index * $2C) in VM memory, as set by MSGBOX ($47) and
// CLEAR_TEXT ($55). Fields match engine/text/window.h (TextWindow) at their offsets; the scene sets the text itself
// through text/window.h. Derivation: secret-of-evermore-re docs/text.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/span.h"

#include "script/host.h"
#include "script/vm.h"

namespace evermore::script {

constexpr std::uint16_t kMessageTimer = 0x0B2B;  // bit 15: script window open, otherwise message counter ($8CC7F9)
constexpr std::uint16_t kTextWindows = 0x034D;   // erste Fensterstruktur, $2C Byte je Fenster
constexpr std::uint16_t kTextWindowSize = 0x2C;
// Sixth record, used for the purse; the eight records are not evenly spaced ($8CAED7).
constexpr std::uint16_t kSecondTextWindow = 0x0435;
constexpr std::uint16_t kShopPurseWindow = 0x03DD;  // fourth record: the purse of a shop ring ($8EA059)

enum TextField : std::uint16_t {
    kTextX = 0x00,
    kTextY = 0x02,
    kTextSpace = 0x04,
    kTextSpacing = 0x06,
    kTextGap = 0x08,
    kTextMargin = 0x0A,
    kTextTop = 0x0C,
    kTextLineWidth = 0x0E,
    kTextFlags = 0x12,
    kTextRow = 0x14,
    kTextCol = 0x16,
    kTextBuffer = 0x18,  // Textpuffer in Bank $7E
    kTextVram = 0x1A,
    kTextWidth = 0x1C,
    kTextHeight = 0x1E,
    kTextPixelHeight = 0x20,
    kTextPattern = 0x26,
    kTextAttr = 0x28,
    kTextState = 0x2A,  // Bit 0: Fenster ohne Rahmen ($47, Meldungen), Bit 1: aufgebaut
};

struct TextBoxArgs {
    int window = 0, col = 0, row = 0, width = 0, height = 0;
    bool framed = false;  // $44-$46: with decorative frame, pattern from $0B15, left aligned
};

// MSGBOX $44-$47 ($8CDC79, $8CB051): set fields and build the window (clear it, set write position to the border and
// first line); $47 centers it without a frame. Wait one frame if an NMI has happened since the last wait ($72); then
// host.text_box().
void open_text_box(Vm& vm, ScriptHost& host, const TextBoxArgs& a);
// Reset window system ($8CAED7, on new game and map load): message counters $0B2B/$0B2F/$0B31 = 0,
// text buffers and VRAM tiles for the eight windows, state +$2A = 0. The VRAM part (tiles $3FE/$3FF, text colors,
// BG3 mirror) is handled by the scene's SNES output.
void reset_text_windows(Vm& vm);
// CLEAR_TEXT $55 ($8CDD71, $8CB1AC): wait one frame, then close the window (host.close_window()); a
// the paused message resumes afterward ($8CC920).
void close_text_box(Vm& vm, ScriptHost& host);

// Messages at the bottom of the screen (SHOW_TEXT_UNWIN2 $52): queue at $0DFD (nine 3-byte entries, head $0B2F,
// end $0B31), remaining duration in $0B2B. The original stores the resolved text pointer there ($8CD0F6); the engine
// stores the text ID (third byte 0) or, as in the original, a pointer to text built in WRAM (third byte $7E) or to a
// name in the ROM (third byte $C5).
inline constexpr std::uint16_t kMessageHead = 0x0B2F, kMessageTail = 0x0B31, kMessageQueue = 0x0DFD;
inline constexpr std::uint32_t kBuiltMessage = 0x7E0000, kRomMessage = 0x800000;
void append_message(evermore::span<std::uint8_t> mem, std::uint32_t entry);  // $8CC8E4
void queue_message(Vm& vm, ScriptHost& host, std::uint16_t id);              // $52 ($8CDD87)
void drop_messages(Vm& vm, ScriptHost& host);                                // $5A ($8CC9A5): remove and pause (bit 15)
void hide_messages(Vm& vm, ScriptHost& host);                                // $81 ($8CC906): laufende zu, angehalten
void resume_messages(Vm& vm, ScriptHost& host);  // $8CC920 ($80, after $55, $5B, and the ring menu)
// $8CC906 (before the ring menu): close an active message, bit 15 pauses messages. The caller waits for the one frame
// that the original waits during close ($8CB1AC).
void hold_messages(Vm& vm, ScriptHost& host);
// $8CC7F9 at the end of each pass. Show: the original builds the message window after waiting one frame ($8CB051),
// then the scene calls show_current_message(). Close: after waiting one frame, call close_message_window().
enum class MessageStep : std::uint8_t { None, Show, Close };
MessageStep step_messages(Vm& vm);
void show_current_message(Vm& vm, ScriptHost& host);  // $8CC826: Fensterfelder, host.show_message(entry)
std::vector<std::uint8_t> message_text(const Vm& vm, std::uint32_t entry);  // the bytes, up to and with the 0
void close_message_window(Vm& vm, ScriptHost& host);                        // $8CB1AC ab $8CB1B4

// The purse beside a dialogue: the money in the currency of the area ($2348) in the window $0435 and the coin beside
// it ($0CB5). $9F ($8CE9B1) opens the window empty, $A0 ($8CEA29) writes the amount as it is now, $A1 ($8CEA60) waits
// a frame and closes it.
void open_purse(Vm& vm, ScriptHost& host);
void build_purse_window(Vm& vm, std::uint16_t record);  // only its record: the same window in a shop ring ($8EA005)
void show_purse(const Vm& vm, ScriptHost& host);
void close_purse(Vm& vm, ScriptHost& host);

// Replacement text for name codes: 0x81 boy ($2210), 0x82 dog ($2234), each as a string in VM memory;
// 0xA1-0xA8 numbers from the words at $2535.
std::array<std::string, 0x30> character_names(evermore::span<const std::uint8_t> mem);

}  // namespace evermore::script
