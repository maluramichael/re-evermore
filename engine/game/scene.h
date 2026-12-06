#pragma once
// Szenen-Schnittstelle des Ablaufs (engine/game/flow.h): jede Szene geht mit den Tasten eines Bildes einen Schritt
// weiter, liefert ihren PpuState, Namen und Debug-Angaben und kann sich für Schnappschüsse kopieren.
//
// Die Szenen aus engine/scene halten Referenzen auf ihre Daten (GameData) und sind deshalb höchstens kopierbar, aber
// nicht zuweisbar: ein Schnappschuss ist clone() (eine Kopie oder, wo die Szene nicht kopierbar ist, das Nachspielen
// ihrer Eingaben), ein Laden ersetzt den Zeiger, nie eine Zuweisung.
#include <cstdint>
#include <memory>
#include <span>

#include "gfx/ppu.h"

namespace evermore::game {

enum class SceneKind : std::uint8_t { Boot, NameEntry, LoadSelect, Intro, Field };

// Wohin der Ablauf nach dieser Szene geht.
enum class SceneExit : std::uint8_t { None, NameEntry, LoadSelect, Field };

struct SceneInfo {
    int map = -1;  // Karte ($0ADB), -1 ohne Karte
    bool has_camera = false;
    int camera_x = 0, camera_y = 0;
};

// Kommando an den Soundtreiber, das eine Szene in Bild frame schickt (Klänge, Lautstärke); Lieder laufen über song().
struct SoundCommand {
    int frame = 0;
    std::uint8_t cmd = 0, p0 = 0, p1 = 0;
};

class Scene {
public:
    virtual ~Scene() = default;
    Scene& operator=(const Scene&) = delete;

    virtual SceneKind kind() const = 0;
    virtual const char* name() const = 0;
    // Bild F wie im Orakel (ppu.frameCount am Bildanfang, PAL).
    virtual int frame() const = 0;
    // Bild, in dem die nächste Szene aufbaut, wenn exit() sie verlangt (meist dieses).
    virtual int next_first_frame() const { return frame(); }
    // Ein Bild weiter; buttons: Pad-Bits (scene/pad.h), die im laufenden Bild abgefragt wurden.
    virtual void step(std::uint16_t buttons) = 0;
    virtual const PpuState& ppu() const = 0;
    virtual SceneInfo info() const = 0;
    // Lied, das in diesem Bild läuft (0 = still). Aus dem Szenenzustand berechnet, damit ein geladener
    // Schnappschuss das passende Lied hat.
    virtual int song() const = 0;
    // Alle Kommandos an den Soundtreiber seit Beginn der Szene, in Reihenfolge (der Ablauf schickt die neuen weiter).
    virtual std::span<const SoundCommand> sounds() const { return {}; }
    virtual SceneExit exit() const = 0;
    virtual std::unique_ptr<Scene> clone() const = 0;

protected:
    Scene() = default;
    Scene(const Scene&) = default;
};

}  // namespace evermore::game
