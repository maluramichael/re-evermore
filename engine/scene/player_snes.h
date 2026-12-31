#pragma once
// SNES-Ausgabe der Figuren einer Karte mit Spielerfigur: macht aus dem WRAM-Abbild (Figuren, HUD-Figur, Kamera) je Bild
// die Aufträge an sprite_snes in der Reihenfolge des Originals: Übertragung im NMI, Platzalter ($808F84), Anteil der
// Kachelanimation am Ladebudget ($90A288), die HUD-Figur direkt ($8FC615 -> $809032), die Anzeigeliste mit Figuren
// und Geschossen ($8FC5B3, $90DBC1 -> $8096BA) und der Abschluss ($808FED). Geprüft Bild für Bild gegen
// Mesen-Mitschnitte (tests/test_movement.cpp). Eine Ausgabe ohne SNES-Grenzen zeichnet dieselben Figuren direkt.
#include <cstdint>
#include "core/span.h"

#include "gfx/ppu.h"
#include "scene/player.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class PlayerSnes {
public:
    explicit PlayerSnes(evermore::span<const std::uint8_t> rom) : sprites_(rom) {}
    // Einstieg aus einem Abzug: Tabellen aus dem WRAM, PPU-Seite (OAM, Sprite-VRAM) aus OAM- und VRAM-Abzug.
    void restore(evermore::span<const std::uint8_t> wram, evermore::span<const std::uint8_t> vram,
                 evermore::span<const std::uint8_t> oam);
    // Übergabe aus der vorigen Szene: Sprite-Zeichen und OAM, wie die PPU sie hat (Reste bleiben stehen, bis eine
    // Figur den Platz neu belegt).
    void inherit(evermore::span<const std::uint8_t> vram, evermore::span<const std::uint8_t> oam);
    // Kartenlader ($808E99 aus $9092A5): Platztabellen, Schatten und OAM neu.
    void full_init() { sprites_.full_init(); }
    // Bildanfang: was das vorige Bild bestellt hat, geht an die PPU; dann die Plätze altern.
    void begin_frame();
    // Nach Figurenlogik (FieldActors::tick auf wram) und Kachelanimation (tiles_left: Restzähler $90A1B9,
    // 10 - Bildwechsel). effects: direkt gezeichnete Glieder aus dem Figurendurchlauf (Blitze, $91CA8D), vor dem
    // Budget der Kachelanimation. shots: Geschosse und Bilder der Wirkungen stellt nur die Hauptschleife in die
    // Anzeigeliste ($90DBC1 aus $8EE469, $9198EE); im Ringmenü sind sie nicht zu sehen. numbers: die Schadenszahlen,
    // direkt gezeichnet nach der HUD-Figur und vor der Anzeigeliste ($90D800 aus $8EE46D).
    // hud: FieldActors::hud_draws, taken with the figures: before the effect scripts of the pass.
    void compose(evermore::span<const HudFigure> hud, evermore::span<const Actor> figures, const ActorView& view,
                 int tiles_left, evermore::span<const SpriteDraw> effects = {},
                 evermore::span<const ShotSprite> shots = {}, evermore::span<const SpriteDraw> numbers = {});
    // Ein Durchgang eines Menübilds: nur diese Figuren, ohne HUD-Figur und Figuren der Karte.
    void compose_menu(evermore::span<const SpriteDraw> draws);
    // OAM und Sprite-Zeichen ($C000-$FFFF) in den Bildzustand.
    void write(PpuState& s) const { sprites_.write(s); }
    const SpriteSnes& sprites() const { return sprites_; }
    // Der Flug (scene/flight_snes) baut sein Bild mit denselben Plätzen und demselben Schatten.
    SpriteSnes& sprites() { return sprites_; }

private:
    SpriteSnes sprites_;
};

}  // namespace evermore
