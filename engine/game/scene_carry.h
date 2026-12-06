#pragma once
// Übergabe beim Szenenwechsel (SceneCarry, game/scene.h): was Titel und Namenseingabe im WRAM hinterlassen und wie
// eine Szene, die ein WRAM-Abbild erwartet (Vorspann, Karte aus einem Abzug), es zusammengesetzt bekommt.
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "game/scene.h"
#include "scene/boot.h"

namespace evermore::game {

// Titelszene am Ende: Speicher ihrer Skript-VM, Palettenpuffer ihrer Karte, Lautstärke und Kommandozähler des Tons
// und die SNES-Ausgabe der Karte.
std::shared_ptr<const SceneCarry> carry_from_title(const BootScene& boot);

// Palettenpuffer einer Karte (Field::palette) an seine Stelle im WRAM ($7E:6187).
void write_palette_buffer(const Field& field, std::span<std::uint8_t> wram);

// Die Namenseingabe legt den Namen im Puffer ab ($7E2210 Junge, $7E2234 Hund, mit 0 dahinter); sonst bleibt alles,
// wie es die Szene davor hinterlassen hat. in == nullptr (keine Übergabe, z. B. Einstieg mitten im Slice): nullptr.
std::shared_ptr<const SceneCarry> carry_with_name(const std::shared_ptr<const SceneCarry>& in, bool dog,
                                                  std::span<const std::uint8_t> name);

// WRAM-Abbild (128 KiB) aus Spielzustand und SNES-Ausgabe: memory, darüber Bank $7F und die Streaming-Puffer.
std::vector<std::uint8_t> wram_image(const SceneCarry& carry);

}  // namespace evermore::game
