#pragma once
// Ton vom Einschalten über das Titelbild bis Lied 37, wie ihn das Spiel ohne Eingabe schickt (Bild 5496): Kommandos zu
// ihren Master-Takten und das Ende jedes Hochladens, gemessen an Mesen2 (tests/test_audio_slice.cpp prüft die Ausgabe
// gegen das Original). Für evermore.exe, bis die Szenen den Ton selbst schicken.
#include "audio/sound.h"

namespace evermore::audio {

// Ein Bild nach dem Ende der Titelmusik ohne Eingabe: das Ausblenden in Bild 2600 gehört schon zum Lauf ohne Eingabe.
constexpr int kTitleTimeoutFrame = 2600;

// Alles davon.
void send_title_sound(Sound& sound);
// Nur die Kommandos der Bilder first bis last und die Hochladevorgänge, die in diesen Bildern angestoßen werden
// (Bild 0: der Treiber beim Einschalten). Für Szenen, die den Lauf Bild für Bild nachschicken.
void send_title_frames(Sound& sound, int first, int last);

}  // namespace evermore::audio
