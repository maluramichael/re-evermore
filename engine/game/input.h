#pragma once
// Tastatur auf Pad (scene/pad.h): Belegung mit Vorgaben, änderbar in evermore.ini unter [keys] (HANDBUCH.md
// Abschnitt 9 und 10), dazu der Testkanal -keys, der Tasten als Fensternachrichten an das eigene Fenster schickt.
//
// Vorgabe: Pfeiltasten Steuerkreuz, W = X, A = Y, S = B, D = A (Tastenraute des SNES-Pads), Q = L, E = R,
// Enter = START, Rücktaste = SELECT. Frei bleiben P, Tab, Punkt, Esc, Entf, + und -, die Ziffern und die F-Tasten
// (Entwicklertasten, debug/debug_keys.h). Im Menü der Plätze (Esc) sind Pfeile, Enter und S Menütasten; das Spiel
// steht dann und bekommt sie nicht. In evermore.ini je Pad-Taste eine Liste von Tastennamen, z. B.
//   [keys]
//   b=K,Space
//   start=Enter
//   menu=F10
#include "platform/os.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "re/filesystem.h"
#include "re/optional.h"
#include "re/string_view.h"

#include "debug/debug_keys.h"
#include "scene/pad.h"

namespace evermore {
namespace game {

// Virtueller Tastencode zu einem Namen wie in evermore.ini ("Up", "Enter", "Space", "K", "7", "F3"), -1 wenn
// unbekannt. Groß- und Kleinschreibung egal.
int key_code(re::string_view name);
// Name zu einem Tastencode (Umkehrung von key_code, großgeschrieben: "F10", "Enter"); Zahl, wenn keiner bekannt.
std::string key_name(int vk);
// Pad-Taste zu ihrem Schlüssel in evermore.ini ("up", "b", "start", ...).
re::optional<Pad> pad_from_name(re::string_view name);

class KeyMap {
public:
    static constexpr int kPadButtons = 12;

    static KeyMap defaults();
    // Ersetzt die Tasten einer Pad-Taste durch eine Liste "Up,W". false mit Fehlertext bei unbekanntem Namen
    // (die Belegung bleibt dann unverändert).
    bool bind(Pad pad, re::string_view list, std::string& error);
    const std::vector<int>& keys(Pad pad) const;
    // Taste des internen Menüs (debug/debug_keys.h), in der ini [keys] menu=F10; -menukey geht vor.
    int menu() const { return menu_; }
    void set_menu(int vk) { menu_ = vk; }
    // Pad-Bits aus dem Tastenzustand.
    std::uint16_t buttons(const debug::KeyDown& down) const;

private:
    std::array<std::vector<int>, kPadButtons> keys_;
    int menu_ = debug::kDefaultMenuKey;
};

// Vorgaben, überschrieben von [keys] in der ini (fehlende Schlüssel behalten die Vorgabe). Fehler (unbekannte
// Tastennamen) kommen nach errors.
KeyMap load_key_map(const std::wstring& ini, std::vector<std::string>& errors);

// Tastenliste für -keys @<datei>: derselbe Text wie auf der Kommandozeile, Zeilenumbrüche trennen wie Kommas, ein
// UTF-8-BOM zählt nicht. Leer mit Fehlertext, wenn die Datei fehlt, leer oder zu groß ist.
re::optional<std::string> read_key_list(const re::fs::path& file, std::string& error);

// Testkanal -keys "<bild>:<taste>[:<bilder>],...": die Taste geht am Anfang von Bild F (Bildnummer wie im Orakel)
// herunter und nach <bilder> Bildern (Vorgabe 1) wieder hoch, über Window::post_key (unter Windows als WM_KEYDOWN/
// WM_KEYUP an das Fenster), also über denselben Weg wie echte Tasten (HANDBUCH.md Abschnitt 22). Beispiel:
// "2121:Enter,2300:Right:20".
class KeyScript {
public:
    static re::optional<KeyScript> parse(re::string_view text, std::string& error);
    // Schickt alle Tastenwechsel bis einschließlich Bild frame, die noch ausstehen, an post (Window::post_key: der
    // Tastenzustand des Fensters stimmt danach sofort).
    void send(const std::function<void(int vk, bool down)>& post, int frame);
    bool done() const { return next_ >= events_.size(); }

private:
    struct Event {
        int frame;
        int vk;
        bool down;
    };
    std::vector<Event> events_;  // nach Bild sortiert
    std::size_t next_ = 0;
};

}  // namespace game
}  // namespace evermore
