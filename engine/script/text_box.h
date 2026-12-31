#pragma once
// Textfenster der Skripte: die Fensterstruktur $034D (+ Nummer * $2C) im Speicher der VM, wie MSGBOX ($47) und
// CLEAR_TEXT ($55) sie setzen. Felder wie engine/text/window.h (TextWindow) mit ihrem Versatz; das Setzen des
// Texts selbst macht die Szene mit text/window.h. Herleitung: secret-of-evermore-re docs/text.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/span.h"

#include "script/host.h"
#include "script/vm.h"

namespace evermore::script {

constexpr std::uint16_t kMessageTimer = 0x0B2B;  // Bit 15: Skriptfenster offen, sonst Zähler der Meldungen ($8CC7F9)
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
    bool framed = false;  // $44-$46: mit Zierrahmen, Muster aus $0B15, linksbündig
};

// MSGBOX $44-$47 ($8CDC79, $8CB051): Felder setzen, Fenster aufbauen (leer, Schreibposition auf Rand und erste
// Zeile); $47 zentriert und ohne Rahmen. Wartet ein Bild, wenn seit dem letzten Warten ein NMI kam ($72); danach
// host.text_box().
void open_text_box(Vm& vm, ScriptHost& host, const TextBoxArgs& a);
// Fenstersystem neu ($8CAED7, beim neuen Spiel und beim Laden einer Karte): Meldungszähler $0B2B/$0B2F/$0B31 = 0,
// Textpuffer und VRAM-Kacheln der acht Fenster, Zustand +$2A = 0. Den VRAM-Teil (Kacheln $3FE/$3FF, Textfarben,
// BG3-Spiegel) macht die SNES-Ausgabe der Szene.
void reset_text_windows(Vm& vm);
// CLEAR_TEXT $55 ($8CDD71, $8CB1AC): ein Bild warten, dann das Fenster schließen (host.close_window()); eine
// angehaltene Meldung kommt danach wieder ($8CC920).
void close_text_box(Vm& vm, ScriptHost& host);

// Meldungen am unteren Bildrand (SHOW_TEXT_UNWIN2 $52): Warteschlange ab $0DFD (neun Einträge zu 3 Byte, Kopf $0B2F,
// Ende $0B31), Restdauer in $0B2B. Das Original legt dort den aufgelösten Textzeiger ab ($8CD0F6), die Engine die
// Text-ID (drittes Byte 0) oder, wie das Original, den Zeiger auf einen im WRAM gebauten Text (drittes Byte $7E) oder
// auf einen Namen in der ROM (drittes Byte $C5).
inline constexpr std::uint16_t kMessageHead = 0x0B2F, kMessageTail = 0x0B31, kMessageQueue = 0x0DFD;
inline constexpr std::uint32_t kBuiltMessage = 0x7E0000, kRomMessage = 0x800000;
void append_message(evermore::span<std::uint8_t> mem, std::uint32_t entry);  // $8CC8E4
void queue_message(Vm& vm, ScriptHost& host, std::uint16_t id);              // $52 ($8CDD87)
void drop_messages(Vm& vm, ScriptHost& host);    // $5A ($8CC9A5): weg und angehalten (Bit 15)
void hide_messages(Vm& vm, ScriptHost& host);    // $81 ($8CC906): laufende zu, angehalten
void resume_messages(Vm& vm, ScriptHost& host);  // $8CC920 ($80, nach $55, $5B und dem Ringmenü)
// $8CC906 (vor dem Ringmenü): eine laufende Meldung geht zu, Bit 15 hält die Meldungen an. Das eine Bild, das das
// Original beim Schließen wartet ($8CB1AC), wartet der Aufrufer.
void hold_messages(Vm& vm, ScriptHost& host);
// $8CC7F9 am Ende jedes Durchlaufs. Show: das Original baut das Fenster der Meldung nach einem Bild Warten ($8CB051),
// die Szene ruft dann show_current_message(). Close: nach einem Bild Warten close_message_window().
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

// Ersatztexte der Namenscodes im Text: 0x81 Junge ($2210), 0x82 Hund ($2234), je als Zeichenkette im Speicher der VM;
// 0xA1-0xA8 numbers from the words at $2535.
std::array<std::string, 0x30> character_names(evermore::span<const std::uint8_t> mem);

}  // namespace evermore::script
