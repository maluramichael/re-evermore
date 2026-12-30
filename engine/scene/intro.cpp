#include "scene/intro.h"

#include <algorithm>
#include <utility>

#include "scene/hud.h"
#include "scene/party.h"
#include "script/main_loop.h"

namespace evermore {

using script::u16;

namespace {
constexpr std::uint16_t kJustLoadedFlag = 0x4B0;
constexpr std::uint32_t kStartScriptPacked = 0x0061D4;  // $93:E1D4: Skript des neuen Spiels in Slot $28FC
}  // namespace

std::vector<std::uint8_t> IntroScene::start_memory(bool save_present) {
    std::vector<std::uint8_t> mem(script::kWramSize, 0);
    constexpr std::uint16_t kTitleCameraX = 0x200, kTitleCameraSpeed = 0x10;
    const auto put = [&mem](std::uint16_t a, std::uint16_t v) {
        mem[a] = static_cast<std::uint8_t>(v);
        mem[a + 1u] = static_cast<std::uint8_t>(v >> 8);
    };
    if (!save_present) mem[script::kVarsA + (0x492 >> 3)] |= 1u << (0x492 & 7);
    for (const std::uint16_t a : {script::kCamX, script::kScrollX, script::kCamTargetX}) put(a, kTitleCameraX);
    put(script::kCamSpeed, kTitleCameraSpeed);
    return mem;
}

IntroScene::IntroScene(Bytes rom, RoomLookup rooms, evermore::span<const std::uint8_t> memory, const PpuState& before,
                       int load_frame, const FieldCarry* carry, const SaveSlot* slot)
    : ScriptMap(rom, std::move(rooms), memory, MapSnes(rom), load_frame - 1),
      demo_(!slot && script::demo_running(vm_)) {
    first_pass_frame_ = load_frame + 1;
    first_pass_tick_ = vm_.r32(script::kTick) + 1;
    // Bank $7F und Streaming-Puffer (Reste des Titels) aus carry, sonst aus dem Speicher (Abzug).
    FieldCarry first = carry ? *carry : carry_from_wram(vm_.mem);
    keep_previous_grid(first.bank7f);
    // Neues Spiel ($808CC1): Variablen und Slotliste, Figurenlisten ($8FB15D), Junge und Hund ($8F803C).
    script::new_game(vm_);
    vm_.set_op(0xAB, [this](script::Vm&) {  // $8CECB2: soft reset, the end of the demo ($93:D452)
        restarts_ = true;
        return false;
    });
    actors_.reset_new(vm_);
    new_party(vm_, actors_);
    if (slot) {
        restore_slot(*slot, vm_.mem);
        // Das neue Spiel behält drei Flags des Titels ($808CC1); das Laden nicht: im Orakel steht $22EA-$22EB danach
        // auf 0 (Abzug Prüfpunkt 22 von fight/load), und das Skript von Karte 81 nimmt davon einen anderen Zweig.
        vm_.mem[0x22EA] = vm_.mem[0x22EB] = 0;
        // Flag $4B0 (Bit 0, $237F) gilt nach dem Laden als gesetzt: die Kartenskripte setzen die Figuren dann an den
        // Ladeplatz der Karte, statt an den Ort des Kartenwechsels (Skript $95E71B, Mitschnitt fight/load/ops.txt).
        vm_.mem[script::kVarsA + (kJustLoadedFlag >> 3)] |= 1u << (kJustLoadedFlag & 7);
        // Der Titel hat das HUD angeschaltet ($8F86E6, $0B29 = 1 im Orakel vor und nach dem Lademenü); der Lader
        // zeichnet es.
        init_hud_boxes(vm_.mem);
        reset_hud(vm_.mem);
        slot_map_ = vm_.mem[script::kMap];
    }
    // Der Lader ruft das HUD ($8F8979): ist es an, zeichnet $8F87D4 die Kästen und wartet nach jedem ein Bild
    // (Mitschnitt Bild 2645 und 2646). Die Fläche $23FF der Zeilen 24-27 steht danach im Spiegel (MapSnes::new_game),
    // die Kästen nur im VRAM, bis der erste Durchlauf das HUD wieder abschaltet ($83) und die Fläche neu hochlädt.
    if (hud_pass(vm_.mem) == HudDraw::Draw)
        first_pass_frame_ += static_cast<int>(boy_hud(vm_.mem).on) + static_cast<int>(dog_hud(vm_.mem).on);
    // VRAM, OBJ-Farben und BG3 wie die Namenseingabe sie hinterlässt.
    out_.new_game(before);
    const int first_map = slot ? slot_map_ : kFirstMap;
    load_map(first_map, std::move(first), before.vram);
    if (slot) loader_hud();
    vm_.w16(script::kMainLoads, u16(vm_.r16(script::kMainLoads) + 1));  // $8EE4D6 nach dem Lader
    // Das Skript des neuen Spiels kommt in den ersten freien Slot ($28FC), das Kartenskript dahinter. Der Slot des
    // Titelskripts ($294B, schlafend bei $93:E753) bleibt belegt, steht aber nicht mehr in der Liste (Abzug von
    // Prüfpunkt 20 und erster Durchlauf im Mitschnitt).
    if (!slot) vm_.spawn(kStartScriptPacked);
    vm_.start_map(first_map);
    out_.apply_loader_output();
    compose();
}

void IntroScene::keep_previous_grid(evermore::span<const std::uint8_t> bank7f) {
    // Kollisionspuffer $7F:0000 der vorigen Karte mit ihrer Größe $08EE/$08F0: Raster (Wort je Zelle = Byteversatz
    // des Stempelsatzes), dahinter die Sätze zu 8 Byte mit dem Kollisionswort bei +4 (field_snes, load_bank7f). Hier
    // genügt jeder Satz im Abstand 8 ab dem Rest des Rasterendes, damit jeder Versatz einen Satz trifft.
    constexpr std::size_t kBank = 0x10000, kRecord = 8, kCollision = 4;
    if (bank7f.size() != kBank) return;
    GridBefore& g = grid_before_;
    g.width = vm_.r16(script::kMapCells);
    g.height = vm_.r16(script::kMapCells + 2u);
    const auto word = [&](std::size_t a) {
        return static_cast<std::uint16_t>(bank7f[a & 0xFFFF] | bank7f[(a + 1) & 0xFFFF] << 8);
    };
    const auto cells = static_cast<std::size_t>(g.width) * static_cast<std::size_t>(g.height);
    if (cells * 2 > kBank) return;
    g.cells.resize(cells);
    for (std::size_t i = 0; i < cells; ++i) g.cells[i] = word(2 * i);
    g.base = static_cast<int>((cells * 2) % kRecord);
    g.stamps.resize(kBank / kRecord);
    for (std::size_t k = 0; k < g.stamps.size(); ++k)
        g.stamps[k].collision = word(static_cast<std::size_t>(g.base) + kRecord * k + kCollision);
}

bool IntroScene::done() const {
    constexpr std::uint16_t kRetryByte = script::kVarsA + (0x499 >> 3);
    const bool retry = (vm_.mem[kRetryByte] & (1u << (0x499 & 7))) != 0;
    const int end = slot_map_ >= 0 ? slot_map_ : retry ? kRetryMap : 70;
    return map() == end && vm_.r16(script::kList) == 0 && !vm_.suspended();
}

}  // namespace evermore
