#pragma once
// SNES-Ausgabe des Lademenüs: macht aus LoadMenuState (scene/load_menu.h) Bild für Bild den PpuState. Takt der
// Zugriffe wie im Spiel: direkte Registerschreibzugriffe (Mosaik) stehen im nächsten Bild, über den Tilemap-Spiegel
// Gezeichnetes ($8CB397, DMA im NMI) ein Bild später.
#include <cstdint>

#include "gfx/ppu.h"
#include "save/sram.h"
#include "scene/load_menu.h"
#include "scene/name_entry.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"

namespace evermore {

class LoadMenuSnes {
public:
    LoadMenuSnes(const NameEntryData& base, const LoadMenuData& data, const PpuState& start);
    // hält Referenzen auf die Daten
    LoadMenuSnes(NameEntryData&&, const LoadMenuData&, const PpuState&) = delete;
    LoadMenuSnes(const NameEntryData&, LoadMenuData&&, const PpuState&) = delete;
    // Nach LoadMenuState::step: das Bild, das daraus entsteht.
    void render(const LoadMenuState& st);
    const PpuState& ppu() const { return ppu_; }

private:
    void setup(const LoadMenuState& st);
    void border(int cursor, bool selected);

    const NameEntryData& base_;
    const LoadMenuData& d_;
    PpuState ppu_;
    PpuRegWriter writer_;
    NmiShadows sh_;
    TilemapMirror mirror_;
    int shown_cursor_ = 0;
    bool upload_queued_ = false;
};

// Szene = Zustand + SNES-Ausgabe, für Tests und Abspielen gegen das Orakel.
class LoadMenuScene {
public:
    using Choice = LoadMenuState::Choice;
    static constexpr int kLoopAfter = LoadMenuState::kLoopAfter;

    // first_frame: Bild, in dem das Spiel das Menü aufbaut (nach dem Titel wie bei der Namenseingabe 2173).
    LoadMenuScene(const NameEntryData& base, const LoadMenuData& data, const Sram& sram, const PpuState& start,
                  int first_frame)
        : state_(base, data, sram, first_frame), snes_(base, data, start) {}
    // Neu aufgebaut nach "No" in der Ladefrage, Cursor auf dem gewählten Platz.
    LoadMenuScene(const NameEntryData& base, const LoadMenuData& data, const Sram& sram, const PpuState& start,
                  int first_frame, int cursor)
        : state_(base, data, sram, first_frame, LoadMenuState::Entry::Rebuild, cursor), snes_(base, data, start) {}
    LoadMenuScene(NameEntryData&&, const LoadMenuData&, const Sram&, const PpuState&, int) = delete;
    LoadMenuScene(const NameEntryData&, LoadMenuData&&, const Sram&, const PpuState&, int) = delete;

    int frame() const { return state_.frame(); }
    const PpuState& state() const { return snes_.ppu(); }
    const LoadMenuState& logic() const { return state_; }
    void step(std::uint16_t buttons) {
        state_.step(buttons);
        snes_.render(state_);
    }
    bool done() const { return state_.done(); }
    Choice choice() const { return state_.choice(); }
    int cursor() const { return state_.cursor(); }
    int sound() const { return state_.sound(); }

private:
    LoadMenuState state_;
    LoadMenuSnes snes_;
};

}  // namespace evermore
