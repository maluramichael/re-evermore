#include "game/scene_carry.h"

#include <algorithm>
#include <cstddef>

#include "core/bytes.h"
#include "menu/ring_lists.h"
#include "scene/fight.h"
#include "scene/hud.h"
#include "script/main_loop.h"
#include "script/memory.h"
#include "script/text_box.h"

namespace evermore::game {
namespace {

constexpr std::size_t kNameBuffer = script::kDogName - script::kBoyName;
constexpr std::uint32_t kDefaultDogName = 0xC50713;  // "The Dog", mit 0 abgeschlossen
// Fensteroptionen ($0B15 Muster in Bank $C4, $0B17 Rahmenstil), wie der Titel sie setzt (Orakel ab Prüfpunkt 13).
constexpr std::uint16_t kDefaultWindowPattern = 0x1FE4;
// Die neun Plätze der Alchemie ($0AD2-$0ADA), $FF = leer; mit Nullen stünde dort neunmal die erste Formel.

// $808BBD: before the name entry the boy has no name and the dog that of the rom.
void reset_names(std::vector<std::uint8_t>& memory, Bytes rom) {
    memory[script::kBoyName] = 0;
    for (std::size_t i = 0; i + 1 < kNameBuffer; ++i) {
        const std::uint8_t ch = read_u8(rom, hirom_to_file(kDefaultDogName) + i);
        memory[script::kDogName + i] = ch;
        if (ch == 0) break;
    }
}

// The state of a map that the next scene takes over: memory, palette buffer and SNES output.
std::shared_ptr<SceneCarry> carry_from_map(const ScriptMap& map) {
    auto c = std::make_shared<SceneCarry>();
    c->field = map.field_snes().carry();
    c->memory = map.script().mem;
    c->memory.resize(script::kWramSize, 0);
    write_palette_buffer(map.field(), c->memory);
    return c;
}

}  // namespace

std::shared_ptr<const SceneCarry> carry_from_demo(const ScriptMap& map, Bytes rom) {
    auto c = carry_from_map(map);
    constexpr std::uint8_t kOthers = 0xFF ^ (1 << (script::kDemoFlag & 7));
    c->memory[script::kVarsA + (script::kDemoFlag >> 3)] &= kOthers;
    init_hud_boxes(c->memory);  // $8F86E6 from $808BB9
    reset_names(c->memory, rom);
    return c;
}

std::shared_ptr<const SceneCarry> carry_from_title(const BootScene& boot, Bytes rom) {
    auto c = std::make_shared<SceneCarry>();
    c->field = boot.carry();
    c->memory = boot.script().mem;
    c->memory.resize(script::kWramSize, 0);
    // Der Palettenpuffer gehört zum Zustand der Karte (Field), nicht zum Speicher der VM; die nächste Karte lädt nur
    // die Zeilen ihrer eigenen Palettenfamilien neu (Abzug 20: Zeile 7 noch vom Titel).
    if (const Field* f = boot.title_field()) write_palette_buffer(*f, c->memory);
    // Was das Original seit dem Einschalten und beim Laden der Titelkarte (Bild 386) im Spielzustand hinterlässt und
    // die Titelszene, die Startcode und Lader nicht nachbaut, nicht führt: BG3-Versatz, Lage der HUD-Kästen ($8F86E6)
    // und den Ladezähler ($8EE4D6).
    write_u16(c->memory, script::kBg3Scroll, script::kBg3ScrollAtBoot);
    init_hud_boxes(c->memory);
    write_u16(c->memory, script::kMainLoads, 1);
    write_u16(c->memory, script::kWindowPatternOption, kDefaultWindowPattern);
    write_u16(c->memory, script::kWindowStyleOption, 0);
    std::fill_n(c->memory.begin() + menu::kFormulaSlots, menu::kFormulaSlotCount, std::uint8_t{0xFF});
    // Das neue Spiel benennt den Hund beim Verlassen des Titels (Orakel: $7E2234 leer an Prüfpunkt 17, gesetzt an 18);
    // wer einen Spielstand lädt, bekommt dessen Namen.
    reset_names(c->memory, rom);
    // Ton: Musiklautstärke und Zähler der Kommandos an den Treiber führt die Titelszene außerhalb der VM (TitleSound).
    c->memory[script::kMusicVolume] = boot.sound().volume;
    c->memory[script::kVolumeStep] = boot.sound().fade;
    c->memory[script::kApuCounter] = boot.sound().counter;
    return c;
}

std::shared_ptr<const SceneCarry> carry_for_retry(const ScriptMap& map) {
    constexpr std::size_t kRetryByte = script::kVarsA + (0x499 >> 3);
    constexpr std::uint8_t kRetryBit = 1 << (0x499 & 7);
    auto c = carry_from_map(map);
    c->memory[kRetryByte] |= kRetryBit;
    for (const std::size_t a : {std::size_t{script::kMessageTimer}, std::size_t{script::kMessageHead},
                                std::size_t{script::kMessageTail}, kGameOverRequest})
        write_u16(c->memory, a, 0);
    c->memory[script::kVolumeStep] = 0;
    return c;
}

void write_palette_buffer(const Field& field, evermore::span<std::uint8_t> wram) {
    constexpr std::size_t kBackground = 128;
    for (std::size_t i = 0; i < kBackground; ++i) write_u16(wram, script::kPaletteBuffer + 2 * i, field.palette[i]);
}

std::shared_ptr<const SceneCarry> carry_with_name(const std::shared_ptr<const SceneCarry>& in, bool dog,
                                                  evermore::span<const std::uint8_t> name) {
    if (!in) return nullptr;
    auto c = std::make_shared<SceneCarry>(*in);
    c->memory.resize(script::kWramSize, 0);
    const std::size_t at = dog ? script::kDogName : script::kBoyName;
    const std::size_t n = std::min(name.size(), kNameBuffer - 1);
    std::copy_n(name.begin(), n, c->memory.begin() + static_cast<std::ptrdiff_t>(at));
    c->memory[at + n] = 0;
    return c;
}

}  // namespace evermore::game
