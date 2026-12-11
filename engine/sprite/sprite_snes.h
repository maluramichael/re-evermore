#pragma once
// SNES-Ausgabe der Figuren: macht aus Zeichenaufträgen (Metasprite an einer Bildschirmposition, SpriteDraw) den
// OAM-Schatten, die Belegung der Sprite-Plätze im VRAM ($C000-$FFFF) und die Uploads im NMI, wie das Spiel es tut
// (secret-of-evermore-re docs/oam.md, Europa-ROM). Geprüft gegen das Slice-Orakel (tests/test_sprite.cpp).
//
// Alles hier dient der Byte-Gleichheit und fällt in einer Ausgabe ohne SNES-Grenzen weg:
// - Die Grafik liegt nicht fest im VRAM: je Bild bekommt jeder benutzte Block (8x8 aus $D90000, 16x16 aus
//   $EE0000) einen Platz aus einer LRU-Liste (128 bzw. 96 Plätze), bei einem Fehltreffer wird nachgeladen,
//   höchstens 150 Kostenpunkte je Bild (8x8 kostet 3, 16x16 kostet 7); was nicht passt, fehlt in diesem Bild.
// - Die Tabellen liegen im WRAM des Originals dicht hintereinander ($7E7D51-$7EAE61: Block-zu-Platz-Karten,
//   Platz-zu-Block, Verkettungen, OAM-Schatten). Die Karten werden nie gelöscht und große Blocknummern lesen und
//   schreiben in die Nachbartabellen (8x8-Block $1881 liegt auf dem Platz-zu-Block-Wort von Platz 18). Deshalb ist
//   dieser Speicher hier wörtlich nachgebildet, mit allen Resten.
// - Die hohe OAM-Tabelle wird nie neu gefüllt; Bits hinter dem letzten Eintrag bleiben stehen. Nach full_init
//   schreibt der erste Eintrag seine hohen Bits auf Byte 0 des Schattens ($D5 = $FFFF).
// - Uploads und OAM gehen nur im NMI an die PPU, und nur wenn finalize gelaufen ist ($D9) und $0F3C frei ist;
//   sonst bleibt die PPU beim alten Stand, auch wenn ein Platz schon als geladen gilt.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "sprite/sprite_rom.h"

namespace evermore {

struct SpriteSlotLists;  // eine der beiden Platzlisten (8x8, 16x16), sprite_snes.cpp

// Ein Aufruf von sprite_compose ($809032 direkt, $80903F aus der Anzeigeliste).
struct SpriteDraw {
    std::uint16_t x = 0, y = 0;    // DP $02/$04: Anker in Bildschirmpixeln, 16 Bit mit Vorzeichen
    std::uint8_t attr = 0;         // DP $06: wird auf die Stückflags addiert (Priorität, Palette)
    std::uint8_t mask = 0xCE;      // DP $07: Maske der Stückflags ($809032 setzt $CE, die Liste den Knoten)
    std::uint32_t metasprite = 0;  // 24-Bit-Zeiger in die ROM
};

class SpriteSnes {
public:
    explicit SpriteSnes(evermore::span<const std::uint8_t> rom);

    void full_init();                   // $808E99: Tabellen, Schatten und PPU-OAM leer, Listen neu
    void begin_frame();                 // $808F84: Platzalter fortschreiben, Warteschlangen leeren (nur nach finalize)
    void compose(const SpriteDraw& d);  // $809032/$80903F
    void finalize();                    // $808FED: Rest des Schattens leeren, Warteschlangen abschließen
    void nmi();                         // $808268-$80830B: Uploads und OAM, wenn finalize lief
    bool nmi_ready() const { return d9_ != 0; }
    // Plätze für fremde Grafik sperren und wieder freigeben ($808DB4, $808E51), VRAM-Wortbereich wie DP $2E/$30.
    void reserve(std::uint16_t first_word, std::uint16_t last_word);
    void unreserve();
    // Bytes direkt in den OAM-Schatten ab Versatz at (Radar des Flugs, $80D856); über das Ende hinaus ohne Wirkung.
    void write_shadow(std::size_t at, evermore::span<const std::uint8_t> bytes);
    // Die Kachelanimation der Karte ($90A288) teilt sich die Übertragungszeit mit den Figuren: je BG-Kachelbild,
    // das sie in diesem Bild hochlädt, 12 Punkte weniger Ladebudget. tiles_left ist ihr Restzähler (10 - Uploads).
    void share_budget_with_tiles(std::uint16_t tiles_left);
    int load_budget() const { return d8_; }
    std::uint16_t oam_offset() const { return d3_; }

    // Einstieg mitten im Spiel aus einem WRAM-Abzug (128 KB, $7E0000 bei 0): Tabellen, Warteschlangen und Puffer.
    // VRAM und PPU-OAM stehen nicht im WRAM.
    void restore_from_wram(evermore::span<const std::uint8_t> wram);

    // OAM und Sprite-Zeichen ($C000-$FFFF) in den Bildzustand.
    void write(PpuState& s) const;

    // PPU-Seite: OAM und VRAM, wie der letzte NMI sie hinterließ. Andere Teile des Spiels schreiben in reservierte
    // Plätze direkt (vram).
    std::array<std::uint8_t, 544> oam{};
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);

    // OAM-Schatten $7EAC42 und die Belegung (für Prüfungen).
    evermore::span<const std::uint8_t> shadow() const;
    std::uint16_t small_slot_block(int slot) const;
    std::uint16_t large_slot_block(int slot) const;
    // Zugriffe auf WRAM außerhalb des nachgebildeten Bereichs (große Blocknummern, Überläufe) und ROM-Lesungen
    // außerhalb der ROM; sollte 0 bleiben.
    int stray_accesses() const { return stray_ + rom_.misses(); }

private:
    std::uint8_t mem(std::uint32_t addr);
    std::uint16_t mem16(std::uint32_t addr);
    void set(std::uint32_t addr, std::uint8_t v);
    void set16(std::uint32_t addr, std::uint16_t v);
    void init_lists(const SpriteSlotLists& l);
    void age(const SpriteSlotLists& l);
    void unlink(const SpriteSlotLists& l, std::uint8_t s);
    void push_used(const SpriteSlotLists& l, std::uint8_t s);
    int allocate(const SpriteSlotLists& l, std::uint16_t block);
    void load(const SpriteSlotLists& l, std::uint8_t s, std::uint16_t block);
    void reset_body();
    void compose_chunks(const SpriteDraw& d, int count, bool fast);
    void emit_slow(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off);
    void emit_fast(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off);
    bool advance_high();
    void put_entry(std::uint8_t x, std::uint8_t y, std::uint8_t tile, std::uint8_t attr);
    void reserve_range(const SpriteSlotLists& l, std::uint8_t first, std::uint8_t end, bool check_first);

    SpriteRom rom_;
    LargeSlotTables large_;
    std::vector<std::uint8_t> mem_;  // WRAM $7E7D51-$7EAE61
    // Direktseite und Zähler: Warteschlangenlängen in Byte ($CB, $CD), Pufferstand ($CF, $D1), OAM-Byte ($D3),
    // Byte und Bit der hohen Tabelle ($D5, $D7), Ladebudget ($D8), finalize gelaufen ($D9), Füllstand ($143A).
    std::uint16_t cb_ = 0, cd_ = 0, cf_ = 0, d1_ = 0, d3_ = 0, d5_ = 0xFFFF, high_water_ = 0;
    std::uint8_t d7_ = 0x40, d8_ = 0x96, d9_ = 0;
    std::array<std::uint16_t, 51> small_queue_{};                                // $7E15D8: VRAM-Wortadressen
    std::array<std::uint16_t, 22> large_queue_{};                                // $7E163E
    std::vector<std::uint8_t> small_buffer_ = std::vector<std::uint8_t>(0x640);  // $7E6C91
    std::vector<std::uint8_t> large_buffer_ = std::vector<std::uint8_t>(0xA80);  // $7E72D1
    int stray_ = 0;
};

}  // namespace evermore
