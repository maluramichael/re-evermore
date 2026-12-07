#pragma once
// Das Ringmenü (engine/menu) auf dem Feld: Anforderung und Öffnungsbedingung ($8EE4D9, $8EA091), Tasten aus $0104,
// was ein Ring im Spielzustand ändert (Kamera auf $143C, graue Gegner, gemerkter Ring +$90, Waffe, Munition,
// Ausrüstung, Titelfenster $034D) und die Animation der Symbole. Zustand mit Bedeutung, ohne Bild: daraus macht
// scene/ring_snes Sprites, Farben und Rahmen. Solange ein Ring offen ist, läuft die Hauptschleife nicht; ein Schritt
// ist ein Videobild. Herleitung: secret-of-evermore-re docs/ring-menu.md.
//
// Seiten (Statusseiten, Weapon Skill, Window und Control Prefs, Action) und die Zielwahl fehlen noch: eine Seite
// schließt den Ring, aus der Zielwahl führt Y zurück in den Ring, B schließt ihn.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

#include "menu/ring.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "text/font.h"
#include "text/window.h"

namespace evermore {

class FieldRing {
public:
    // rom muss länger leben; wirft bei kaputten Ringtabellen (Extraktionsgrenze, menu::RingRom).
    explicit FieldRing(Bytes rom);

    bool active() const { return ring_.active(); }
    // Y oder X der Spielerroutine: die Anforderung für den Anfang des nächsten Durchlaufs ($05A7, $05A9).
    static void request(std::span<std::uint8_t> wram, std::uint16_t figure);
    static bool requested(Bytes wram);
    // $8EE4D9: holt die Anforderung ab. Leer, wenn keine da ist oder das Bild noch nicht hell ist ($8EA091).
    static std::optional<menu::RingOwner> take_request(std::span<std::uint8_t> wram);

    // Ein Videobild: öffnen bzw. ein Schritt mit den Tasten held (Bits wie Pad).
    menu::RingStep open(menu::RingOwner owner, std::span<std::uint8_t> wram, std::uint16_t held);
    menu::RingStep step(std::span<std::uint8_t> wram, std::uint16_t held);
    // $8EA39E, nachdem der Ring zu ist: graue Gegner zurück, Ringart nach +$90, $143C frei.
    void leave(std::span<std::uint8_t> wram) const;

    const menu::Ring& menu() const { return ring_; }
    const menu::RingRom& tables() const { return *tables_; }
    // Animationsblöcke der Symbole des offenen Rings ($06A3 + 16 i): ihr Körper ist das Bild des Symbols.
    const ActorBlock& icon(int index) const { return icons_[static_cast<std::size_t>(index)]; }

    // $8EA15D-$8EA1B0: Titelfenster in der Struktur $034D, Muster aus $0B15.
    static void setup_title_window(std::span<std::uint8_t> wram);
    // Titelzeile des gewählten Eintrags in das (geleerte) Fenster setzen.
    void write_title(TextWindow& window, const Font& font, Bytes wram) const;

private:
    menu::RingStep after(menu::RingStep step, std::span<std::uint8_t> wram);
    void load_icons();
    void animate_icons();
    void apply_outcome(const menu::RingStep& step, std::span<std::uint8_t> wram) const;

    std::shared_ptr<const menu::RingRom> tables_;  // geteilt mit Kopien der Szene: ring_ zeigt hinein
    menu::Ring ring_;
    SpriteRom rom_;
    std::array<ActorBlock, menu::RingList::kMax> icons_{};
};

}  // namespace evermore
