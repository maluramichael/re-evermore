#pragma once
// Entwicklertasten (nur zum schnelleren Iterieren, nicht Teil des Spiels):
//   F1 Einblendung mit Tastenhilfe, P Pause, Punkt ein Bild weiter (in der Pause), Tab gehalten schneller Vorlauf
//   (mindestens 8x), + und - Geschwindigkeit 1x, 2x, 4x, 8x, 16x (auch auf dem Ziffernblock),
//   F2/F3/F4 BG1/BG2/BG3 aus und an, F6 Figuren (OBJ) aus und an, F8 Szene neu starten,
//   1 bis 9 Platz wählen, F5 sofort in den Platz sichern, F9 sofort laden,
//   F10 (einstellbar, DebugInput::set_menu_key) oder Esc öffnet das interne Menü, das Menü der Plätze
//   (Spiel steht, Pad-Tasten gehen nicht ans Spiel):
//     hoch/runter oder 1 bis 9 wählen, Enter (oder F9) laden und schließen, F5 oder S sichern, Entf löschen,
//     Esc oder die Menütaste schließen.
//   Lädt ein Platz aus einer Datei (Nachspielen über mehrere Bilder), bricht Esc das Laden ab.
// Die Tasten wirken mit dem Drücken (Flanke), gemessen einmal je Durchlauf der Hauptschleife, in jedem Modus für alle
// Tasten: so löst eine Taste, die beim Schließen des Menüs noch unten ist, danach nichts aus.
#include <array>
#include <cstdint>
#include <functional>

namespace evermore {
namespace debug {

// Ebenen als Bits wie im TM-Register ($212C): so kann der Renderer sie direkt ausmaskieren.
constexpr std::uint8_t kLayerBg1 = 0x01;
constexpr std::uint8_t kLayerBg2 = 0x02;
constexpr std::uint8_t kLayerBg3 = 0x04;
constexpr std::uint8_t kLayerObj = 0x10;

constexpr int kDevSlots = 9;
// Vorgabe der Menütaste: F10 (VK_F10); Laden liegt nur auf F9.
constexpr int kDefaultMenuKey = 0x79;

// Stufen der Geschwindigkeit (+ und -): Logikbilder je fälligem Takt.
constexpr std::array<int, 5> kSpeeds = {1, 2, 4, 8, 16};
// Tab gehalten: mindestens so schnell.
constexpr int kTabSpeed = 8;
// Nächste Stufe nach oben bzw. unten, an den Enden bleibt sie stehen.
int faster(int speed);
int slower(int speed);

// Ist die Taste (virtueller Tastencode von Windows) gerade unten?
using KeyDown = std::function<bool(int vk)>;

struct DebugState {
    bool overlay = false;
    bool paused = false;
    std::uint8_t hidden_layers = 0;  // Bits wie kLayer*
    int slot = 1;                    // 1 bis kDevSlots, im Menü der gewählte
    int speed = 1;                   // eine der kSpeeds
    bool menu = false;               // Menü der Plätze offen (das Spiel steht, eigene Pause neben paused)
    bool loading = false;            // ein Platz wird nachgespielt (setzt Game): nur Esc wirkt
};

// Was in diesem Durchlauf zu tun ist, außer den Umschaltern, die DebugState direkt ändern.
struct DebugActions {
    bool step = false;  // ein Bild weiter (wirkt in der Pause)
    bool fast = false;  // schneller Vorlauf (Tab gehalten, nicht mit Alt wegen Alt+Tab)
    bool save = false;
    bool load = false;
    bool remove = false;  // Platz löschen (Entf im Menü)
    bool restart = false;
    bool menu_closed = false;  // Menü eben geschlossen: Pad-Tasten erst nach dem Loslassen wieder ans Spiel
    bool cancel = false;       // Laden abbrechen (Esc beim Nachspielen)
};

class DebugInput {
public:
    // Taste, die das interne Menü öffnet und schließt (virtueller Tastencode), Vorgabe kDefaultMenuKey.
    void set_menu_key(int vk) { menu_key_ = vk & 0xFF; }
    int menu_key() const { return menu_key_; }
    DebugActions update(const KeyDown& down, DebugState& state);

private:
    using Edges = std::array<bool, 256>;
    bool pressed(const KeyDown& down, int vk);
    void play_keys(const Edges& e, const KeyDown& down, DebugState& state, DebugActions& a) const;
    void menu_keys(const Edges& e, DebugState& state, DebugActions& a) const;
    std::array<bool, 256> prev_{};
    int menu_key_ = kDefaultMenuKey;
};

}  // namespace debug
}  // namespace evermore
