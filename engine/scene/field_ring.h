#pragma once
// Das Ringmenü (engine/menu) auf dem Feld: Anforderung und Öffnungsbedingung ($8EE4D9, $8EA091), Tasten aus $0104,
// was ein Ring im Spielzustand ändert (Kamera auf $143C, graue Gegner, gemerkter Ring +$90, Waffe, Munition,
// Ausrüstung, Titelfenster $034D) und die Animation der Symbole. Zustand mit Bedeutung, ohne Bild: daraus macht
// scene/ring_snes Sprites, Farben und Rahmen. Solange ein Ring offen ist, läuft die Hauptschleife nicht; ein Schritt
// ist ein Videobild. Herleitung: secret-of-evermore-re docs/ring-menu.md.
//
// A shop opens its buy and sell rings here too (open_shop): a trade changes money and inventory
// (docs/slice/laden.md).
//
// Seiten führt scene/field_page, die Zielwahl scene/field_target, die Wirkung eines Gegenstands scene/effect_script.
// Formeln fehlen: aus ihrer Zielwahl führt Y zurück in den Ring, B schließt ihn.
#include <array>
#include <cstdint>
#include <optional>
#include "core/span.h"

#include "combat/data.h"
#include "menu/ring.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "text/font.h"
#include "text/window.h"

namespace evermore {

// Requests for a ring and its answers to a script (bits in field_ring.cpp); bit 0: the boy cannot open one.
inline constexpr std::size_t kRingRequest = 0x05A9;

// Die Figur, die ein Menü geöffnet hat.
inline constexpr std::size_t kRequestFigure = 0x05A7;

class FieldRing {
public:
    // tables (game::GameData, an der Extraktionsgrenze gelesen) und rom müssen länger leben.
    FieldRing(const menu::RingRom& tables, Bytes rom) : tables_(&tables), ring_(tables), rom_(rom) {
        if (combat::CombatRom::covers(rom)) combat_.emplace(rom);
    }

    bool active() const { return ring_.active(); }
    // Y oder X der Spielerroutine: die Anforderung für den Anfang des nächsten Durchlaufs ($05A7, $05A9).
    static void request(evermore::span<std::uint8_t> wram, std::uint16_t figure);
    static bool requested(Bytes wram);
    // $8EE4D9: holt eine Anforderung ab, erst die des Jungen; die andere bleibt für den nächsten Durchlauf. Leer, wenn
    // keine da ist oder das Bild noch nicht hell ist ($8EA091).
    static std::optional<menu::RingOwner> take_request(evermore::span<std::uint8_t> wram);

    // Ein Videobild: öffnen bzw. ein Schritt mit den Tasten held (Bits wie Pad).
    menu::RingStep open(menu::RingOwner owner, evermore::span<std::uint8_t> wram, std::uint16_t held);
    menu::RingStep step(evermore::span<std::uint8_t> wram, std::uint16_t held);
    // $8CF3A3, $8CF3E7: the buy or sell ring of the shop list, around the figure keeper. Not active() afterwards: the
    // list has no ring, or there is nothing to sell.
    menu::RingStep open_shop(evermore::span<std::uint8_t> wram, std::uint16_t keeper, bool sell);
    bool selling() const { return selling_; }  // the last shop ring was a sell ring
    // What the script gets when the ring is shut. Buying: 0 closed with Y, 1 no room for more, 2 not enough money.
    // Selling: 0 closed with Y, 1 the last piece sold, 2 nothing to sell, 3 the piece is worn.
    static std::uint16_t shop_result(Bytes wram, bool sell);
    // Nach einem Zwischenspiel (Zielwahl): zurück in den Ring, oder sofort zu ($8EAD67).
    menu::RingStep resume(evermore::span<std::uint8_t> wram) { return after(ring_.resume(), wram); }
    menu::RingStep refuse(evermore::span<std::uint8_t> wram) { return after(ring_.refuse(), wram); }
    menu::RingStep close_now(evermore::span<std::uint8_t> wram) { return after(ring_.close_now(), wram); }
    // $8EA39E, nachdem der Ring zu ist: graue Gegner zurück, Ringart nach +$90, $143C frei.
    void leave(evermore::span<std::uint8_t> wram) const;

    const menu::Ring& menu() const { return ring_; }
    const menu::RingRom& tables() const { return *tables_; }
    // Animationsblöcke der Symbole des offenen Rings ($06A3 + 16 i): ihr Körper ist das Bild des Symbols.
    const ActorBlock& icon(int index) const { return icons_[static_cast<std::size_t>(index)]; }

    // $8EA15D-$8EA1B0: Titelfenster in der Struktur $034D, Muster aus $0B15.
    static void setup_title_window(evermore::span<std::uint8_t> wram);
    // Titelzeile des gewählten Eintrags in das (geleerte) Fenster setzen.
    void write_title(TextWindow& window, const Font& font, Bytes wram) const;

private:
    menu::RingStep after(menu::RingStep step, evermore::span<std::uint8_t> wram);
    menu::RingStep sell(menu::RingStep step, evermore::span<std::uint8_t> wram);
    menu::RingTitle title(Bytes wram) const;
    void load_icons();
    void animate_icons();
    void apply_outcome(const menu::RingStep& step, evermore::span<std::uint8_t> wram) const;

    const menu::RingRom* tables_;
    menu::Ring ring_;
    SpriteRom rom_;
    std::optional<combat::CombatRom> combat_;  // Werte nach Anlegen von Rüstung
    std::array<ActorBlock, menu::RingList::kMax> icons_{};
    bool selling_ = false;
};

}  // namespace evermore
