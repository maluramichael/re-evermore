#pragma once
// Szenen-Schnittstelle des Ablaufs (engine/game/flow.h): jede Szene geht mit den Tasten eines Bildes einen Schritt
// weiter, liefert ihren PpuState, Namen und Debug-Angaben und kann sich für Schnappschüsse kopieren.
//
// Die Szenen aus engine/scene halten Referenzen auf ihre Daten (GameData) und sind deshalb höchstens kopierbar, aber
// nicht zuweisbar: ein Schnappschuss ist clone() (eine Kopie oder, wo die Szene nicht kopierbar ist, das Nachspielen
// ihrer Eingaben), ein Laden ersetzt den Zeiger, nie eine Zuweisung.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "core/span.h"
#include "re/optional.h"

#include "gfx/image.h"
#include "gfx/ppu.h"
#include "gfx/wide_layout.h"
#include "re/string_view.h"
#include "scene/field_snes.h"
#include "scene/script_map.h"
#include "scene/sound_command.h"

namespace evermore {
namespace game {

enum class SceneKind : std::uint8_t { Boot, NameEntry, LoadSelect, Intro, Field };

// Wohin der Ablauf nach dieser Szene geht. Title und Retry kommen aus dem Game Over: Neustart mit Logo und Titel,
// bzw. Namenseingabe und neues Spiel, das gleich wieder im Dschungel beginnt (scene/game_over.h).
enum class SceneExit : std::uint8_t { None, NameEntry, LoadSelect, Field, Title, Retry };

struct SceneInfo {
    int map = -1;   // Karte ($0ADB), -1 ohne Karte
    int slot = -1;  // gewählter Spielstand nach "Yes" in der Ladefrage, sonst -1
    bool has_camera = false;
    int camera_x = 0, camera_y = 0;
};

// Was eine Szene der nächsten hinterlässt, außer ihrem Bild (ppu(): VRAM, CGRAM, OAM, Register): Beim Szenenwechsel
// räumt das Original nichts auf, die nächste Szene baut auf den Resten auf und überschreibt nur, was sie selbst
// schreibt. SNES-Ausgabe und Spielzustand bleiben getrennt (docs/conventions.md).
struct SceneCarry {
    // SNES-Ausgabe der letzten Karte: Bank $7F (Raster, Stempel, LZSS-Ring) und Streaming-Puffer (FieldSnes::carry).
    FieldCarry field;
    // Spielzustand, wie die Skript-VM ihn führt (ihr Speicher, 128 KiB mit $7E0000 bei 0): Variablen, Flags, Kamera,
    // Slots, Figurenblöcke, Palettenpuffer, Ton, Namen. Was dort in Bank $7F steht, gilt nicht; die nächste Szene nimmt
    // Bank $7F und Puffer aus field.
    std::vector<std::uint8_t> memory;
    // Karte am Ende eines Skripts (Vorspann): Zustand, SNES-Ausgabe und Textanzeige, wie sie stehen
    // (scene/script_map.h); die Kartenszene macht damit weiter, statt alles aus dem Speicher neu aufzubauen. Leer bei
    // Titel und Namenseingabe.
    re::optional<MapHandover> map;
};

// Kommando an den Soundtreiber, das eine Szene in Bild frame schickt (Klänge, Lautstärke); Lieder laufen über song().
using evermore::SoundCommand;

// Wo der Nachbau an eine Grenze gestoßen ist, für Autopilot und Tests: Halt der Skript-VM (ab da läuft kein
// Skript mehr), Zweige ohne Nachbau (je einmal) und wie oft god mode den Tod verhindert hat.
struct SceneReport {
    std::string halt;
    std::vector<std::string> gaps;
    int spared = 0;
};

class Scene {
public:
    virtual ~Scene() = default;
    Scene& operator=(const Scene&) = delete;

    virtual SceneKind kind() const = 0;
    virtual const char* name() const = 0;
    // Bild F wie im Orakel (ppu.frameCount am Bildanfang, PAL).
    virtual int frame() const = 0;
    // Hinweis der Engine über dem Bild (etwas ist noch nicht gebaut), nicht Teil des Spielbilds; leer: keiner.
    virtual re::string_view notice() const { return {}; }
    // Bild, in dem die nächste Szene aufbaut, wenn exit() sie verlangt (meist dieses).
    virtual int next_first_frame() const { return frame(); }
    // Ein Bild weiter; buttons: Pad-Bits (scene/pad.h), die im laufenden Bild abgefragt wurden.
    virtual void step(std::uint16_t buttons) = 0;
    virtual const PpuState& ppu() const = 0;
    // Breitbild (#3726): das Bild mit mehr Karte neben dem Sichtfeld, spec.width Kartenpixel breit; nullopt, wo die
    // Szene es nicht kann (alles außer einem gewöhnlichen Kartenbild: dort bleibt es bei 256x224 mit Rand).
    virtual re::optional<Image> wide_picture(const WideSpec& spec, std::uint8_t hidden_layers) const {
        (void)spec;
        (void)hidden_layers;
        return re::nullopt;
    }
    virtual SceneInfo info() const = 0;
    // Lied, das in diesem Bild läuft (0 = still). Aus dem Szenenzustand berechnet, damit ein geladener
    // Schnappschuss das passende Lied hat.
    virtual int song() const = 0;
    // Alle Kommandos an den Soundtreiber seit Beginn der Szene, in Reihenfolge (der Ablauf schickt die neuen weiter).
    virtual evermore::span<const SoundCommand> sounds() const { return {}; }
    virtual SceneExit exit() const = 0;
    // Übergabe an die nächste Szene, wenn exit() sie verlangt; nullptr: nichts (Einschaltzustand).
    virtual std::shared_ptr<const SceneCarry> carry() const { return nullptr; }
    virtual std::unique_ptr<Scene> clone() const = 0;
    virtual SceneReport report() const { return {}; }

protected:
    Scene() = default;
    Scene(const Scene&) = default;
};

}  // namespace game
}  // namespace evermore
