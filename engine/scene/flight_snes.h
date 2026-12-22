#pragma once
// SNES-Ausgabe des Flugs (Zustand: scene/flight): Mode-7-Karte und feste Grafik im VRAM, Register, Farben und der Jet
// über sprite_snes. Alles hier dient der Gleichheit mit dem Original; eine Ausgabe ohne SNES-Grenzen zeichnet die
// gedrehte Karte und den Jet direkt aus dem Zustand.
#include <cstdint>

#include "gfx/ppu.h"
#include "scene/flight.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class FlightSnes {
public:
    // Aufbau ($80BE30, $80C192) auf dem Bild before: was der Flug nicht lädt, bleibt im VRAM und in den Registern
    // stehen. Die Sprite-Plätze fangen neu an, die mit fester Grafik sind gesperrt.
    // nmi_count ($0100) bestimmt die blinkende Farbe der Radaranzeige.
    FlightSnes(const FlightData& data, const PpuState& before, SpriteSnes& sprites, std::uint16_t nmi_count);

    // Ende eines Durchlaufs: Jet und Radar in den OAM-Schatten.
    void draw(const Flight& flight, SpriteSnes& sprites) const;

    // Bild im SNES-Format, wie es der NMI nach dem letzten Durchlauf zeigt.
    void compose(const Flight& flight, std::uint8_t inidisp, const SpriteSnes& sprites, PpuState& out) const;

private:
    void hide_radar(SpriteSnes& sprites) const;

    PpuState base_;
    std::uint16_t radar_color_;
};

}  // namespace evermore
