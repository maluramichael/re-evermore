#include "autopilot/report.h"

#include "core/format.h"

#include "core/bytes.h"
#include "game/field_stage.h"
#include "menu/ring_lists.h"
#include "scene/actors.h"
#include "scene/script_map.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {
namespace {

// Munition $2345-$2347 und Waffe $0ABA (menu/ring_lists.h).
constexpr std::size_t kAmmo = 0x2345, kWeapon = 0x0ABA;
// Level and experience as on the status page (scene/page_status.cpp).
constexpr std::size_t kBoyLevel = 0x0A50, kDogLevel = 0x0A9A, kBoyExperience = 0x0A49;

std::string figures(const ScriptMap& map) {
    const Bytes mem = map.script().mem;
    std::string out = "Figuren (Block: x,y KP):";
    for (const std::uint16_t f : map.figures()) {
        const auto word = [&](ActorWord w) { return peek_u16(mem, f + static_cast<std::size_t>(w)); };
        out += evermore::format(" ${:04X}: {},{} {}", f, word(ActorWord::X), word(ActorWord::Y), word(ActorWord::Hp));
        if (f == peek_u16(mem, script::kPlayer)) out += " (Spieler)";
        out += ";";
    }
    return out;
}

// Laufende Skripte als "Zeiger/Zustand" in der Reihenfolge der Liste.
std::string scripts(Bytes mem) {
    std::string out = "Skripte:";
    for (std::size_t i = script::kList; i + 1 < mem.size() && peek_u16(mem, i) != 0; i += 2) {
        const std::size_t slot = peek_u16(mem, i);
        out += evermore::format(" ${:02X}{:04X}/{}", mem[slot + 2], peek_u16(mem, slot), peek_u16(mem, slot + 3));
    }
    return out;
}

}  // namespace

std::string party_hp(const game::Flow& flow) {
    const game::Scene& scene = flow.scene();
    if (scene.kind() != game::SceneKind::Field) return {};
    const ScriptMap* map = static_cast<const game::FieldStage&>(scene).script_map();
    if (!map) return {};
    const auto hp = [&](std::uint16_t figure) {
        return peek_u16(map->script().mem, figure + static_cast<std::size_t>(ActorWord::Hp));
    };
    return evermore::format(", KP Junge {}, Hund {}", hp(actors::kBoy), hp(actors::kDog));
}

std::string describe(const game::Flow& flow) {
    const game::Scene& scene = flow.scene();
    std::string out = evermore::format("Szene {} Bild {}, Karte {}, Lied {}", scene.name(), scene.frame(),
                                       scene.info().map, scene.song());
    if (scene.kind() != game::SceneKind::Field) return out;
    const ScriptMap* map = static_cast<const game::FieldStage&>(scene).script_map();
    if (!map) return out;
    const Bytes mem = map->script().mem;
    out += "\n" + figures(*map) + "\n" + scripts(mem);
    out += evermore::format("\nInventar: Waffe {}, Munition {}/{}/{}, Ringmenü {}", peek_u16(mem, kWeapon), mem[kAmmo],
                            mem[kAmmo + 1], mem[kAmmo + 2], map->in_ring() ? "offen" : "zu");
    out += evermore::format("; level {}/{}, experience {}, talons {}, petals {}, nectar {}", peek_u16(mem, kBoyLevel),
                            peek_u16(mem, kDogLevel), peek_u16(mem, kBoyExperience), peek_u16(mem, script::kMoney),
                            mem[menu::kItemCounts], mem[menu::kItemCounts + 1]);
    return out;
}

}  // namespace evermore::autopilot
