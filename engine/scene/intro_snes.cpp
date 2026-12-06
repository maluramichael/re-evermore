// SNES-Ausgabe des Vorspanns (IntroScene::compose): macht aus dem Zustand der Szene ein Bild im SNES-Format. Alles
// hier dient der Gleichheit mit dem Original; eine Ausgabe ohne SNES-Grenzen zeichnet Karte, TextWindow und Figuren
// direkt.
#include "scene/intro.h"

#include "script/text_box.h"

namespace evermore {

namespace {
constexpr std::uint8_t kBg3Map = 0x08;  // BG3SC: Tilemap Wort $0800, 32x32 (Prüfpunkt 21)
constexpr std::uint16_t kBg3Vofs = 0x3FF;  // Schatten $0118 im Feld
}  // namespace

void IntroScene::compose(PpuState& s) const {
    snes_->write_view(*field_, s);
    PpuRegs& r = s.regs;
    // $82/$83 schreiben die Schirme direkt; bis zum ersten Befehl gilt der Kartenkopf.
    if (layers_ != std::array<std::uint8_t, 4>{}) {
        r.tm = layers_[0];
        r.ts = layers_[1];
        r.cgadsub = layers_[2];
        r.cgwsel = layers_[3];
    }
    r.inidisp = vm_.mem[script::kBrightness];
    r.bgsc[2] = kBg3Map;
    r.bg34nba = 0x00;
    r.hofs[2] = 0;
    r.vofs[2] = kBg3Vofs;
    std::copy(text_colors_.begin(), text_colors_.end(), s.cgram.begin());
    if (!text_open_) return;
    using namespace script;
    WindowPlacement p;
    p.map_row = vm_.r16(kTextWindows + kTextRow);
    p.map_col = vm_.r16(kTextWindows + kTextCol);
    p.vram_word = vm_.r16(kTextWindows + kTextVram);
    p.attr = vm_.r16(kTextWindows + kTextAttr);
    text_window_upload(text_, pattern_, p, s.vram);
    text_window_tilemap(text_, p, s.vram);
}

}  // namespace evermore
