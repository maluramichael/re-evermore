#pragma once
// Übergabe beim Szenenwechsel (SceneCarry, game/scene.h): was Titel und Namenseingabe im Spielzustand hinterlassen.
// Die SNES-Ausgabe der Karte (FieldCarry) reicht jede Szene unverändert weiter.
#include <cstdint>
#include <memory>
#include "core/span.h"

#include "core/bytes.h"
#include "game/scene.h"
#include "scene/boot.h"
#include "scene/field.h"
#include "scene/script_map.h"

namespace evermore::game {

// Nach einem Game Over mit Flag $496 ($808C02 ff.): der Spielzustand der Karte, wie er steht (der Hund heißt danach
// "his dog"), mit Flag $499 ($808C9A), an dem das Startskript des neuen Spiels in den Dschungel springt; ohne
// Meldungen und ohne die Anforderung des Game Over ($808CC1: $8CAED7, STZ $143E).
std::shared_ptr<const SceneCarry> carry_for_retry(const ScriptMap& map);

// START in the demo ($808C83): the state of the map without the flag of the demo and with the names of a new game.
std::shared_ptr<const SceneCarry> carry_from_demo(const ScriptMap& map, Bytes rom);

// Titelszene am Ende: Speicher ihrer Skript-VM, Palettenpuffer ihrer Karte, Lautstärke und Kommandozähler des Tons;
// dazu getrennt die SNES-Ausgabe der Karte (Bank $7F, Streaming-Puffer) und der Name, den der Hund aus der rom bekommt.
std::shared_ptr<const SceneCarry> carry_from_title(const BootScene& boot, Bytes rom);

// BG-Farben einer Karte (Field::palette 0-127) an ihre Stelle im Palettenpuffer des Spielzustands ($7E:6187). Die
// OBJ-Farben dort führt die Figuren-Engine; Field kennt sie nicht und darf sie nicht überschreiben.
void write_palette_buffer(const Field& field, evermore::span<std::uint8_t> wram);

// Die Namenseingabe legt den Namen im Puffer ab ($7E2210 Junge, $7E2234 Hund, mit 0 dahinter); sonst bleibt alles,
// wie es die Szene davor hinterlassen hat. in == nullptr (keine Übergabe, z. B. Einstieg mitten im Slice): nullptr.
std::shared_ptr<const SceneCarry> carry_with_name(const std::shared_ptr<const SceneCarry>& in, bool dog,
                                                  evermore::span<const std::uint8_t> name);

}  // namespace evermore::game
