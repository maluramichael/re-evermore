#include "script/text_box.h"

#include <algorithm>
#include <array>
#include <utility>

#include "script/memory.h"
#include "text/language.h"
#include "text/number.h"

namespace evermore::script {

namespace {
constexpr std::uint16_t kTextAux = 0x061F;       // von $8CB051 genullt
constexpr std::uint16_t kPattern0 = 0x1F64;      // Hintergrundkachel 0 der Fenster in Bank $C4
constexpr std::uint16_t kMessagesKept = 0x23D3;  // nicht 0: $52 räumt die laufende Meldung nicht ab
constexpr std::uint16_t kHudSlide = 0x0B79;
constexpr std::size_t kTextValues = 0x2535;  // eight words the text codes $A1 to $A8 insert
constexpr std::uint16_t kFlagCentered = 0x0010;
constexpr std::uint16_t kQueueLast = 0x18, kMessageShort = 0x3C, kMessageLong = 0x78;

std::uint16_t window_at(int n) {
    return u16(kTextWindows + n * kTextWindowSize);
}

std::uint16_t next_entry(std::uint16_t i) {
    return i == kQueueLast ? std::uint16_t{0} : u16(i + 3);
}

// $8CB051 nach dem Leeren ($8CB097): Zeilenbreite, Schreibposition, dann die Flags des Aufrufers (+$12).
void build_window(Vm& vm, std::uint16_t y, std::uint16_t flags) {
    vm.w16(y + kTextLineWidth, u16(vm.r16(y + kTextWidth) * 8 - 2 * vm.r16(y + kTextMargin)));
    vm.w16(y + kTextX, vm.r16(y + kTextMargin));
    vm.w16(y + kTextY, vm.r16(y + kTextTop));
    vm.w16(y + kTextState, vm.r16(y + kTextState) | 2);
    vm.w16(kTextAux, 0);
    vm.w16(y + kTextFlags, flags);
}

// Two rows without a frame in row 20, for the messages ($8CC826) and the purse ($8CE9B1).
void build_line(Vm& vm, std::uint16_t y, int col, int width) {
    struct Field {
        std::uint16_t at, value;
    };
    constexpr std::array<Field, 11> kFields = {{
        {kTextMargin, 0},
        {kTextTop, 0},
        {kTextSpace, 4},
        {kTextSpacing, 1},
        {kTextGap, 0},
        {kTextRow, 0x14},
        {kTextHeight, 2},
        {kTextPixelHeight, 0x10},
        {kTextAttr, 0},
        {kTextPattern, kPattern0},
        {kTextState, 1},
    }};
    for (const Field& f : kFields) vm.w16(y + f.at, f.value);
    vm.w16(y + kTextCol, u16(col));
    vm.w16(y + kTextWidth, u16(width));
    vm.w16(y + 0x24u, 0);
    build_window(vm, y, 0);
}

// Läuft eine Meldung ($0B2B & $7FFF), schließt $8CB1AC ihr Fenster nach einem Bild; dann then().
void close_running_message(Vm& vm, ScriptHost& host, std::function<void()> then) {
    if (!(vm.r16(kMessageTimer) & 0x7FFF)) return then();
    host.wait_frame([&vm, &host, then = std::move(then)] {
        close_message_window(vm, host);
        then();
    });
}

// $8CC8B9: laufende Meldung weg, Warteschlange leer, nur Bit 15 bleibt.
void empty_queue(Vm& vm, ScriptHost& host, std::function<void()> then) {
    close_running_message(vm, host, [&vm, then = std::move(then)] {
        vm.w16(kMessageHead, 0);
        vm.w16(kMessageTail, 0);
        vm.w16(kMessageTimer, vm.r16(kMessageTimer) & 0x8000);
        then();
    });
}

void open_box(Vm& vm, ScriptHost& host, const TextBoxArgs& a) {
    const std::uint16_t y = window_at(a.window);
    vm.w16(kMessageTimer, vm.r16(kMessageTimer) | 0x8000);
    vm.w16(y + kTextCol, u16(a.col));
    vm.w16(y + kTextRow, u16(a.row));
    vm.w16(y + kTextWidth, u16(a.width));
    vm.w16(y + kTextHeight, u16(a.height));
    vm.w16(y + kTextPixelHeight, u16(a.height * 8));
    vm.w16(y + kTextAttr, 0);
    vm.w16(y + kTextPattern, a.framed ? vm.r16(kWindowPatternOption) : kPattern0);
    vm.w16(y + kTextState, a.framed ? 0 : 1);
    vm.w16(y + kTextSpacing, 1);
    vm.w16(y + kTextGap, 0);
    vm.w16(y + kTextSpace, 4);
    vm.w16(y + kTextTop, 4);
    vm.w16(y + kTextMargin, 4);
    // $8CB051 wartet vorher ein Bild, wenn $72 gesetzt ist; im Vorspann steht $72 an dieser Stelle nie (die Bildfolge
    // im Mitschnitt erklären allein die Wartestellen beim Leeren). Wer $72 setzt, ist noch nicht verfolgt.
    const std::uint16_t flags = a.framed ? 0 : kFlagCentered;
    host.clear_window(a.width, a.height, [&vm, &host, y, flags] {
        build_window(vm, y, flags);
        host.open_window();
    });
}
}  // namespace

void open_text_box(Vm& vm, ScriptHost& host, const TextBoxArgs& a) {
    // $8CC906: eine laufende Meldung geht vorher zu.
    close_running_message(vm, host, [&vm, &host, a] { open_box(vm, host, a); });
}

void reset_text_windows(Vm& vm) {
    // $8CAED7: Meldungszähler 0; die acht Fensterstrukturen (nicht in gleichem Abstand) bekommen ihren Textpuffer
    // (+$18, $A000 + $500 * n) und ihre Kacheln im VRAM (+$1A, Wort $0C00 + $280 * n), Zustand +$2A = 0.
    constexpr std::array<std::uint16_t, 8> kWindows = {0x034D, 0x0379, 0x03A5, 0x03DD, 0x0409, 0x0435, 0x046D, 0x0499};
    for (const std::uint16_t a : {kMessageTimer, std::uint16_t{0x0B2F}, std::uint16_t{0x0B31}}) vm.w16(a, 0);
    for (std::size_t n = 0; n < kWindows.size(); ++n) {
        const auto k = static_cast<std::uint16_t>(n);
        vm.w16(kWindows[n] + kTextBuffer, u16(0xA000 + 0x500 * k));
        vm.w16(kWindows[n] + kTextVram, u16(0x0C00 + 0x280 * k));
    }
    for (const std::uint16_t w : kWindows) vm.w16(w + kTextState, 0);
}

void close_text_box(Vm& vm, ScriptHost& host) {
    // $8CB1AC mit Y = $034D (Z gelöscht): $72 = 0, ein Bild warten, dann die Tilemap des Fensters zurücksetzen
    // (SNES-Ausgabe); $8CC920 löscht Bit 15 von $0B2B.
    host.wait_frame([&vm, &host] {
        host.close_window([&vm, &host] {
            vm.w16(window_at(0) + kTextState, 0);  // im Mitschnitt nach jedem CLEAR_TEXT 0 (Bild 7232)
            resume_messages(vm, host);
        });
    });
}

void append_message(evermore::span<std::uint8_t> mem, std::uint32_t entry) {
    const std::uint16_t tail = peek_u16(mem, kMessageTail);
    write_u16(mem, kMessageTail, next_entry(tail));
    write_u16(mem, kMessageQueue + tail, u16(entry));
    mem[kMessageQueue + tail + 2u] = static_cast<std::uint8_t>(entry >> 16);
}

void queue_message(Vm& vm, ScriptHost& host, std::uint16_t id) {
    const auto append = [&vm, id] { append_message(vm.mem, id); };
    if (vm.r16(kMessagesKept) != 0 || (vm.r16(kMessageTimer) & 0x8000)) return append();
    empty_queue(vm, host, append);
}

void drop_messages(Vm& vm, ScriptHost& host) {
    close_running_message(vm, host, [&vm, &host] {
        vm.w16(kMessageTimer, vm.r16(kMessageTimer) | 0x8000);
        empty_queue(vm, host, [&vm] {
            if (vm.mem[kHudSlide] & 0x40) vm.fail("$5A während das HUD gleitet ($8CC9BA)");
        });
    });
}

void hide_messages(Vm& vm, ScriptHost& host) {
    close_running_message(vm, host, [&vm] { vm.w16(kMessageTimer, vm.r16(kMessageTimer) | 0x8000); });
}

void hold_messages(Vm& vm, ScriptHost& host) {
    if (vm.r16(kMessageTimer) & 0x7FFF) close_message_window(vm, host);
    vm.w16(kMessageTimer, vm.r16(kMessageTimer) | 0x8000);
}

void resume_messages(Vm& vm, ScriptHost& host) {
    const std::uint16_t left = vm.r16(kMessageTimer) & 0x7FFF;
    vm.w16(kMessageTimer, left);
    if (left) show_current_message(vm, host);  // $8CC92B baut die Meldung wieder auf
}

MessageStep step_messages(Vm& vm) {
    const std::uint16_t head = vm.r16(kMessageHead), tail = vm.r16(kMessageTail);
    const std::uint16_t timer = vm.r16(kMessageTimer);
    if (head == tail || (timer & 0x8000)) return MessageStep::None;
    if (timer == 0) {
        // Mit Warteschlange kürzer: ab drei weiteren Einträgen. Der Abstand über den Umbruch rechnet wie $8CC83C.
        int queued = tail - head;
        if (queued < 0) queued += 23;
        vm.w16(kMessageTimer, queued >= 9 ? kMessageShort : kMessageLong);
        return MessageStep::Show;
    }
    vm.w16(kMessageTimer, u16(timer - 1));
    if (timer != 1) return MessageStep::None;
    vm.w16(kMessageHead, next_entry(head));
    return MessageStep::Close;
}

void show_current_message(Vm& vm, ScriptHost& host) {
    build_line(vm, window_at(0), 1, 0x1E);
    vm.w16(window_at(0) + kTextFlags, kFlagCentered);
    const std::uint32_t entry = std::uint32_t{kMessageQueue} + vm.r16(kMessageHead);
    host.show_message(vm.r16(entry) | static_cast<std::uint32_t>(vm.mem[entry + 2]) << 16);
}

std::vector<std::uint8_t> message_text(const Vm& vm, std::uint32_t entry) {
    if (entry < kBuiltMessage) return vm.text(static_cast<int>(entry));
    if (entry >= kRomMessage) {
        constexpr std::size_t kLongest = 0x40;
        std::vector<std::uint8_t> name;
        for (std::uint32_t at = entry; name.size() < kLongest && vm.rom8(at) != 0; ++at) name.push_back(vm.rom8(at));
        name.push_back(0);
        return localized(std::move(name), entry);
    }
    const auto from = vm.mem.begin() + u16(entry);
    std::vector<std::uint8_t> text(from, std::find(from, vm.mem.begin() + 0x10000, std::uint8_t{0}));
    text.push_back(0);
    return text;
}

void close_message_window(Vm& vm, ScriptHost& host) {
    if (!(vm.r16(window_at(0) + kTextState) & 2)) return;
    vm.w16(window_at(0) + kTextState, 0);
    host.clear_text();
}

void build_purse_window(Vm& vm, std::uint16_t record) {
    build_line(vm, record, 13, 8);
}

void open_purse(Vm& vm, ScriptHost& host) {
    // Assumption: $72 is 0 here like in the recordings (open_box), otherwise $8CB051 would wait a frame first.
    build_purse_window(vm, kSecondTextWindow);
    vm.w16(kPurseShown, u16(vm.r16(kPurseShown) + 1));
    host.open_purse();
}

void show_purse(const Vm& vm, ScriptHost& host) {
    const std::uint16_t at = u16(kMoney + vm.mem[kCurrency]);
    host.show_purse(vm.r16(at) | static_cast<std::uint32_t>(vm.mem[at + 2u]) << 16);
}

void close_purse(Vm& vm, ScriptHost& host) {
    host.wait_frame([&vm, &host] {  // $8CB1AC, as in close_text_box
        if (vm.r16(kSecondTextWindow + kTextState) & 2) {
            vm.w16(kSecondTextWindow + kTextState, 0);
            host.close_purse();
        }
        vm.w16(kPurseShown, 0);
    });
}

std::array<std::string, 0x30> character_names(evermore::span<const std::uint8_t> mem) {
    constexpr std::size_t kNameBytes = kDogName - kBoyName;
    std::array<std::string, 0x30> names;
    const std::uint16_t at[] = {kBoyName, kDogName};
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t i = 0; i + 1 < kNameBytes && mem[at[n] + i] != 0; ++i)
            names[n + 1] += static_cast<char>(mem[at[n] + i]);
    // $8CA38D: codes $A1 to $A8 insert a word as a number; the index wraps at 16 bytes, $A8 reads the first word.
    for (std::size_t code = 0x21; code <= 0x28; ++code)
        names[code] = game_number(peek_u16(mem, kTextValues + ((code * 2) & 0xF)));
    return names;
}

}  // namespace evermore::script
