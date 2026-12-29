// Menü der Plätze, Plätze als Datei mit Vorschaubild, verteiltes Nachspielen und Geschwindigkeitsstufen
// (engine/debug/slot_menu.h, engine/game/dev_slots.h, engine/game/replay.h). Die Fälle ohne Spieldaten laufen mit einer
// Zählszene statt einer echten Szene; Dateien entstehen nur in eigenen Ordnern neben dem Testprogramm (.local/bin im
// Arbeitsbaum), nie im gemeinsamen Temp-Ordner. Tasten kommen als Tastenzustand (FakeKeys), nie von der Tastatur.
#include "os_compat.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "debug/debug_keys.h"
#include "debug/debug_text.h"
#include "debug/overlay.h"
#include "debug/slot_menu.h"
#include "game/dev_slots.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/game.h"
#include "game/replay.h"
#include "game_support.h"
#include "gfx/image.h"
#include "gfx/ppu_render.h"
#include "scene/pad.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;
using evermore::test::same_ppu;
using evermore::test::tap;

namespace {

// Szene ohne Daten: zählt Bilder und mischt jede Eingabe in eine Prüfsumme (Reihenfolge zählt).
class CountScene final : public Scene {
public:
    std::uint64_t sum = 0;
    int count = 1;
    SceneKind kind() const override { return SceneKind::Field; }
    const char* name() const override { return "LOAD CONFIRM"; }  // längster Szenenname des Ablaufs
    int frame() const override { return count; }
    void step(std::uint16_t b) override {
        ++count;
        sum = sum * 1000003u + b + 1;
    }
    const PpuState& ppu() const override { return ppu_; }
    SceneInfo info() const override { return {70, false, 0, 0}; }
    int song() const override { return 0; }
    SceneExit exit() const override { return SceneExit::None; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<CountScene>(*this); }

private:
    PpuState ppu_;
};

// ROM-Kennungen der Tests (sonst SHA1 der geladenen ROM).
constexpr char kRomA[] = "rom-a";
constexpr char kRomB[] = "rom-b";

Snapshot snapshot_of(const CountScene& s, std::vector<std::uint16_t> inputs) {
    return {s.clone(), s.clone(), std::move(inputs), 0};
}  // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): unique_ptr besitzt

// Eigener Ordner neben dem Testprogramm, vorher leer.
std::filesystem::path own_dir(const std::string& name) {
    const auto dir = std::filesystem::path(evermore::test::exe_dir()) /
                     ("test-" + name + "-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return dir;
}

std::vector<std::uint16_t> some_inputs(std::size_t n) {
    std::vector<std::uint16_t> v(n);
    std::uint32_t x = 12345;
    for (auto& b : v) {
        x = x * 1103515245u + 12345u;
        b = static_cast<std::uint16_t>(x >> 16 & 0x0FF0);
    }
    return v;
}

// Entwicklertasten ohne Fenster: eine Taste drücken und im nächsten Durchlauf loslassen.
struct KeyPresser {
    debug::DebugInput in;
    debug::DebugState st;
    FakeKeys k;
    debug::DebugActions press(int vk) {
        k.down[static_cast<std::size_t>(vk)] = true;
        const auto a = in.update(k.query(), st);
        k.down[static_cast<std::size_t>(vk)] = false;
        in.update(k.query(), st);
        return a;
    }
};

// Kartenszene wie -room 49 mit Plätzen im Ordner dir; Nachspielen ein Logikbild je Durchlauf.
GameSetup field_setup(const std::filesystem::path& dir) {
    GameSetup setup;
    setup.devstate_dir = dir;
    setup.start = "room 49";
    setup.logic_hz = 50;
    setup.replay_budget_ms = 0;
    return setup;
}

std::unique_ptr<Game> field_game(const GameData& data, const GameSetup& setup) {
    return std::make_unique<Game>(data, std::make_unique<FieldStage>(*data.room(kPrologueMap), FieldStage::Start{}),
                                  setup);
}

// n Bilder rechts und runter rollen.
void walk(Game& game, FakeKeys& k, int n) {
    k.down[VK_RIGHT] = k.down[VK_DOWN] = true;
    for (int i = 0; i < n; ++i) game.update(k.query(), 1);
    k.down[VK_RIGHT] = k.down[VK_DOWN] = false;
}

int count_color(const Image& img, int x0, int y0, int w, int h, std::uint32_t argb) {
    int n = 0;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) n += img.at(x, y) == argb;
    return n;
}

}  // namespace

// The menu key on a key with a job of its own: opening and closing neither saves nor loads.
EVERMORE_TEST(game_menu_key_on_a_slot_key) {
    for (const int vk : {VK_F5, VK_F9}) {
        KeyPresser kp;
        kp.in.set_menu_key(vk);
        const auto opened = kp.press(vk);
        check(kp.st.menu && !opened.save && !opened.load, "opens, nothing else");
        const auto closed = kp.press(vk);
        check(!kp.st.menu && closed.menu_closed && !closed.save && !closed.load, "closes, nothing else");
    }
}

EVERMORE_TEST(game_slot_menu_keys) {
    KeyPresser kp;
    debug::DebugInput& in = kp.in;
    debug::DebugState& st = kp.st;
    FakeKeys& k = kp.k;
    const auto press = [&kp](int vk) { return kp.press(vk); };
    check(press(VK_F9).load && !press(VK_F5).load && press(VK_F5).save && !press(VK_F5).load,
          "ohne Menü: F9 lädt, F5 sichert");
    press(VK_ESCAPE);
    check(st.menu, "Esc öffnet das Menü");
    press('P');
    press(VK_F2);
    check(!st.paused && st.hidden_layers == 0, "im Menü wirken P und F2 nicht");
    check(press(VK_UP).save == false && st.slot == debug::kDevSlots, "hoch von Platz 1: Platz 9 (rundum)");
    press(VK_DOWN);
    check(st.slot == 1, "runter von Platz 9: Platz 1");
    press(VK_DOWN);
    press(VK_DOWN);
    check(st.slot == 3, "zweimal runter: Platz 3");
    press('7');
    check(st.slot == 7, "7 wählt Platz 7");
    check(press('S').save && press(VK_F5).save, "S und F5 sichern im Menü");
    check(press(VK_DELETE).remove && st.menu, "Entf löscht, das Menü bleibt offen");
    const auto load = press(VK_RETURN);
    check(load.load && load.menu_closed && !st.menu, "Enter lädt und schließt das Menü");
    press(VK_ESCAPE);
    const auto closed = press(VK_ESCAPE);
    check(!st.menu && closed.menu_closed && !closed.load, "Esc schließt das Menü ohne zu laden");
    // Eine Taste, die beim Öffnen schon unten ist, löst im Menü nichts aus (Flanken laufen in jedem Modus mit).
    k.down[VK_RETURN] = true;
    in.update(k.query(), st);
    press(VK_ESCAPE);
    check(st.menu && !in.update(k.query(), st).load, "Enter gehalten beim Öffnen: kein Laden");
    k.down[VK_RETURN] = false;
    press(VK_ESCAPE);
    check(!st.menu, "Esc schließt wieder");
}

EVERMORE_TEST(game_debug_keys_loading_and_speed) {
    KeyPresser kp;
    debug::DebugState& st = kp.st;
    const auto press = [&kp](int vk) { return kp.press(vk); };
    // Beim Nachspielen wirkt nur Esc (Abbruch).
    st.loading = true;
    check(!press(VK_F5).save && !press(VK_F10).load && press(VK_ESCAPE).cancel && !st.menu,
          "beim Laden: F5 und F10 nichts, Esc bricht ab");
    st.loading = false;
    // Geschwindigkeit mit + und - (auch Ziffernblock), Stufe bleibt an den Enden stehen.
    press(VK_OEM_PLUS);
    press(VK_ADD);
    check(st.speed == 4, "zweimal +: 4x");
    for (int i = 0; i < 5; ++i) press(VK_OEM_PLUS);
    check(st.speed == 16, "oben bleibt es bei 16x");
    press(VK_OEM_MINUS);
    press(VK_SUBTRACT);
    check(st.speed == 4, "zweimal -: 4x");
}

EVERMORE_TEST(game_dev_slots_store) {
    const auto dir = own_dir("devslots");
    const auto inputs = some_inputs(500);
    CountScene scene;
    for (const auto b : inputs) scene.step(b);
    const DevStateMeta meta{scene.name(), 70, scene.frame(), 50, "2026-12-06 14:03:12"};
    {
        DevSlots slots(dir, "room 49", kRomA);
        check(!slots.at(2).used() && slot_label(2, slots.at(2)) == "2 EMPTY", "leerer Platz: \"2 EMPTY\"");
        check(slots.save(2, snapshot_of(scene, inputs), meta, Image(128, 112, 0xFF336699u)) == SlotSave::Saved,
              "Platz 2 gesichert");
        const SlotRecord& r = slots.at(2);
        check(r.memory && r.file && slots.loadable(2) && r.ticks == inputs.size(), "im Speicher und als Datei");
        check(std::filesystem::exists(devstate_file(dir, 2)) && std::filesystem::exists(devstate_preview_file(dir, 2)),
              "slot2.txt und slot2.bmp nebeneinander");
        std::vector<std::uint16_t> back;
        check(slots.read_inputs(2, back) == SlotFile::Ok && back == inputs, "Eingaben aus der Datei gleich");
    }
    {
        // Neustart des Programms: Kopf und Vorschaubild aus den Dateien, kein Schnappschuss im Speicher.
        DevSlots again(dir, "room 49", kRomA);
        const SlotRecord& r = again.at(2);
        check(r.file && !r.memory && again.loadable(2) && r.meta.scene == "LOAD CONFIRM" && r.meta.map == 70 &&
                  r.meta.frame == 501 && r.meta.logic_hz == 50 && r.ticks == inputs.size() && r.rom == kRomA,
              "nach Neustart: Platz 2 aus der Datei mit Metadaten und ROM");
        check(r.preview.width == 128 && r.preview.height == 112 && r.preview.at(5, 5) == 0xFF336699u,
              "Vorschaubild aus slot2.bmp");
        const auto d = slot_details(r, "room 49", kRomA);
        check(d.size() == 4 && d[0] == "LOAD CONFIRM  MAP 70  FRAME 501" && d[1] == "TIME 0:10 (500 / 50 HZ)" &&
                  d[2] == "SAVED 2026-12-06 14:03:12" && d[3] == "FILE (LOAD REPLAYS)",
              "Angaben im Menü: " + (d.empty() ? std::string() : d[0] + " | " + d[1]));
        check(again.remove(2) == SlotErase::Erased && !again.at(2).used() &&
                  !std::filesystem::exists(devstate_file(dir, 2)) &&
                  !std::filesystem::exists(devstate_preview_file(dir, 2)),
              "Entf: Speicher, Datei und Vorschaubild weg");
        std::vector<std::uint16_t> back;
        check(again.remove(2) == SlotErase::Empty && again.read_inputs(2, back) == SlotFile::Missing,
              "leerer Platz: nichts zu löschen");
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_dev_slots_other_start_broken_memory) {
    const auto dir = own_dir("devslots-other");
    const auto inputs = some_inputs(20);
    CountScene scene;
    for (const auto b : inputs) scene.step(b);
    const DevStateMeta meta{scene.name(), 70, scene.frame(), 50, "2026-12-06 14:03:12"};
    {
        // Platz eines anderen Starts oder einer anderen ROM: sichtbar, aber nicht ladbar; kaputte Datei: Broken.
        DevSlots boot(dir, "boot", kRomA);
        boot.save(4, snapshot_of(scene, inputs), meta, Image());
        DevSlots room(dir, "room 49", kRomA);
        std::vector<std::uint16_t> back;
        check(room.at(4).used() && !room.loadable(4) && room.read_inputs(4, back) == SlotFile::OtherStart &&
                  slot_details(room.at(4), "room 49", kRomA).back() == "OTHER START: boot",
              "Platz eines anderen Starts: gezeigt, nicht geladen");
        DevSlots other_rom(dir, "boot", kRomB);
        check(other_rom.at(4).used() && !other_rom.loadable(4) &&
                  other_rom.read_inputs(4, back) == SlotFile::OtherRom &&
                  slot_details(other_rom.at(4), "boot", kRomB).back() == "OTHER ROM: rom-a",
              "Platz einer anderen ROM: gezeigt, nicht geladen");
        std::ofstream(devstate_file(dir, 5), std::ios::binary) << "re-evermore devstate 2\nstart room 49\nxyz\n";
        DevSlots broken(dir, "room 49", kRomA);
        check(!broken.at(5).used() && broken.read_inputs(5, back) == SlotFile::Broken, "kaputte Datei: Broken");
    }
    DevSlots memory_only({}, "boot", kRomA);
    std::vector<std::uint16_t> back;
    check(memory_only.save(1, snapshot_of(scene, inputs), meta, Image()) == SlotSave::Saved &&
              memory_only.at(1).memory && !memory_only.at(1).file &&
              memory_only.read_inputs(1, back) == SlotFile::Missing &&
              slot_details(memory_only.at(1), "boot", kRomA)[3] == "MEMORY ONLY",
          "ohne Ordner: nur im Speicher");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_dev_slots_failures) {
    const auto dir = own_dir("devslots-fail");
    CountScene scene;
    const DevStateMeta meta{scene.name(), 70, scene.frame(), 50, "2026-12-06 14:03:12"};
    DevSlots slots(dir, "boot", kRomA);
    // Über der Obergrenze: weder Speicher noch Datei (ließe sich nicht wieder laden).
    const std::vector<std::uint16_t> too_long(kMaxDevStateInputs + 1, 0);
    check(slots.save(1, snapshot_of(scene, too_long), meta, Image()) == SlotSave::TooLong && !slots.at(1).used() &&
              !std::filesystem::exists(devstate_file(dir, 1)),
          "mehr als kMaxDevStateInputs: nicht gesichert");
    // Platzdatei nicht schreibbar (ein Ordner sitzt auf der Nachbardatei): das alte Vorschaubild bleibt.
    check(slots.save(3, snapshot_of(scene, {1, 2}), meta, Image(4, 4, 0xFFFF0000u)) == SlotSave::Saved, "Platz 3");
    std::filesystem::path tmp = devstate_file(dir, 3);
    tmp += ".tmp";
    std::filesystem::create_directories(tmp);
    Image bmp;
    check(slots.save(3, snapshot_of(scene, {3}), meta, Image(4, 4, 0xFF0000FFu)) == SlotSave::NoFile &&
              load_bmp(devstate_preview_file(dir, 3).wstring(), bmp) && bmp.at(0, 0) == 0xFFFF0000u,
          "Datei nicht schreibbar: NoFile, das Vorschaubild der alten Datei bleibt");
    std::filesystem::remove(tmp);
#ifdef _WIN32  // nur dort scheitert das Löschen einer offenen Datei; unter POSIX geht es und die Datei lebt weiter
    // Löschen scheitert, solange die Datei offen ist (fopen teilt kein Löschen): der Platz bleibt belegt.
    FILE* open_file = nullptr;
    _wfopen_s(&open_file, devstate_file(dir, 3).c_str(), L"rb");
    const SlotErase blocked = slots.remove(3);
    if (open_file) std::fclose(open_file);
    check(open_file && blocked == SlotErase::Failed && slots.at(3).used(), "Datei offen: nicht gelöscht, Platz belegt");
#endif
    check(slots.remove(3) == SlotErase::Erased && !slots.at(3).used(), "danach löschbar");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_replay_in_portions) {
    // Am Stück und in Portionen nachgespielt ergibt dasselbe; jede Portion mindestens ein Schritt.
    const auto inputs = some_inputs(1000);
    CountScene whole;
    for (const auto b : inputs) whole.step(b);
    CountScene parts;
    Replay r(inputs);
    std::vector<int> sizes;
    int last_percent = -1;
    bool rising = true;
    for (int guard = 0; guard < 2000 && !r.done(); ++guard) {
        int n = 0;
        r.advance(
            [&](std::uint16_t b) {
                parts.step(b);
                ++n;
            },
            [&n] { return n >= 7; });
        sizes.push_back(n);
        rising = rising && r.percent() >= last_percent;
        last_percent = r.percent();
    }
    check(parts.sum == whole.sum && parts.count == whole.count, "Prüfsumme und Bildzahl wie am Stück");
    check(sizes.size() == 143 && *std::max_element(sizes.begin(), sizes.end()) == 7 && sizes.back() == 6,
          "1000 Eingaben in Portionen zu 7: 143 Portionen, die letzte mit 6");
    check(rising && last_percent == 100, "Fortschritt fällt nie und endet bei 100");
    Replay one(some_inputs(3));
    int steps = 0;
    one.advance([&steps](std::uint16_t) { ++steps; }, [] { return true; });
    check(steps == 1 && !one.done() && one.percent() == 33, "Budget sofort aus: trotzdem ein Schritt, 33 %");
    Replay empty(std::vector<std::uint16_t>{});
    check(empty.advance([](std::uint16_t) {}, [] { return false; }) && empty.percent() == 100,
          "leerer Platz: sofort fertig");
}

EVERMORE_TEST(game_slot_menu_draw) {
    for (const std::string& h : debug::slot_menu_help())
        check(static_cast<int>(h.size()) <= debug::kMenuLineChars, "Tastenzeile passt in die Breite: " + h);
    check(debug::kMenuLineChars * debug::kCellWidth * debug::kMenuScale + 4 <= 256, "31 Zeichen doppelt: 252 Pixel");
    // Längste Zeile links: ">" + Bezeichnung, neben dem Vorschaubild (128 Pixel) und zwei Rändern.
    check((1 + static_cast<int>(kSlotLabelChars)) * debug::kCellWidth * debug::kMenuScale <= 256 - 128 - 6,
          "Platzzeilen passen neben das Vorschaubild");
    for (const char* name : {"BOOT", "NAME ENTRY", "LOAD MENU", "LOAD CONFIRM", "INTRO", "FIELD"}) {
        SlotRecord r;
        r.file = true;
        r.meta.scene = name;
        check(slot_label(9, r).size() <= kSlotLabelChars, std::string("Bezeichnung ungekürzt: 9 ") + name);
    }
    for (const std::string& l : debug::help_lines())
        check(static_cast<int>(l.size()) * debug::kCellWidth <= 256, "Hilfezeile der Einblendung passt: " + l);

    constexpr std::uint32_t kGrey = 0xFF808080u, kRed = 0xFFFF0000u;
    const Image preview(128, 112, kRed);
    debug::SlotMenuView v;
    for (int s = 1; s <= debug::kDevSlots; ++s)
        v.rows[static_cast<std::size_t>(s - 1)] = {std::to_string(s) + (s == 3 ? " FIELD" : " EMPTY"), s == 3, true};
    v.selected = 3;
    v.details = {"FIELD  MAP 49  FRAME 3407", "TIME 0:10 (500 / 50 HZ)"};
    v.preview = &preview;
    Image img(256, 224, kGrey);
    debug::draw_slot_menu(img, v);
    check(count_color(img, 126, 20, 128, 112, kRed) == 128 * 112, "Vorschaubild rechts oben in halber Größe");
    check(count_color(img, 0, 0, 256, 224, kGrey) == 0, "das ganze Bild abgedunkelt");
    check(count_color(img, 0, 20 + 2 * 12, 120, 12, 0xFFFFD040u) > 40, "gewählte Zeile gelb");

    Image bar(256, 224, kGrey);
    debug::draw_progress(bar, "LOADING SLOT 3", 50);
    int yellow = 0;
    for (int x = 0; x < 256; ++x) yellow += bar.at(x, 112 + 5) == 0xFFFFD040u;
    check(yellow == 80, "Balken bei 50 %: halbe Breite gelb, ist " + std::to_string(yellow));

    Image toast(256, 224, kGrey);
    debug::draw_message(toast, "SAVED SLOT 3");
    check(count_color(toast, 0, 0, 120, 20, 0xFFFFD040u) > 40 && toast.at(255, 223) == kGrey,
          "Meldung ohne Einblendung: oben links, Rest unverändert");
    debug::OverlayInfo info;
    info.speed = 4;
    const auto lines = debug::overlay_lines(info);
    check(lines.size() > 5 && lines[5].rfind("RUN 4X", 0) == 0, "Einblendung zeigt die Stufe: " + lines[5]);
    info.fast = true;
    check(debug::overlay_lines(info)[5].rfind("FAST 8X", 0) == 0, "Tab mit Stufe 4x: FAST 8X");
}

EVERMORE_TEST(game_bmp_roundtrip_and_texts) {
    const auto dir = own_dir("bmp");
    std::filesystem::create_directories(dir);
    Image img(5, 3);  // ungerade Breite: Zeilen mit Füllbytes
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 5; ++x)
            img.at(x, y) = 0xFF000000u | static_cast<std::uint32_t>(x * 40 << 16 | y * 80 << 8 | 7);
    const auto file = (dir / "a.bmp").wstring();
    Image back;
    check(
        save_bmp(img, file) && load_bmp(file, back) && back.width == 5 && back.height == 3 && back.pixels == img.pixels,
        "BMP geschrieben und gleich zurückgelesen");
    {
        std::vector<std::uint8_t> bytes;
        evermore::test::read_file(dir / "a.bmp", bytes);
        bytes.resize(bytes.size() - 4);
        std::ofstream(dir / "b.bmp", std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    Image keep(1, 1, 0xFF123456u);
    check(!load_bmp((dir / "b.bmp").wstring(), keep) && keep.width == 1 && keep.at(0, 0) == 0xFF123456u,
          "abgeschnittene Datei abgelehnt, Bild unverändert");
    check(!load_bmp((dir / "fehlt.bmp").wstring(), keep), "fehlende Datei: false");
    Image four(4, 2, 0xFF000000u);
    four.at(0, 0) = 0xFFFFFFFFu;
    four.at(1, 0) = 0xFFFFFFFFu;
    const Image half = half_size(four);
    check(half.width == 2 && half.height == 1 && half.at(0, 0) == 0xFF7F7F7Fu && half.at(1, 0) == 0xFF000000u,
          "halbe Größe: 2x2 gemittelt");
    check(play_time_text(0, 50) == "0:00" && play_time_text(75 * 50, 50) == "1:15" &&
              play_time_text(3661 * 60, 60) == "1:01:01" && play_time_text(100, 0) == "?",
          "Spielzeit aus Takten und Hz");
    check(local_time_text().size() == 19, "Zeitpunkt JJJJ-MM-TT hh:mm:ss: " + local_time_text());
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST_DATA(game_slot_menu_in_game) {
    // Menü und Plätze im echten Ablauf (Kartenszene wie -room 49), unsichtbar und ohne Ton.
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const auto dir = own_dir("devslots-game");
    const auto game = field_game(*data, field_setup(dir));
    FakeKeys k;
    walk(*game, k, 30);
    tap(*game, k, VK_ESCAPE);
    const int at = game->flow().scene().frame();
    const PpuState before = game->flow().scene().ppu();
    k.down[VK_RIGHT] = true;
    for (int i = 0; i < 5; ++i) game->update(k.query(), 1);
    k.down[VK_RIGHT] = false;
    check(
        game->debug_state().menu && game->flow().scene().frame() == at && same_ppu(game->flow().scene().ppu(), before),
        "Menü offen: das Spiel steht, Pfeiltasten gehen nicht ans Spiel");
    tap(*game, k, VK_DOWN);
    tap(*game, k, 'S');
    check(game->debug_state().slot == 2 && game->message() == "SAVED SLOT 2" && game->slots().at(2).file &&
              std::filesystem::exists(devstate_file(dir, 2)) && std::filesystem::exists(devstate_preview_file(dir, 2)),
          "runter, S: Platz 2 mit Datei und Vorschaubild, Meldung " + game->message());
    check(game->picture().pixels != render(game->flow().scene().ppu()).pixels, "Menü im Bild");
    const PpuState saved = game->flow().scene().ppu();
    const auto saved_ticks = game->flow().ticks();
    // Enter lädt und schließt; das gehaltene Enter (START) kommt danach nicht beim Spiel an, neue Tasten schon.
    k.down[VK_RETURN] = true;
    game->update(k.query(), 0);
    game->update(k.query(), 1);
    check(!game->debug_state().menu && game->flow().inputs().back() == 0,
          "Enter gehalten nach dem Schließen: kein START");
    k.down[VK_RIGHT] = true;
    game->update(k.query(), 1);
    k.down[VK_RIGHT] = k.down[VK_RETURN] = false;
    check(game->flow().inputs().back() == static_cast<std::uint16_t>(Pad::Right),
          "neu gedrückt: Rechts geht ans Spiel");
    check(game->message_visible(), "Meldung ohne Einblendung sichtbar");
    game->update(k.query(), 2 * 50);
    check(!game->message_visible(), "nach zwei Sekunden Takt nicht mehr");
    // F9 lädt sofort aus dem Speicher; + verdoppelt das Tempo.
    tap(*game, k, VK_F9);
    check(same_ppu(game->flow().scene().ppu(), saved) && game->flow().ticks() == saved_ticks, "F9: Stand von Platz 2");
    tap(*game, k, VK_OEM_PLUS);
    const int f0 = game->flow().scene().frame();
    game->update(k.query(), 1);
    check(game->debug_state().speed == 2 && game->flow().scene().frame() == f0 + 2, "Stufe 2x: zwei Bilder je Takt");
    // Enter auf einem leeren Platz: das Menü bleibt offen und zeigt die Meldung.
    tap(*game, k, VK_ESCAPE);
    tap(*game, k, '5');
    tap(*game, k, VK_RETURN);
    check(game->debug_state().menu && game->message() == "SLOT 5 EMPTY" && game->flow().ticks() > saved_ticks,
          "Enter auf leerem Platz: Menü bleibt offen, Stand unverändert");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST_DATA(game_slot_load_from_file) {
    // Neustart des Programms: der Platz liegt nur als Datei vor, Laden spielt über viele Durchläufe nach.
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const auto dir = own_dir("devslots-file");
    FakeKeys k;
    PpuState saved;
    std::size_t saved_ticks = 0;
    {
        const auto first = field_game(*data, field_setup(dir));
        walk(*first, k, 30);
        tap(*first, k, '2');
        tap(*first, k, VK_F5);
        saved = first->flow().scene().ppu();
        saved_ticks = first->flow().ticks();
    }
    const auto fresh = field_game(*data, field_setup(dir));
    check(fresh->slots().at(2).file && !fresh->slots().at(2).memory && fresh->slots().at(2).preview.width == 128,
          "nach Neustart: Platz 2 aus der Datei mit Vorschaubild");
    tap(*fresh, k, '2');
    tap(*fresh, k, VK_F9);
    check(fresh->loading() && fresh->flow().ticks() == 0, "F9: Laden aus der Datei beginnt, der Ablauf bleibt");
    check(fresh->picture().pixels != render(fresh->flow().scene().ppu()).pixels, "Ladeanzeige im Bild");
    tap(*fresh, k, VK_ESCAPE);
    check(!fresh->loading() && fresh->flow().ticks() == 0 && fresh->message() == "LOAD SLOT 2 CANCELLED",
          "Esc bricht das Laden ab, Stand unverändert");
    k.down[VK_RIGHT] = true;
    fresh->update(k.query(), 1);
    k.down[VK_RIGHT] = false;
    check(fresh->flow().inputs().back() == 0, "nach dem Abbruch wie nach dem Laden: gehaltene Pad-Tasten gesperrt");
    tap(*fresh, k, VK_F9);
    int rounds = 0, last = -1;
    bool rising = true;
    k.down[VK_RIGHT] = true;  // Eingaben beim Laden zählen nicht
    for (; rounds < 1000 && fresh->loading(); ++rounds) {
        fresh->update(k.query(), 1);
        rising = rising && fresh->load_percent() >= last;
        last = fresh->load_percent();
    }
    k.down[VK_RIGHT] = false;
    check(!fresh->loading() && rounds > 10 && rising, "verteilt über " + std::to_string(rounds) + " Durchläufe");
    check(same_ppu(fresh->flow().scene().ppu(), saved) && fresh->flow().ticks() == saved_ticks &&
              fresh->message() == "LOADED SLOT 2 FROM FILE" && fresh->slots().at(2).memory,
          "nachgespielt: derselbe PpuState wie beim Sichern, danach auch im Speicher");
    tap(*fresh, k, VK_ESCAPE);
    tap(*fresh, k, VK_DELETE);
    tap(*fresh, k, VK_ESCAPE);
    check(!fresh->slots().at(2).used() && !std::filesystem::exists(devstate_file(dir, 2)) &&
              fresh->message() == "ERASED SLOT 2",
          "Menü, Entf: Platz 2 gelöscht");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_devstate_dir) {
    std::error_code ec;
    // Das Testprogramm liegt nach tools/build.py in <arbeitsbaum>/.local/bin: dann .local/devstates daneben.
    const std::filesystem::path exe = evermore::test::exe_dir();
    const auto found = devstate_dir(exe);
    if (exe.parent_path().filename() == ".local")
        check(found == exe.parent_path() / "devstates", "Ordner der Plätze im Arbeitsbaum: " + found.string());
    // Ein .local ohne .git daneben (wie ~/.local im Benutzerprofil) zählt nicht als Arbeitsbaum.
    // The temp folder may itself lie in a work tree (TMPDIR), so the expected result is the one without this folder.
    const std::filesystem::path temp = std::filesystem::temp_directory_path();
    const std::filesystem::path fake = temp / ("re-evermore-test-devstate-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(fake / ".local", ec);
    std::filesystem::create_directories(fake / "bin", ec);
    const auto outside = devstate_dir(fake / "bin");
    check(outside == devstate_dir(temp) && outside != fake / ".local" / "devstates",
          ".local without .git is passed over: " + outside.string());
    const auto fallback = devstate_dir("/no-work-tree");
    check(fallback.filename() == "devstates" && fallback.parent_path().filename() == "re-evermore",
          "no work tree: re-evermore/devstates in the user's folder: " + fallback.string());
    std::filesystem::create_directories(fake / ".git", ec);
    check(devstate_dir(fake / "bin") == fake / ".local" / "devstates", "mit .git: .local/devstates im Arbeitsbaum");
    std::filesystem::remove_all(fake, ec);
}

#ifdef __linux__
// Outside a work tree the slots are below the XDG data folder, not below the macOS one.
EVERMORE_TEST(devstate_dir_follows_xdg_on_linux) {
    const char* const old = std::getenv("XDG_DATA_HOME");
    const std::string before = old ? old : "";
    SetEnvironmentVariableA("XDG_DATA_HOME", "/xdg");
    check(devstate_dir("/no-work-tree") == "/xdg/re-evermore/devstates", "below $XDG_DATA_HOME");
    SetEnvironmentVariableA("XDG_DATA_HOME", "relative");
    const std::filesystem::path home = std::getenv("HOME");
    check(devstate_dir("/no-work-tree") == home / ".local/share/re-evermore/devstates",
          "without an absolute $XDG_DATA_HOME below ~/.local/share");
    SetEnvironmentVariableA("XDG_DATA_HOME", old ? before.c_str() : nullptr);
}
#endif
