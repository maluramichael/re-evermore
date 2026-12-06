#include "game/scene_carry.h"

#include <algorithm>

#include "core/bytes.h"

namespace evermore::game {
namespace {

constexpr std::size_t kWramSize = 0x20000;
constexpr std::size_t kPaletteBuffer = 0x6187;               // $7E:6187, Field::palette
constexpr std::size_t kBoyName = 0x2210, kDogName = 0x2234;  // $7E:2210, $7E:2234 (docs/slice.md, Abzug 20)
constexpr std::size_t kNameBuffer = kDogName - kBoyName;
// Ton ($8C84F1, $8C89B7): Musiklautstärke $9A, Schritt je Durchlauf $9B, Zähler der Kommandos $9F.
constexpr std::size_t kMusicVolume = 0x009A, kVolumeStep = 0x009B, kApuCounter = 0x009F;

}  // namespace

std::shared_ptr<const SceneCarry> carry_from_title(const BootScene& boot) {
    auto c = std::make_shared<SceneCarry>();
    c->field = boot.carry();
    c->memory = boot.script().mem;
    c->memory.resize(kWramSize, 0);
    // Der Palettenpuffer gehört zum Zustand der Karte (Field), nicht zum Speicher der VM; die nächste Karte lädt nur
    // die Zeilen ihrer eigenen Palettenfamilien neu (Abzug 20: Zeile 7 noch vom Titel).
    if (const Field* f = boot.title_field()) write_palette_buffer(*f, c->memory);
    // Ton: Musiklautstärke und Zähler der Kommandos an den Treiber führt die Titelszene außerhalb der VM (TitleSound).
    c->memory[kMusicVolume] = boot.sound().volume;
    c->memory[kVolumeStep] = boot.sound().fade;
    c->memory[kApuCounter] = boot.sound().counter;
    return c;
}

void write_palette_buffer(const Field& field, std::span<std::uint8_t> wram) {
    for (std::size_t i = 0; i < field.palette.size(); ++i) write_u16(wram, kPaletteBuffer + 2 * i, field.palette[i]);
}

std::shared_ptr<const SceneCarry> carry_with_name(const std::shared_ptr<const SceneCarry>& in, bool dog,
                                                  std::span<const std::uint8_t> name) {
    if (!in) return nullptr;
    auto c = std::make_shared<SceneCarry>(*in);
    c->memory.resize(kWramSize, 0);
    const std::size_t at = dog ? kDogName : kBoyName;
    const std::size_t n = std::min(name.size(), kNameBuffer - 1);
    std::copy_n(name.begin(), n, c->memory.begin() + static_cast<std::ptrdiff_t>(at));
    c->memory[at + n] = 0;
    return c;
}

std::vector<std::uint8_t> wram_image(const SceneCarry& carry) {
    std::vector<std::uint8_t> w = carry.memory;
    w.resize(kWramSize, 0);
    carry_to_wram(carry.field, w);
    return w;
}

}  // namespace evermore::game
