#pragma once
// Ton vom Einschalten über das Titelbild bis Lied 37, wie ihn das Spiel ohne Eingabe schickt (Bild 5496): Kommandos zu
// ihren Master-Takten und das Ende jedes Hochladens, gemessen an Mesen2 (tests/test_audio_slice.cpp prüft die Ausgabe
// gegen das Original). Für evermore.exe, bis die Szenen den Ton selbst schicken.
#include "audio/sound.h"

namespace evermore::audio {

void send_title_sound(Sound& sound);

}  // namespace evermore::audio
