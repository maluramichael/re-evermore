#pragma once
// Ton vom Einschalten über das Titelbild bis Lied 37, wie ihn das Spiel ohne Eingabe schickt (Bild 5496): Kommandos zu
// ihren Master-Takten und das Ende jedes Hochladens, gemessen an Mesen2. evermore.exe nimmt davon nur das Einschalten
// bis Bild 379 (Treiber und Lied 0, game/game_audio.cpp); ab dem Titel schicken die Szenen ihre Befehle selbst
// (game::Scene::sounds). Das Ganze ist Referenz für die Tests (tests/test_audio_slice.cpp prüft die Ausgabe gegen das
// Original).
#include "audio/sound.h"

namespace evermore {
namespace audio {

// Alles davon.
void send_title_sound(Sound& sound);
// Nur die Kommandos der Bilder first bis last und die Hochladevorgänge, die in diesen Bildern angestoßen werden
// (Bild 0: der Treiber beim Einschalten).
void send_title_frames(Sound& sound, int first, int last);

}  // namespace audio
}  // namespace evermore
