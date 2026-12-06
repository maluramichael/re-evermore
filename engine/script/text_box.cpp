#include "script/text_box.h"

#include <array>

namespace evermore::script {

namespace {
constexpr std::uint16_t kMessageTimer = 0x0B2B;  // Bit 15: Skriptfenster offen, sonst Zähler der Meldungen ($8CC7F9)
constexpr std::uint16_t kTextAux = 0x061F;       // von $8CB051 genullt
constexpr std::uint16_t kPattern0 = 0x1F64;      // Hintergrundkachel 0 der Fenster in Bank $C4

std::uint16_t window_at(int n) {
    return u16(kTextWindows + n * kTextWindowSize);
}
}  // namespace

void open_text_box(Vm& vm, ScriptHost& host, const TextBoxArgs& a) {
    const std::uint16_t y = window_at(a.window);
    // $8CC906: läuft gerade eine Meldung, schließt $8CB1AC deren Fenster (ein Bild warten); kommt im Vorspann nicht
    // vor, die VM hält dann mit Fehler an.
    if (vm.r16(kMessageTimer) & 0x7FFF) {
        vm.fail("MSGBOX bei offener Meldung ohne Nachbau");
        return;
    }
    vm.w16(kMessageTimer, vm.r16(kMessageTimer) | 0x8000);
    vm.w16(y + kTextCol, u16(a.col));
    vm.w16(y + kTextRow, u16(a.row));
    vm.w16(y + kTextWidth, u16(a.width));
    vm.w16(y + kTextHeight, u16(a.height));
    vm.w16(y + kTextPixelHeight, u16(a.height * 8));
    vm.w16(y + kTextAttr, 0);
    vm.w16(y + kTextPattern, kPattern0);  // nur $47; $44-$46 nehmen $0B15
    vm.w16(y + kTextState, 1);
    vm.w16(y + kTextSpacing, 1);
    vm.w16(y + kTextGap, 0);
    vm.w16(y + kTextSpace, 4);
    vm.w16(y + kTextTop, 4);
    vm.w16(y + kTextMargin, 4);
    const auto build = [&vm, &host, y] {
        // $8CB051 nach dem Leeren ($8CB097): Zeilenbreite, Schreibposition; $47 setzt danach "zentriert".
        vm.w16(y + kTextLineWidth, u16(vm.r16(y + kTextWidth) * 8 - 2 * vm.r16(y + kTextMargin)));
        vm.w16(y + kTextX, vm.r16(y + kTextMargin));
        vm.w16(y + kTextY, vm.r16(y + kTextTop));
        vm.w16(y + kTextState, vm.r16(y + kTextState) | 2);
        vm.w16(kTextAux, 0);
        vm.w16(y + kTextFlags, 0x0010);
        host.text_box();
    };
    // $8CB051 wartet vorher ein Bild, wenn $72 gesetzt ist; im Vorspann steht $72 an dieser Stelle nie (die Bildfolge
    // im Mitschnitt erklären allein die Wartestellen beim Leeren). Wer $72 setzt, ist noch nicht verfolgt.
    host.clear_window(a.width, a.height, build);
}

void reset_text_windows(Vm& vm) {
    // $8CAF40-$8CAF4C: +$2A der ersten fünf Fenster (die Strukturen liegen nicht in gleichem Abstand)
    constexpr std::array<std::uint16_t, 5> kStates = {0x0377, 0x03A3, 0x03CF, 0x0407, 0x0433};
    for (const std::uint16_t a : {kMessageTimer, std::uint16_t{0x0B2F}, std::uint16_t{0x0B31}}) vm.w16(a, 0);
    for (const std::uint16_t a : kStates) vm.w16(a, 0);
}

void close_text_box(Vm& vm, ScriptHost& host) {
    // $8CB1AC mit Y = $034D (Z gelöscht): $72 = 0, ein Bild warten, dann die Tilemap des Fensters zurücksetzen
    // (SNES-Ausgabe); $8CC920 löscht Bit 15 von $0B2B.
    host.wait_frame([&vm, &host] {
        vm.w16(kMessageTimer, vm.r16(kMessageTimer) & 0x7FFF);
        vm.w16(window_at(0) + kTextState, 0);  // im Mitschnitt nach jedem CLEAR_TEXT 0 (Bild 7232)
        host.clear_text();
    });
}

}  // namespace evermore::script
