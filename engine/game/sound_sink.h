#pragma once
// Was der Ablauf (game/game.h) vom Ton braucht. Der Ton hat keine eigene Uhr: er geht nur mit step() weiter, um genau
// eine Taktlänge je Logikschritt, und Kommandos und Lieder gelten im laufenden Schritt. Nach einem Sprung (Start,
// Überspringen, Laden, Neustart, -goto) richtet reset() ihn neu aus. Umgesetzt von GameAudio (game/game_audio.h), in
// Tests ein Protokoll. Alle Methoden ruft der Logik-Thread, keine wirft im Spieltakt.
#include "scene/sound_command.h"

namespace evermore::game {

class SoundSink {
public:
    virtual ~SoundSink() = default;
    // Neubeginn: alles Geplante und schon Erzeugte verwerfen, nichts spielt. power_on: der Ablauf steht am Anfang
    // (Logo, erstes Bild), der Ton ist frisch eingeschaltet und lädt Treiber und Lied 0 wie das Original im Lauf der
    // ersten Bilder. Sonst (Sprung mitten hinein) sind beide schon geladen.
    virtual void reset(bool power_on) = 0;
    // Kommando der Szene, es geht im laufenden Schritt hinaus. c.frame ist nur die Notiz der Szene (Bild im Takt des
    // Originals, für den Vergleich mit dem Orakel) und bestimmt keinen Zeitpunkt.
    virtual void command(const SoundCommand& c) = 0;
    // Start the requested song (0 = silence).
    virtual void song(int song) = 0;
    virtual void restart_song(int song) { this->song(song); }
    // Whether the current audio clock has yet to reach the uploaded song's start.
    virtual bool song_loading() const { return false; }
    // Der Logikschritt ist fertig: der Ton geht um eine Taktlänge weiter. hushed (Zeitraffer): er läuft mit, ist aber
    // nicht zu hören.
    virtual void step(bool hushed) = 0;
};

}  // namespace evermore::game
