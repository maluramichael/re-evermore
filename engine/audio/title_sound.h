#pragma once
// Ton vom Einschalten bis zum Titelbild und Lied 37, wie ihn das Spiel ohne Eingabe schickt: Kommandos zu ihren
// Master-Takten und das Ende jedes Hochladens, gemessen an Mesen2 (tests/test_audio_slice.cpp prüft die Ausgabe
// gegen das Original). Für evermore.exe, bis die Szenen den Ton selbst schicken.
#include "audio/sound.h"

namespace evermore::audio {

void send_title_sound(Sound& sound);

}  // namespace evermore::audio
