// Die spielbare Karte (game/field_stage) über ihren Rand hinaus, ab dem Orakel-Prüfpunkt 72 wie mit -start: der
// Ausgang von Karte 70 wechselt die Karte, auch wenn sie noch nicht gelesen ist; ohne die Karte bleibt die alte stehen;
// und eine Kopie läuft wie ihr Vorbild weiter, ohne die ganze Spielzeit nachzuspielen.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/game_data.h"
#include "game/teleport.h"
#include "game_support.h"
#include "gfx/ppu_dump.h"
#include "scene/actors.h"
#include "scene/hud.h"
#include "scene/pad.h"
#include "scene/player.h"
#include "scene/script_map.h"
#include "script/memory.h"
#include "script/vm.h"
#include "sprite/segments.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kStartMap = 70, kExitMap = 72;
// Trittauslöser des Ausgangs auf Karte 70 (Skript $9CD520, CHANGE_MAP nach Karte 72): Pixel x 688-720, y 672-688.
constexpr std::uint16_t kBelowExitX = 704, kBelowExitY = 696;
constexpr int kExitFrames = 600;

struct Start {
    std::vector<std::uint8_t> wram;
    PpuState base;
};

bool load_start(const std::string& rom_dir, Start& s) {
    const auto cp = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "72-erste-spielbare-karte";
    bool static_frame = false;
    std::string err;
    return evermore::test::read_file(cp / "wram.bin", s.wram) && s.wram.size() == script::kWramSize &&
           load_oracle_checkpoint(cp.wstring(), s.base, static_frame, err);
}

std::uint16_t held(Pad p) {
    return static_cast<std::uint16_t>(p);
}

void put_boy(std::vector<std::uint8_t>& wram, std::uint16_t x, std::uint16_t y) {
    write_u16(wram, script::kBoyEntity + 0x1A, x);
    write_u16(wram, script::kBoyEntity + 0x1C, y);
}

}  // namespace

EVERMORE_TEST_DATA(field_play_exit_changes_map) {
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM oder Prüfpunkt 72 fehlt");
    game::GameData data(std::move(rom), Sram{});
    put_boy(s.wram, kBelowExitX, kBelowExitY);
    write_u16(s.wram, actors::kNpcLimit, 0);
    game::FieldStage stage(data, *data.room(kStartMap), 0, s.wram, s.base);
    if (!stage.script_map()) return check(false, "Spiel auf Karte 70 ab Prüfpunkt 72");
    for (int i = 0; i < kExitFrames && stage.script_map()->map() == kStartMap; ++i) stage.step(held(Pad::Up));
    // Auf Karte 72 weiterlaufen (ihr Startskript endet an einem noch fehlenden Befehl).
    for (int i = 0; i < 120; ++i) stage.step(0);
    const ScriptMap& map = *stage.script_map();
    check(map.map() == kExitMap && &map.field().room() == data.room(kExitMap),
          evermore::format("der Ausgang führt auf Karte {} (jetzt {}) {}", kExitMap, map.map(), map.script().error));
    check(peek_u16(stage.wram(), actors::kNpcLimit) == 21, "the loader sets the figure limit of the spawners");

    // Ohne die Karte (hier verweigert der Nachschlag sie) bleibt Karte 70 stehen, die VM hält an.
    game::FieldStage before(data, *data.room(kStartMap), 0, s.wram, s.base);
    ScriptMap without(
        data.rom(), [&data](int m) { return m == kExitMap ? nullptr : data.room(m); }, before.wram(),
        before.script_map()->handover(), 0, data.ring_tables(), data.name_entry(), data.flight());
    for (int i = 0; i < kExitFrames && without.script().error.empty(); ++i) without.step(held(Pad::Up));
    for (int i = 0; i < 60; ++i) without.step(held(Pad::Up));
    check(!without.script().error.empty() && without.map() == kStartMap &&
              &without.field().room() == data.room(kStartMap),
          "ohne die Zielkarte bleibt Karte 70: " + without.script().error);
}

// Liste der Befehle, die das Feld ausführt, für tools/restumfang.py (opcodes.txt in out_dir, sonst neben dem
// Testprogramm).
EVERMORE_TEST_DATA(field_play_lists_its_opcodes) {
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM oder Prüfpunkt 72 fehlt");
    const game::GameData data(std::move(rom), Sram{});
    const game::FieldStage stage(data, *data.room(kStartMap), 0, s.wram, s.base);
    if (!stage.script_map()) return check(false, "Spiel auf Karte 70 ab Prüfpunkt 72");
    std::ofstream out(std::filesystem::path(evermore::test::out_dir()) / "opcodes.txt");
    for (int op = 0; op < 256; ++op)
        if (stage.script_map()->script().handles(static_cast<std::uint8_t>(op))) out << op << '\n';
    check(static_cast<bool>(out), "opcodes.txt geschrieben");
}

// A spell of a script that is not built is a gap with its number, the script does not stop.
EVERMORE_TEST_DATA(field_play_reports_spells_of_scripts) {
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM or checkpoint 72 is missing");
    const game::GameData data(std::move(rom), Sram{});
    const game::FieldStage stage(data, *data.room(kStartMap), 0, s.wram, s.base);
    if (!stage.script_map()) return check(false, "map 70 from checkpoint 72");
    const std::unique_ptr<ScriptMap> map = stage.script_map()->copy();
    if (!map) return check(false, "a copy of the map");
    const std::size_t before = map->actors().gaps().size();
    for (const std::uint16_t spell : {std::uint16_t{0x16}, std::uint16_t{0x2A}, std::uint16_t{0x16}})
        map->cast_spell({script::kBoyEntity, spell, 50, {script::kDogEntity}});
    const std::vector<std::string>& gaps = map->actors().gaps();
    check(gaps.size() == before + 2, "one gap for each spell");
    check(gaps.size() >= 2 && gaps[gaps.size() - 2].find("$16") != std::string::npos &&
              gaps.back().find("$2A") != std::string::npos,
          "the gaps name the spells");
    check(map->script().gap().empty(), "no script stops: " + map->script().gap());
}

// The enter script of map 24 gives Coleoptera colors of her own by leaving out the first seven palette families
// ($2437). Without her the map keeps the colors of Thraxx.
EVERMORE_TEST_DATA(field_play_script_changes_map_palettes) {
    constexpr int kThraxxMap = 24;
    constexpr std::size_t kThraxxBeaten = 0x2260, kColeopteraWaits = 0x22DC;  // flags $044 and $423
    constexpr std::size_t kBossRow = 3;
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM or checkpoint 72 is missing");
    const game::GameData data(std::move(rom), Sram{});
    const Room& room = *data.room(kThraxxMap);
    const game::FieldStage before(data, *data.room(kStartMap), 0, s.wram, s.base);
    s.wram[kThraxxBeaten] |= 1 << 4;
    for (const bool waits : {false, true}) {
        if (waits) s.wram[kColeopteraWaits] |= 1 << 3;
        const std::unique_ptr<game::FieldStage> stage = before.teleported(kThraxxMap, 184, 456, s.wram);
        if (!stage) return check(false, "map 24 playable");
        for (int i = 0; i < 120; ++i) stage->step(0);
        const auto& want = room.family_colors.at(kBossRow - 1 + (waits ? kRoomBgFamilies : 0));
        const auto* const shown = stage->ppu().cgram.begin() + 16 * kBossRow;
        check(std::equal(want.begin() + 1, want.end(), shown + 1),
              std::string(waits ? "Coleoptera" : "without her") + ": colors of her palette family");
    }
}

EVERMORE_TEST_DATA(field_play_clone_keeps_state) {
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM oder Prüfpunkt 72 fehlt");
    game::GameData data(std::move(rom), Sram{});
    game::FieldStage stage(data, *data.room(kStartMap), 0, s.wram, s.base);
    if (!stage.script_map()) return check(false, "Spiel auf Karte 70 ab Prüfpunkt 72");
    // Die Eingaben des Orakels bis zum Behälter (tools/field/movement_capture.py, Lauf "oracle"), dann sein Skript.
    const auto input = [](int f) {
        if (f >= 52 && f < 78) return held(Pad::Up);
        if (f >= 78 && f < 91) return held(Pad::Right);
        if (f >= 92 && f < 94) return held(Pad::B);
        return std::uint16_t{0};
    };
    constexpr int kFrames = 2000, kAfterClone = 90;
    std::size_t longest = 0;
    int bad = 0, copies = 0;
    for (int f = 0; f < kFrames; ++f) {
        stage.step(input(f));
        longest = std::max(longest, stage.replay_length());
        if (f % 397 != 396) continue;
        const std::unique_ptr<game::Scene> copy = stage.clone();
        auto original = stage.clone();  // zweite Kopie als Vergleich, damit der Lauf selbst ungestört bleibt
        for (int i = 1; i <= kAfterClone; ++i) {
            copy->step(input(f + i));
            original->step(input(f + i));
        }
        const auto& a = static_cast<const game::FieldStage&>(*copy);
        const auto& b = static_cast<const game::FieldStage&>(*original);
        ++copies;
        bad += !std::equal(a.wram().begin(), a.wram().end(), b.wram().begin(), b.wram().end()) ||
               a.ppu().vram != b.ppu().vram || a.ppu().oam != b.ppu().oam;
    }
    // Gegen das Vorbild selbst: die Kopie von jetzt und die Szene laufen gleich weiter.
    const std::unique_ptr<game::Scene> copy = stage.clone();
    for (int f = 0; f < kAfterClone; ++f) {
        stage.step(held(Pad::Left));
        copy->step(held(Pad::Left));
    }
    const auto& c = static_cast<const game::FieldStage&>(*copy);
    check(std::equal(c.wram().begin(), c.wram().end(), stage.wram().begin(), stage.wram().end()) &&
              c.ppu().vram == stage.ppu().vram && c.ppu().oam == stage.ppu().oam &&
              c.ppu().cgram == stage.ppu().cgram && c.frame() == stage.frame(),
          "die Kopie läuft wie die Szene weiter (Spielzustand und Bild)");
    check(copies > 0 && bad == 0, evermore::format("{} Kopien unterwegs untereinander gleich, {} nicht", copies, bad));
    check(longest < 2 * game::FieldStage::kSnapshotEvery,
          evermore::format("clone spielt höchstens {} Bilder nach (von {})", longest, kFrames));
}

// -godmode gilt auch, nachdem die Szene neu begonnen, nachgespielt oder aus einem Platz geladen wurde.
EVERMORE_TEST_DATA(field_play_god_mode_survives_restart) {
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM oder Prüfpunkt 72 fehlt");
    game::GameData data(std::move(rom), Sram{});
    game::Flow flow(data, std::make_unique<game::FieldStage>(data, *data.room(kStartMap), 0, s.wram, s.base));
    const auto immortal = [&flow] {
        const FieldActors* a = static_cast<const game::FieldStage&>(flow.scene()).actors();
        return a && a->god_mode;
    };
    const game::Snapshot before = flow.save();
    flow.set_god_mode(true);
    flow.restart_scene();
    check(immortal(), "nach dem Neustart der Szene");
    flow.replay({0, 0});
    check(immortal(), "nach dem Nachspielen");
    flow.load(before);
    check(immortal(), "nach dem Laden eines Stands ohne god mode");
}

namespace {

// A script at $938000 of a copy of the ROM, run on empty figure lists without a map.
struct SpawnScript {
    std::vector<std::uint8_t> rom;
    script::Vm vm;
    ActorEngine engine;
    SpawnScript(const std::vector<std::uint8_t>& original, std::initializer_list<std::uint8_t> code)
        : rom(with_code(original, code)), vm(rom), engine(rom) {
        engine.reset_new(vm);
        engine.reset_map(vm);
        install_actor_ops(vm, engine);
        vm.w16(actors::kSpawnField40, 0xFFFF);
    }
    void run() {
        vm.spawn(0);
        vm.tick();
    }
    std::uint16_t entry(int n, std::uint16_t word) const {
        return vm.r16(static_cast<std::uint32_t>(actors::kSpawnerFirst + n * actors::kSpawnerSize + word));
    }
    int filled() const {
        int n = 0;
        while (n < actors::kSpawnerTotal && entry(n, 0x0C) != 0) ++n;
        return n;
    }

private:
    static std::vector<std::uint8_t> with_code(std::vector<std::uint8_t> rom,
                                               std::initializer_list<std::uint8_t> code) {
        std::copy(code.begin(), code.end(), rom.begin() + (0x938000 & 0x3FFFFF));
        return rom;
    }
};

constexpr std::uint32_t kFigureBank = 0x8E0000, kLeash = 0x17;

std::uint16_t rom_word(const std::vector<std::uint8_t>& rom, std::uint32_t snes) {
    return peek_u16(rom, snes & 0x3FFFFF);
}

}  // namespace

// $C2 ($8CE0C4): type, x and y in tiles; one entry of the spawner list, no figure yet.
EVERMORE_TEST_DATA(field_play_c2_makes_a_spawner) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    constexpr std::uint8_t kType = 0x05;
    // $C2 type 5 at (29, 45) and (30, 46), then $2258 = 1.
    SpawnScript s(rom, {0xC2, kType, 29, 45, 0xC2, kType, 30, 46, 0x18, 0x00, 0x00, 0xB1, 0x00});
    s.vm.w16(actors::kLastNpc, 0x1234);
    s.run();
    const std::uint16_t record = rom_word(rom, actors::kNpcRecords + 2 * kType);
    check(s.vm.error.empty() && s.vm.r16(script::kVarsA) == 1, "three bytes read each: " + s.vm.error);
    check(s.filled() == 2 && s.vm.r16(actors::kSpawnerNext) == actors::kSpawnerFirst + 2 * actors::kSpawnerSize,
          evermore::format("{} entries", s.filled()));
    check(s.entry(0, 0x00) == record && s.entry(0, 0x02) == 232 && s.entry(0, 0x04) == 360 && s.entry(1, 0x02) == 240 &&
              s.entry(1, 0x04) == 368,
          "figure and place in pixels");
    check(s.entry(0, 0x06) == 0 && s.entry(0, 0x08) == 0 && s.entry(0, 0x0A) == 600 && s.entry(0, 0x0C) == 1,
          "no flags, no waiting time, 600 passes, one figure");
    check(s.entry(0, 0x0E) == rom_word(rom, kFigureBank + record + kLeash), "leash of the type");
    check(s.vm.r16(actors::kWaiting) == 0 && s.vm.r16(actors::kLastNpc) == 0x1234, "no figure made");
}

// The original drops spawner 61 with a note for its debug screen ($8FDE8C).
EVERMORE_TEST_DATA(field_play_c2_full_list) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    SpawnScript s(rom, {0xC2, 0x05, 29, 45, 0xC2, 0x05, 30, 46, 0x00});
    constexpr std::uint16_t kEnd = actors::kSpawnerFirst + actors::kSpawnerTotal * actors::kSpawnerSize;
    s.vm.w16(actors::kSpawnerNext, kEnd - actors::kSpawnerSize);
    s.vm.w16(kEnd, 0x5555);
    s.run();
    check(s.vm.error.empty() && s.entry(actors::kSpawnerTotal - 1, 0x02) == 232, "the last entry: " + s.vm.error);
    check(s.vm.r16(kEnd) == 0x5555 && s.vm.r16(actors::kSpawnerNext) == kEnd, "nothing written behind the list");
}

// $3C ($8CE0ED) and $A2 ($8CE09B) with bit 15 of the state bits: the same entry, with the other bits for the figure.
EVERMORE_TEST_DATA(field_play_state_bit_15_makes_a_spawner) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    // $3C table offset 10, bits $8020, (29, 45) tiles; $A2 the same with bits $8002, pixels ($84: word operand).
    SpawnScript s(rom, {0x3C, 0x0A, 0x00, 0x20, 0x80, 29,   45,                            //
                        0xA2, 0x0A, 0x00, 0x02, 0x80, 0x84, 0x21, 0x01, 0x84, 0x43, 0x01,  //
                        0x18, 0x00, 0x00, 0xB1, 0x00});
    s.vm.w16(actors::kLastNpc, 0x1234);
    s.vm.w16(actors::kSpawnField40, 0x00C8);
    s.vm.w16(actors::kSpawnWait, 0x0100);
    s.vm.w16(actors::kSpawnCount, 2);
    s.run();
    check(s.vm.error.empty() && s.vm.r16(script::kVarsA) == 1 && s.filled() == 2, "two entries: " + s.vm.error);
    const std::uint16_t record = rom_word(rom, actors::kNpcRecords + 10);
    check(s.entry(0, 0x00) == record && s.entry(0, 0x02) == 232 && s.entry(0, 0x04) == 360 && s.entry(0, 0x06) == 0x20,
          "$3C: figure, place and bits without bit 15");
    check(s.entry(1, 0x00) == record && s.entry(1, 0x02) == 0x121 && s.entry(1, 0x04) == 0x143 && s.entry(1, 0x06) == 2,
          "$A2: the place in pixels");
    check(s.entry(0, 0x0A) == 0x100 && s.entry(0, 0x0C) == 2 && s.entry(0, 0x0E) == 0xC8,
          "waiting time, number of figures and leash as a script has set them");
    check(s.vm.r16(actors::kWaiting) == 0 && s.vm.r16(actors::kLastNpc) == 0x1234, "no figure made");
}

// Enemy type $0A, the tar skull: bit 0 in +$07 of its record asks for a slot for its segments ($8FC458). There are ten.
EVERMORE_TEST_DATA(field_play_tar_skull_takes_a_slot) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    constexpr std::uint16_t kSegments = static_cast<std::uint16_t>(ActorWord::Segments);
    constexpr std::uint16_t kState = static_cast<std::uint16_t>(ActorWord::State);
    constexpr std::uint16_t kInView = 0x0100;
    constexpr int kSlots = (segments::kSlotEnd - segments::kSlotFirst) / segments::kSlotSize;
    SpawnScript s(rom, {0xBA, 0x0A, 10, 10, 0xBA, 0x0A, 12, 10, 0x00});
    s.vm.w16(actors::kActiveLimit, 0x20);
    s.vm.w16(segments::kSlotFirst + 2, 0x5555);
    s.run();
    const std::uint16_t second = s.vm.r16(actors::kLastNpc), first = s.vm.r16(segments::kSlotFirst);
    constexpr std::uint16_t kSecondSlot = segments::kSlotFirst + segments::kSlotSize;
    check(s.vm.error.empty() && first != 0 && first != second, "two figures made: " + s.vm.error);
    check((s.vm.r16(first + kState) & kInView) != 0 && s.vm.r16(first + kSegments) == segments::kSlotFirst &&
              s.vm.r16(kSecondSlot) == second && s.vm.r16(second + kSegments) == kSecondSlot,
          "both are in view, each with a slot of its own");
    check(s.vm.r16(segments::kSlotFirst + 2) == 0, "a new slot is empty");
    s.engine.release(s.vm, first);
    check(s.vm.r16(segments::kSlotFirst) == 0 && s.vm.r16(first + kSegments) == 0, "a removed figure frees its slot");

    SpawnScript full(rom, {0xBA, 0x0A, 10, 10, 0x00});
    full.vm.w16(actors::kActiveLimit, 0x20);
    for (int n = 0; n < kSlots; ++n) full.vm.w16(segments::kSlotFirst + n * segments::kSlotSize, 0x1234);
    full.run();
    const std::uint16_t hidden = full.vm.r16(actors::kLastNpc);
    check(full.vm.error.empty() && hidden != 0 && (full.vm.r16(hidden + kState) & kInView) == 0 &&
              full.vm.r16(actors::kWaiting) == hidden,
          "with all ten taken the figure waits unseen: " + full.vm.error);
}

namespace {

constexpr int kVerminatorSong = 17, kSewerAfterVictorySong = 57;
constexpr std::uint32_t kVerminatorLoop = 0x9B84B8;

std::uint32_t first_script_pc(Bytes memory) {
    const auto slot = peek_u16(memory, script::kList);
    return slot != 0 ? read_u24(memory, slot) : 0;
}

void finish_verminator_intro_walk(script::Vm& vm) {
    constexpr std::uint32_t kWaitBoy = 0x9B83C6, kWaitDog = 0x9B83CE;
    const auto pc = first_script_pc(vm.mem);
    if (pc != kWaitBoy && pc != kWaitDog) return;
    // The trigger-only warp omits the approach. Complete the scripted moves from this test start.
    constexpr std::uint16_t kPartner = script::kPlayer + 2;
    constexpr std::uint16_t kBoyDestination = 160, kDogDestination = 192, kDestinationY = 176;
    constexpr std::uint16_t kMoveDone = 0x10;
    const auto figure = vm.r16(pc == kWaitBoy ? script::kPlayer : kPartner);
    vm.w16(figure + script::kEntityX, pc == kWaitBoy ? kBoyDestination : kDogDestination);
    vm.w16(figure + script::kEntityY, kDestinationY);
    script::wake_slot(vm.mem, vm.r16(script::kList), kMoveDone);
}

void start_verminator_victory(script::Vm& vm) {
    constexpr std::uint16_t kVictoryEvent = 0x0200;
    const auto boss = vm.r16(script::kVarsB + 1);  // $9B8381 stores the loaded figure here.
    const auto slot = vm.start(vm.r16(boss + actors::w(ActorWord::NpcScript)), boss);
    if (slot != 0) vm.w16(slot + script::kSlotEvents, kVictoryEvent);
}

void check_verminator_status(const game::FieldStage& stage, int song, const char* phase) {
    constexpr std::uint16_t kFullVolume = 0xFF;
    const auto memory = stage.wram();
    check(stage.song() == song && peek_u16(memory, script::kMusicVolume) == kFullVolume,
          evermore::format("{}: expected cue at full volume", phase));
    check(boy_hud(memory).on && dog_hud(memory).on, evermore::format("{}: both health bars enabled", phase));
}

}  // namespace

EVERMORE_TEST_DATA(field_play_verminator_cue_cancels_fade) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return skip("Europe ROM missing");
    const auto base = game::new_game_stage(*data);
    if (!base) return check(false, "new game built");

    constexpr int kSewerMap = 94;
    constexpr std::uint16_t kTriggerX = 176, kTriggerY = 208;
    constexpr unsigned kKeepEntryPosition = 0x49D, kHideDog = 0x48, kHideBoy = 0x49;
    constexpr int kFrameLimit = 3600, kConfirmInterval = 4;
    const auto source = base->wram();
    std::vector<std::uint8_t> memory(source.begin(), source.end());
    // Start in the step trigger ($9B8366), using the entry branch that keeps the party's position.
    memory[script::kVarsA + kKeepEntryPosition / 8] |= 1u << (kKeepEntryPosition % 8);
    for (const unsigned flag : {kHideDog, kHideBoy})
        memory[script::kVarsA + flag / 8] &= static_cast<std::uint8_t>(~(1u << (flag % 8)));
    auto stage = base->teleported(kSewerMap, kTriggerX, kTriggerY, std::move(memory));
    if (!stage) return check(false, "sewer stage built");

    bool fight_started = false, dialogue_checked = false;
    stage->set_pass_seam([&fight_started, &stage](script::Vm& vm) {
        finish_verminator_intro_walk(vm);
        if (fight_started || first_script_pc(vm.mem) != kVerminatorLoop) return;
        check_verminator_status(*stage, kVerminatorSong, "Fight");
        fight_started = true;
        start_verminator_victory(vm);
    });
    const auto* map = stage->script_map();
    for (int i = 0; i < kFrameLimit; ++i) {
        stage->step(i % kConfirmInterval == 0 ? held(Pad::B) : 0);
        if (fight_started && stage->song() == kSewerAfterVictorySong && !stage->script_running()) break;
        if (dialogue_checked || !map->text_shown()) continue;
        dialogue_checked = true;
        check_verminator_status(*stage, kVerminatorSong, "Dialogue");
    }
    check(dialogue_checked && fight_started, "the dialogue and fight both ran");
    check(!stage->script_running(), "the victory script finished");
    check_verminator_status(*stage, kSewerAfterVictorySong, "After victory");
}
