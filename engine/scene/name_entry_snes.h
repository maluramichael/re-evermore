#pragma once
// SNES-Ausgabe der Namenseingabe: macht aus NameEntryState (scene/name_entry.h) Bild für Bild den PpuState, so wie
// das Spiel VRAM, OAM, CGRAM und Register setzt. Alles, was nur der Byte-Gleichheit dient (Registerreste der
// Multiplikation, Reihenfolge der NMI-Schreibzugriffe, Sprite-Plätze des Platzverwalters), steht hier.
#include <cstdint>
#include <vector>

#include "gfx/ppu.h"
#include "scene/name_entry.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"

namespace evermore {

// $8CBB0A: Menübild (Register, BG1-Hintergrund, Rahmenkacheln, Paletten); auch die Statusseiten des Ringmenüs.
void menu_screen_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w);
// Grundlage der Menübilder ($808CAD), gemeinsam mit dem Lademenü: Fenstersystem $8CAED7 (Kacheln $3FE/$3FF,
// Textfarben, Fenstermuster) und Menübild $8CBB0A.
void menu_base_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w);
// $8CBB0A: BG1 bis BG3 ungerollt (vofs $FFFF wegen der ersten Zeile).
void menu_scroll(NmiShadows& sh);

class NameEntrySnes {
public:
    NameEntrySnes(const NameEntryData& data, const PpuState& start);
    NameEntrySnes(NameEntryData&&, const PpuState&) = delete;  // hält eine Referenz auf die Daten
    // Nach NameEntryState::step: das Bild, das daraus entsteht.
    void render(const NameEntryState& st);
    const PpuState& ppu() const { return ppu_; }

private:
    void setup(const NameEntryState& st);
    void load_cursor_graphics();
    void compose_cursors(const NameEntryState& st);
    void emit(const std::vector<SpriteChunk>& ms, int x, int y, int& slot_index);

    const NameEntryData& d_;
    PpuState ppu_;
    PpuRegWriter writer_;
    NmiShadows sh_;
    bool cursor_graphics_ = false;
    int uploaded_revision_ = -1;
};

// Szene = Zustand + SNES-Ausgabe, für Tests und Abspielen gegen das Orakel.
class NameEntryScene {
public:
    using Who = NameEntryState::Who;
    using From = NameEntryState::From;
    static constexpr int kSpritesAfter = NameEntryState::kSpritesAfter;
    static constexpr int kSpritesAfterMenu = NameEntryState::kSpritesAfterMenu;

    // first_frame: Bild, in dem das Spiel die Namenseingabe aufbaut (nach dem Titel 2173). start: Bildzustand am
    // Anfang dieses Bildes (Ende der vorigen Szene).
    NameEntryScene(const NameEntryData& data, const PpuState& start, int first_frame, Who who = Who::Boy,
                   From from = From::Title, const std::vector<std::uint8_t>& name = {})
        : state_(data, first_frame, who, from, name), snes_(data, start) {}
    NameEntryScene(NameEntryData&&, const PpuState&, int, Who = Who::Boy, From = From::Title,
                   const std::vector<std::uint8_t>& = {}) = delete;

    int frame() const { return state_.frame(); }
    const PpuState& state() const { return snes_.ppu(); }
    const NameEntryState& logic() const { return state_; }
    void step(std::uint16_t buttons) {
        state_.step(buttons);
        snes_.render(state_);
    }
    bool done() const { return state_.done(); }
    const std::vector<std::uint8_t>& name() const { return state_.name(); }
    int cursor() const { return state_.cursor(); }
    int sound() const { return state_.sound(); }

private:
    NameEntryState state_;
    NameEntrySnes snes_;
};

}  // namespace evermore
