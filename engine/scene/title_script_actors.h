#pragma once
// Figuren der Titelszene: die Nebenfiguren, die das Startskript von Karte 97 lädt (Blitzkopf, Copyright und
// "Press START"), ihre Paletten, die Blitze und die Farbblenden. Spielzustand wie im Original im Speicher der VM:
// Figurenblöcke zu $8E Byte ab $7E3DE5 mit Freiliste $3DE3, wartender Liste $3DE1 und Kette $3DDF; Palettenzeilen
// $127A, Palettenpuffer $7E6187. Nachgebaut aus dem Spielcode (Adressen an den Funktionen), soweit die Titelszene
// ihn durchläuft; andere Wege halten die VM mit Fehler an statt zu raten.
//
// Junge und Hund stehen im Original außerhalb des Bildes in der Kette; sie zeichnen nichts und ändern nichts, was
// die Titelszene zeigt, deshalb fehlen sie hier.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "scene/field.h"
#include "scene/title_script_fx.h"
#include "script/host.h"
#include "script/vm.h"
#include "sprite/actor.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// Farben für die CGRAM-Warteschlange ($8085FA): Palette laden ($90CF5D) oder Farbblende ($97), in der Reihenfolge
// des Spiels.
struct ObjColorUpload {
    int first = 0;
    std::vector<std::uint16_t> colors;
};

class TitleActors {
public:
    TitleActors(Bytes rom, Field& field);
    TitleActors(const TitleActors&) = delete;
    TitleActors& operator=(const TitleActors&) = delete;

    // Listen wie nach dem Kartenlader ($8FB15D: Freiliste, leere Ketten, Effekte frei); cgram: Farben 128-255 als
    // Palettenpuffer (im Abzug von Bild 1850 gleich dem CGRAM).
    void reset(script::Vm& vm, std::span<const std::uint16_t> obj_cgram);
    // Skriptbefehle $BA, $2A, $43, $78, $9B, $B5; der Handler hält die Referenz auf dieses Objekt.
    void install(script::Vm& vm);
    // Farbblende $97 (gemeinsamer Befehl, über TitleHost): Ergebnis nach $7E65F1 und in die CGRAM-Aufträge.
    void color_fade(script::Vm& vm, const script::ScriptHost::ColorFade& f);
    // Figurendurchlauf $8FAF5F nach den Skripten: ein Zufallszug ($8FDCCF), je Figur der Kette $3DDF Sichtbarkeit,
    // Höhe und Animation, danach die Blitze ($90DE81). Leert vorher bolt_draws. frames: Bilder seit dem vorigen
    // Durchlauf (Zähler $0100); das Spiel zählt Durchläufe, die länger als ein Bild brauchten ($8FDBFD), und davon
    // hängt der Übertrag des Zufallszugs ab.
    void tick(script::Vm& vm, int frames = 1);
    // Figuren der Kette in ihrer Reihenfolge, für die Anzeigeliste.
    std::vector<Actor> actors(const script::Vm& vm) const;

    std::vector<SpriteDraw> bolt_draws;   // Glieder der Blitze des letzten Durchlaufs (direkt an sprite_compose)
    std::vector<ObjColorUpload> uploads;  // CGRAM-Aufträge seit dem letzten take_uploads()
    std::vector<ObjColorUpload> take_uploads();
    const TitleBolts& bolts() const { return bolts_; }

private:
    bool lag_carry(script::Vm& vm, int frames);
    void update_entity(script::Vm& vm, std::uint16_t e);
    bool sprite_op(script::Vm& vm);
    bool teleport_op(script::Vm& vm);
    std::uint16_t load_npc(script::Vm& vm, std::uint8_t id, std::uint16_t x, std::uint16_t y);
    void init_npc(script::Vm& vm, std::uint16_t e, std::uint16_t rec, std::uint16_t x, std::uint16_t y);
    void place(script::Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y, std::uint16_t level);
    void activate(script::Vm& vm, std::uint16_t e);
    void npc_palette(script::Vm& vm, std::uint16_t e);
    void set_action(script::Vm& vm, std::uint16_t e, std::uint16_t action);
    void release(script::Vm& vm, std::uint16_t e);
    void free_npc(script::Vm& vm, std::uint16_t e);
    void move(script::Vm& vm, std::uint16_t e, std::uint16_t from, std::uint16_t to);
    int fx_palette(script::Vm& vm, std::uint16_t ptr);
    void entity_palette(script::Vm& vm, std::uint16_t e, std::uint16_t ptr);
    void reclaim_palettes(script::Vm& vm);
    void load_palette(script::Vm& vm, int row, std::uint16_t ptr);
    void spawn_bolt(script::Vm& vm);
    std::uint16_t collision(const script::Vm& vm, std::uint16_t x, std::uint16_t y) const;
    std::uint16_t cell_of(std::uint16_t x, std::uint16_t y) const;

    Bytes rom_bytes_;
    SpriteRom rom_;
    Field& field_;
    TitleBolts bolts_;
};

}  // namespace evermore
