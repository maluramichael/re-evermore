#pragma once
// Game Over nach dem Tod des Jungen ($8EE124), Zustand mit Bedeutung. Der nächste Durchlauf nach dem Tod blendet die
// Karte in 32 Schritten aus, legt Junge und Hund hin, setzt den Text "Sadly, ... never came back...", blendet sie
// aus, wartet auf einen Knopf und wird dunkel. Danach: Neustart des Spiels (Logo, Titel) oder, wenn das Todesskript
// der Karte Flag $496 gesetzt hat (Dschungel vor den Raptoren), Namenseingabe und ein neues Spiel, das gleich wieder
// im Dschungel beginnt (Flag $499). Läufer und Figuren stehen, solange es läuft ($143E = $FFFF).
//
// Die Farben auf der Konsole rechnet scene/game_over_snes, den Ablauf treibt scene/script_map_death.
#include <cstdint>

namespace evermore {

struct GameOver {
    enum class Phase : std::uint8_t { Dim, Text, Hide, Wait, Dark, Done };
    enum class End : std::uint8_t { Title, NewGame };
    static constexpr int kFadeSteps = 32;  // Anteil 256 in Schritten von 8

    Phase phase = Phase::Dim;
    End end = End::Title;
    int step = 0;  // Stufe in Dim und Hide, Helligkeit in Dark

    // Anteil von 256, mit dem Karte und Nebenfiguren bzw. Junge, Hund und HUD noch zu sehen sind.
    int scene_light() const { return phase == Phase::Dim ? 256 - 8 * step : 0; }
    int party_light() const {
        if (phase == Phase::Hide) return 256 - 8 * step;
        return phase < Phase::Hide ? 256 : 0;
    }
};

}  // namespace evermore
