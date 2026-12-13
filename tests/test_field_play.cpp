// Die spielbare Karte (game/field_stage) über ihren Rand hinaus, ab dem Orakel-Prüfpunkt 72 wie mit -start: der
// Ausgang von Karte 70 wechselt die Karte, auch wenn sie noch nicht gelesen ist; ohne die Karte bleibt die alte stehen;
// und eine Kopie läuft wie ihr Vorbild weiter, ohne die ganze Spielzeit nachzuspielen.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "scene/pad.h"
#include "scene/player.h"
#include "scene/script_map.h"
#include "script/memory.h"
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
    game::FieldStage stage(data, *data.room(kStartMap), 0, s.wram, s.base);
    if (!stage.script_map()) return check(false, "Spiel auf Karte 70 ab Prüfpunkt 72");
    for (int i = 0; i < kExitFrames && stage.script_map()->map() == kStartMap; ++i) stage.step(held(Pad::Up));
    // Auf Karte 72 weiterlaufen (ihr Startskript endet an einem noch fehlenden Befehl).
    for (int i = 0; i < 120; ++i) stage.step(0);
    const ScriptMap& map = *stage.script_map();
    check(map.map() == kExitMap && &map.field().room() == data.room(kExitMap),
          evermore::format("der Ausgang führt auf Karte {} (jetzt {}) {}", kExitMap, map.map(), map.script().error));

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

// Liste der Befehle, die das Feld ausführt, für tools/restumfang.py (opcodes.txt neben dem Testprogramm).
EVERMORE_TEST_DATA(field_play_lists_its_opcodes) {
    Start s;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty() || !load_start(rom_dir, s)) return skip("ROM oder Prüfpunkt 72 fehlt");
    const game::GameData data(std::move(rom), Sram{});
    const game::FieldStage stage(data, *data.room(kStartMap), 0, s.wram, s.base);
    if (!stage.script_map()) return check(false, "Spiel auf Karte 70 ab Prüfpunkt 72");
    std::ofstream out(std::filesystem::path(evermore::test::exe_dir()) / "opcodes.txt");
    for (int op = 0; op < 256; ++op)
        if (stage.script_map()->script().handles(static_cast<std::uint8_t>(op))) out << op << '\n';
    check(static_cast<bool>(out), "opcodes.txt geschrieben");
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
