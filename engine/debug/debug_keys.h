#pragma once
// Entwicklertasten (nur zum schnelleren Iterieren, nicht Teil des Spiels):
//   F1 Einblendung, P Pause, Punkt ein Bild weiter (in der Pause), Tab gehalten schneller Vorlauf,
//   F2/F3/F4 BG1/BG2/BG3 aus und an, F6 Figuren (OBJ) aus und an, F5 sichern, F9 laden, 1 bis 9 Platz wählen,
//   F8 Szene neu starten.
// Die Tasten wirken mit dem Drücken (Flanke), gemessen einmal je Durchlauf der Hauptschleife.
#include <array>
#include <cstdint>
#include <functional>

namespace evermore::debug {

// Ebenen als Bits wie im TM-Register ($212C): so kann der Renderer sie direkt ausmaskieren.
constexpr std::uint8_t kLayerBg1 = 0x01;
constexpr std::uint8_t kLayerBg2 = 0x02;
constexpr std::uint8_t kLayerBg3 = 0x04;
constexpr std::uint8_t kLayerObj = 0x10;

constexpr int kDevSlots = 9;

// Ist die Taste (virtueller Tastencode von Windows) gerade unten?
using KeyDown = std::function<bool(int vk)>;

struct DebugState {
    bool overlay = false;
    bool paused = false;
    std::uint8_t hidden_layers = 0;  // Bits wie kLayer*
    int slot = 1;                    // 1 bis kDevSlots
};

// Was in diesem Durchlauf zu tun ist, außer den Umschaltern, die DebugState direkt ändern.
struct DebugActions {
    bool step = false;  // ein Bild weiter (wirkt in der Pause)
    bool fast = false;  // schneller Vorlauf (Tab gehalten, nicht mit Alt wegen Alt+Tab)
    bool save = false;
    bool load = false;
    bool restart = false;
};

class DebugInput {
public:
    DebugActions update(const KeyDown& down, DebugState& state);

private:
    bool pressed(const KeyDown& down, int vk);
    std::array<bool, 256> prev_{};
};

}  // namespace evermore::debug
