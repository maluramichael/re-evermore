#pragma once
// Handover on scene change (SceneCarry, game/scene.h): what title and name entry leave in the game state. Every
// scene passes the SNES output of the map (FieldCarry) on unchanged.
#include <cstdint>
#include <memory>
#include "core/span.h"

#include "core/bytes.h"
#include "game/scene.h"
#include "scene/boot.h"
#include "scene/field.h"
#include "scene/script_map.h"

namespace evermore::game {

// After a game over with flag $496 ($808C02 ff.): the game state of the map as it stands (the dog is then called
// "his dog"), with flag $499 ($808C9A), on which the start script of the new game jumps into the jungle; without
// messages and without the game over request ($808CC1: $8CAED7, STZ $143E).
std::shared_ptr<const SceneCarry> carry_for_retry(const ScriptMap& map);

// START in the demo ($808C83): the state of the map without the flag of the demo and with the names of a new game.
std::shared_ptr<const SceneCarry> carry_from_demo(const ScriptMap& map, Bytes rom);

// Title scene at the end: memory of its script VM, palette buffer of its map, volume and command counter of the
// sound; separately the SNES output of the map (bank $7F, streaming buffer) and the name the dog gets from the rom.
std::shared_ptr<const SceneCarry> carry_from_title(const BootScene& boot, Bytes rom);

// BG colors of a map (Field::palette 0-127) to their place in the palette buffer of the game state ($7E:6187).
// The figure engine keeps the OBJ colors there; Field does not know them and must not overwrite them.
void write_palette_buffer(const Field& field, evermore::span<std::uint8_t> wram);

// The name entry puts the name in the buffer ($7E2210 boy, $7E2234 dog, followed by 0); otherwise everything
// stays as the scene before left it. in == nullptr (no handover, e.g. entry mid-slice): nullptr.
std::shared_ptr<const SceneCarry> carry_with_name(const std::shared_ptr<const SceneCarry>& in, bool dog,
                                                  evermore::span<const std::uint8_t> name);

}  // namespace evermore::game
