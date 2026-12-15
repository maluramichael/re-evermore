// Szenenablauf, Eingabe, Entwicklertasten und Schnappschüsse (engine/game, engine/debug). Alles unsichtbar: das
// Fenster ist ein Testfenster mit visible = false, Tasten kommen als Fensternachrichten an genau dieses Fenster
// (HANDBUCH.md Abschnitt 22), der Ablauf läuft ohne Echtzeit und ohne Ton.
#include "os_compat.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "debug/debug_keys.h"
#include "debug/debug_text.h"
#include "debug/overlay.h"
#include "game/checkpoint.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/input.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game/replay.h"
#include "game_support.h"
#include "gfx/ppu.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "options.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "post_keys.h"
#include "rom/rom_check.h"
#include "save/sram.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;
using evermore::test::game_data;
using evermore::test::same_ppu;
using evermore::test::skip;
using evermore::test::tap;

namespace {

// START im Titel als Testkanal -keys: in Schritt step gedrückt, so lange wie in den Mesen-Läufen (tests/support.h).
std::string start_keys(int step) {
    return evermore::format("{}:Enter:{}", step, evermore::test::kStartHeldSteps);
}

// Der Ablauf gegen den Slice-Lauf, ohne Ruckler (docs/plan.md): zwei Stellen, an denen das Original ein Bild mehr
// braucht als der Ablauf. Nach START (Schritt kSliceStartStep) kommt der erste Tonbefehl ($28 F0) im Port-Mitschnitt
// in Bild 2155, im Ablauf in 2154; die Helligkeit blendet dagegen Bild für Bild wie im Original aus
// (tests/test_e2e.cpp, Takt BOOT). Vor der Namenseingabe zeigt das Original zwei schwarze Bilder (trace.csv: INIDISP
// $8F in 2171 und 2172, BG-Modus 4 ab 2173), der Ablauf eins.
constexpr int kSliceStartSoundLag = 1;
constexpr int kSliceNameEntryLag = 1;

constexpr std::uint16_t bits(Pad p) {
    return static_cast<std::uint16_t>(p);
}

Window hidden_window() {
    WindowOptions o;
    o.visible = false;
    o.client_w = kSnesWidth;
    o.client_h = kSnesHeight;
    return Window(o);
}

void run_until(Game& game, const debug::KeyDown& keys, int frame, int limit = 6000) {
    for (int i = 0; i < limit && game.flow().scene().frame() < frame; ++i) game.update(keys, 1);
}

}  // namespace

namespace {
// Szene ohne Bild, nur mit Ton-Kommandos (für SoundForward).
class SoundScene final : public Scene {
public:
    std::vector<game::SoundCommand> list;
    SceneKind kind() const override { return SceneKind::Intro; }
    const char* name() const override { return "SOUND"; }
    int frame() const override { return 0; }
    void step(std::uint16_t) override {}
    const PpuState& ppu() const override { return ppu_; }
    SceneInfo info() const override { return {}; }
    int song() const override { return 0; }
    evermore::span<const game::SoundCommand> sounds() const override { return list; }
    SceneExit exit() const override { return SceneExit::None; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<SoundScene>(*this); }

private:
    PpuState ppu_;
};
}  // namespace

EVERMORE_TEST(game_sound_forward) {
    SoundScene s;
    std::vector<int> sent;
    const auto send = [&sent](const game::SoundCommand& c) { sent.push_back(c.cmd); };
    SoundForward f;
    s.list = {{1, 0x30}, {1, 0x04}};
    f.sync(s, false, send);
    check(sent == std::vector<int>{0x30, 0x04}, "neue Szene im Spieltakt: alle Kommandos");
    s.list.push_back({2, 0x28});
    f.sync(s, false, send);
    check(sent.size() == 3 && sent.back() == 0x28, "danach nur die neuen");
    s.list = {{1, 0x30}, {1, 0x04}, {2, 0x28}, {3, 0x1A}};  // geladener Stand an derselben Adresse
    f.sync(s, true, send);
    check(sent.size() == 3, "nach Laden oder Nachspielen gelten die vorhandenen als geschickt");
    s.list.push_back({4, 0x1C});
    f.sync(s, false, send);
    check(sent.size() == 4 && sent.back() == 0x1C, "und danach geht es mit den neuen weiter");
}

EVERMORE_TEST(game_logic_steps) {
    check(logic_steps(false, false, false, 1, 1) == 1, "laufend: so viele Bilder wie fällig");
    check(logic_steps(false, false, false, 1, 0) == 0, "laufend, nichts fällig: kein Bild");
    check(logic_steps(true, false, false, 1, 3) == 0, "Pause: kein Bild");
    check(logic_steps(true, true, false, 1, 0) == 1, "Pause mit Punkt: genau ein Bild, auch ohne fälligen Takt");
    check(logic_steps(false, false, true, 1, 2) == 2 * kFastForward, "Tab: das kFastForward-fache");
    check(logic_steps(true, false, true, 1, 2) == 0, "Pause schlägt schnellen Vorlauf");
    // Geschwindigkeitsstufen (+ und -): das speed-fache; Tab mindestens kFastForward, schneller bleibt schneller.
    for (const int speed : debug::kSpeeds)
        check(logic_steps(false, false, false, speed, 3) == 3 * speed, "Stufe " + std::to_string(speed) + "x");
    check(logic_steps(false, false, true, 2, 1) == kFastForward, "Stufe 2x mit Tab: kFastForward");
    check(logic_steps(false, false, true, 16, 1) == 16, "Stufe 16x mit Tab: 16");
    check(logic_steps(true, false, false, 16, 3) == 0 && logic_steps(true, true, false, 16, 0) == 1,
          "Pause und Einzelbild gelten auch mit Stufe 16x");
    check(debug::faster(1) == 2 && debug::faster(8) == 16 && debug::faster(16) == 16, "+ geht 1, 2, ... 16 und bleibt");
    check(debug::slower(16) == 8 && debug::slower(2) == 1 && debug::slower(1) == 1, "- geht zurück bis 1 und bleibt");
}

EVERMORE_TEST(game_frame_clock) {
    // Echte Uhr, aber nur Schranken, die auf einem belasteten Rechner halten: nach 300 ms Warten mit 60 Hz sind
    // mindestens 4 Takte fällig, ausgegeben werden höchstens kMaxCatchUp; der Rückstand ist danach verworfen.
    FrameClock clock(kDefaultLogicHz);
    check(clock.due() == 0, "sofort nach dem Anlegen: nichts fällig");
    check(clock.ms_to_next() <= 1000.0 / kDefaultLogicHz + 1, "nächster Takt höchstens ein Takt entfernt");
    Sleep(300);
    check(clock.due() == kMaxCatchUp, "nach 300 ms: genau kMaxCatchUp Takte (Aufholgrenze)");
    check(clock.due() == 0, "Rückstand verworfen: danach nichts mehr fällig");
    FrameClock pal(kPalLogicHz);
    Sleep(70);
    const int n = pal.due();
    check(n >= 3 && n <= kMaxCatchUp, "50 Hz: nach 70 ms 3 oder mehr Takte, ist " + std::to_string(n));
}

EVERMORE_TEST(game_key_map) {
    check(key_code("Up") == VK_UP && key_code("enter") == VK_RETURN && key_code("k") == 'K' && key_code("F3") == VK_F3,
          "Tastennamen: Up, enter, k, F3");
    check(key_code("Hyper") < 0 && key_code("F13") < 0, "unbekannte Namen: -1");
    check(pad_from_name("Start") == Pad::Start && !pad_from_name("turbo"), "Pad-Namen der ini");
    KeyMap m = KeyMap::defaults();
    FakeKeys k;
    k.down[VK_RETURN] = k.down[VK_UP] = k.down['S'] = k.down['W'] = true;
    check(m.buttons(k.query()) == (Pad::Start | Pad::Up | Pad::B | Pad::X),
          "Vorgabe: Enter START, Pfeil hoch, S = B, W = X");
    std::string err;
    check(m.bind(Pad::B, "Space, X", err) && m.keys(Pad::B) == std::vector<int>{VK_SPACE, 'X'}, "Belegung ändern");
    check(!m.bind(Pad::A, "Nope", err) && !err.empty() && m.keys(Pad::A) == std::vector<int>{'D'},
          "unbekannter Name: Fehler, Belegung bleibt");
    for (const int vk : {static_cast<int>('P'), VK_TAB, VK_OEM_PERIOD, VK_F1, VK_F5, VK_F9, VK_F10, VK_ESCAPE,
                         VK_DELETE, VK_OEM_PLUS, VK_OEM_MINUS, VK_ADD, VK_SUBTRACT, static_cast<int>('1')}) {
        FakeKeys only;
        only.down[static_cast<std::size_t>(vk)] = true;
        check(KeyMap::defaults().buttons(only.query()) == 0, "Entwicklertaste " + std::to_string(vk) + " ohne Pad");
    }
}

EVERMORE_TEST(game_key_script_through_window) {
    // Testkanal -keys: Nachrichten an das versteckte Fenster, gelesen über Window::key_down wie echte Tasten.
    std::string err;
    auto script = KeyScript::parse("5:Enter:2,6:Right", err);
    check(script.has_value() && err.empty(), "-keys \"5:Enter:2,6:Right\" gelesen");
    check(!KeyScript::parse("5:Turbo", err) && !err.empty(), "unbekannte Taste ist ein Fehler");
    check(!KeyScript::parse("x:Enter", err), "Bildnummer muss eine Zahl sein");
    if (!script) return;
    Window w = hidden_window();
    const KeyMap m = KeyMap::defaults();
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    std::vector<std::uint16_t> seen;
    for (int frame = 4; frame <= 8; ++frame) {
        script->send(evermore::test::post_to(w), frame);
        seen.push_back(m.buttons(keys));
    }
    check(seen == std::vector<std::uint16_t>{0, bits(Pad::Start), Pad::Start | Pad::Right, 0, 0},
          "Enter in Bild 5 und 6, Rechts in Bild 6, danach los");
    check(script->done() && !IsWindowVisible(w.hwnd()), "alles gesendet, Fenster unsichtbar");
    // F10 schickt die Tastatur als Systemtaste (WM_SYSKEYDOWN); der Testkanal genauso, das Fenster setzt die Taste
    // und gibt sie nicht an DefWindowProc (dort öffnete F10 die Menüleiste und hielte die Schleife an).
#ifdef _WIN32
    check(is_plain_f10(VK_F10, 1) && !is_plain_f10(VK_F10, 1 << 29) && !is_plain_f10(VK_F4, 1 << 29),
          "F10 ohne Alt bleibt beim Fenster, Alt+F10 und Alt+F4 gehen an DefWindowProc");
#endif
    auto f10 = KeyScript::parse("10:F10:2", err);
    if (!f10) return check(false, "-keys 10:F10:2 gelesen: " + err);
    f10->send(evermore::test::post_to(w), 10);
    const bool down = w.key_down(VK_F10);
    f10->send(evermore::test::post_to(w), 12);
    check(down && !w.key_down(VK_F10), "F10 über den Testkanal: unten in Bild 10, ab Bild 12 wieder oben");
    check(key_code("plus") == VK_OEM_PLUS && key_code("minus") == VK_OEM_MINUS && key_code("F10") == VK_F10,
          "Tastennamen plus, minus und F10");
}

EVERMORE_TEST(game_debug_keys) {
    debug::DebugInput in;
    debug::DebugState st;
    FakeKeys k;
    auto press = [&](int vk) {
        k.down[static_cast<std::size_t>(vk)] = true;
        return in.update(k.query(), st);
    };
    press(VK_F1);
    check(st.overlay, "F1 schaltet die Einblendung an");
    in.update(k.query(), st);
    check(st.overlay, "gehalten schaltet sie nicht wieder aus");
    k.down[VK_F1] = false;
    in.update(k.query(), st);
    press('P');
    check(st.paused, "P: Pause");
    press(VK_F2);
    press(VK_F6);
    check(st.hidden_layers == (debug::kLayerBg1 | debug::kLayerObj), "F2 blendet BG1 aus, F6 die Figuren");
    press('7');
    check(st.slot == 7, "7 wählt Platz 7");
    const auto a = press(VK_OEM_PERIOD);
    check(a.step && !a.save, "Punkt: ein Bild weiter");
    check(press(VK_TAB).fast, "Tab gehalten: schneller Vorlauf");
    check(!press(VK_MENU).fast, "Tab mit Alt (Alt+Tab): kein Vorlauf");
}

EVERMORE_TEST(game_overlay_draws_into_picture) {
    check(debug::glyph_bits('A') != debug::glyph_bits('B') && debug::glyph_bits('a') == debug::glyph_bits('A'),
          "Schrift: Zeichen verschieden, klein wie groß");
    debug::OverlayInfo info;
    info.frame = 2173;
    info.scene = "NAME ENTRY";
    info.map = 49;
    info.has_camera = true;
    info.camera_x = 120;
    info.camera_y = 8;
    info.logic_hz = 60;
    const auto lines = debug::overlay_lines(info);
    check(lines.size() >= 5 && lines[0].find("2173") != std::string::npos && lines[1] == "SCENE NAME ENTRY" &&
              lines[3] == "CAM 120,8",
          "Zeilen: Bild, Szene, Kamera");
    Image img(256, 224, 0xFF808080u);
    debug::draw_overlay(img, info);
    int white = 0;
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 60; ++x) white += img.at(x, y) == 0xFFFFFFFFu;
    check(white > 50 && img.at(255, 223) == 0xFF808080u, "Text oben links, der Rest des Bildes unverändert");
}

EVERMORE_TEST(game_devstate_file_roundtrip) {
    const std::filesystem::path dir = std::filesystem::path(evermore::test::exe_dir()) / "test-devstates";
    const std::vector<std::uint16_t> inputs = {0, 0, 0, bits(Pad::Start), bits(Pad::Start), 0, Pad::Up | Pad::B, 0};
    const auto file = devstate_file(dir, 3);
    DevState saved;
    saved.start = "checkpoint 23-x";
    saved.rom = "0123456789abcdef0123456789abcdef01234567";
    saved.meta = {"NAME ENTRY", 49, 2287, 50, "2026-12-06 14:03:12"};
    saved.inputs = inputs;
    check(save_devstate(file, saved), "Platz als Datei geschrieben");
    DevState back;
    check(load_devstate(file, back) && back.version == 3 && back.start == "checkpoint 23-x" && back.inputs == inputs &&
              back.ticks == inputs.size() && back.rom == saved.rom,
          "zurückgelesen: Version 3, Start, ROM und Eingaben gleich");
    DevState big = saved;
    big.inputs.assign(kMaxDevStateInputs + 1, 0);
    check(!save_devstate(file, big) && load_devstate(file, back) && back.ticks == inputs.size(),
          "über der Obergrenze: nicht geschrieben, die alte Datei bleibt");
    check(back.meta.scene == "NAME ENTRY" && back.meta.map == 49 && back.meta.frame == 2287 &&
              back.meta.logic_hz == 50 && back.meta.saved == "2026-12-06 14:03:12",
          "Metadaten: Szene mit Leerzeichen, Karte, Bild, Takt, Zeitpunkt");
    DevState head;
    check(load_devstate_header(file, head) && head.inputs.empty() && head.ticks == inputs.size() &&
              head.meta.scene == "NAME ENTRY",
          "nur der Kopf: Metadaten und Zahl der Eingaben, ohne die Eingaben");
    check(!load_devstate(devstate_file(dir, 9), back), "fehlende Datei: false");
    check(remove_devstate(dir, 3) && !std::filesystem::exists(file), "Platz gelöscht");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_devstate_versions_and_broken) {
    const std::filesystem::path dir = std::filesystem::path(evermore::test::exe_dir()) / "test-devstates-broken";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto file = devstate_file(dir, 3);
    // Version 1 (vor den Metadaten) bleibt lesbar, Angaben unbekannt.
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "re-evermore devstate 1\nstart boot\ninputs 4\n3 0\n1 1000\n";
    }
    DevState v1;
    check(load_devstate(file, v1) && v1.version == 1 && v1.start == "boot" &&
              v1.inputs == std::vector<std::uint16_t>{0, 0, 0, 0x1000} && v1.meta.scene.empty() &&
              v1.meta.logic_hz == 0 && v1.rom == kEuropeRomSha1,
          "Version 1 gelesen: Start und Eingaben, Metadaten leer, ROM die Europa-Fassung");
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "re-evermore devstate 2\nstart boot\nscene FIELD\ninputs 1\n1 0\n";
    }
    DevState v2;
    check(load_devstate(file, v2) && v2.version == 2 && v2.meta.scene == "FIELD" && v2.rom == kEuropeRomSha1,
          "Version 2 ohne rom: Europa-Fassung (bis dahin die einzige, die die Engine annahm)");
    // Defekte Plätze: falsche Kennung, zu lange Läufe (auch solche, die size_t überlaufen ließen), Müll, Bits über 16.
    const std::string broken[] = {
        "kein devstate\nstart boot\ninputs 1\n1 0\n",
        "re-evermore devstate 1\nstart boot\ninputs 3\n2 0\n2 0\n",
        "re-evermore devstate 1\nstart boot\ninputs 3\n18446744073709551615 0\n",
        "re-evermore devstate 1\nstart boot\ninputs 2\n1 0\nxyz\n",
        "re-evermore devstate 1\nstart boot\ninputs 1\n1 1ffff\n",
        "re-evermore devstate 1\nstart boot\ninputs 99999999\n",
        "re-evermore devstate 1\nstart boot\nscene FIELD\ninputs 1\n1 0\n",  // Metadaten erst ab Version 2
        "re-evermore devstate 2\nstart boot\nmap neun\ninputs 1\n1 0\n",
        "re-evermore devstate 2\nstart boot\nfarbe blau\ninputs 1\n1 0\n",
        "re-evermore devstate 2\nscene FIELD\ninputs 1\n1 0\n",          // ohne start
        "re-evermore devstate 4\nstart boot\ninputs 1\n1 0\n",           // unbekannte Version
        "re-evermore devstate 2\nstart boot\nrom abc\ninputs 1\n1 0\n",  // rom erst ab Version 3
        "re-evermore devstate 1\nstart boot\ninputs 2\n0 0\n2 0\n",      // Lauf der Länge 0
        "re-evermore devstate 3\nstart boot\ninputs 1\n1 0\n1 0\n",      // mehr Zeilen als Eingaben
        "re-evermore devstate 3\nstart boot\nscene " + std::string(600, 'x') + "\ninputs 1\n1 0\n",  // zu lange Zeile
    };
    for (std::size_t k = 0; k < std::size(broken); ++k) {
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << broken[k];
        }
        DevState back;
        back.start = "unverändert";
        back.inputs = {1};
        check(!load_devstate(file, back) && back.start == "unverändert" && back.inputs == std::vector<std::uint16_t>{1},
              "defekter Platz " + std::to_string(k + 1) + " abgelehnt, Ausgabe unverändert");
    }
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_devstate_limit_and_load_time) {
    const std::filesystem::path dir = std::filesystem::path(evermore::test::exe_dir()) / "test-devstates-limit";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto file = devstate_file(dir, 1);
    // Die Obergrenze beim Lesen ist die des Nachspielens: ein Platz mit genau so vielen Eingaben ist gültig.
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "re-evermore devstate 2\nstart boot\ninputs " << kMaxDevStateInputs << "\n"
            << kMaxDevStateInputs << " 0\n";
    }
    DevState limit;
    check(load_devstate(file, limit) && limit.ticks == kMaxDevStateInputs, "Platz an der Obergrenze lesbar");
    // Schlimmster Fall fürs Lesen: jede Eingabe ein eigener Lauf (2 Mio Zeilen). Das Laden liest die Datei auf einmal
    // im Spieltakt; die Dauer steht im Protokoll (Grundlage: unter 50 ms bleibt das Lesen am Stück).
    DevState worst;
    worst.start = "boot";
    worst.inputs.resize(kMaxDevStateInputs);
    for (std::size_t i = 0; i < worst.inputs.size(); ++i)
        worst.inputs[i] = static_cast<std::uint16_t>(i & 1 ? 0x10 : 0);
    check(save_devstate(file, worst), "2 Mio Läufe geschrieben");
    DevState back;
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = load_devstate(file, back);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("     Lesen: 2 Mio Läufe (%llu Byte) in %.0f ms\n", file_bytes(file).value_or(0), ms);
    check(ok && back.inputs == worst.inputs, "2 Mio Läufe gelesen und gleich");
    // Im Spieltakt in Portionen (game/game.h): hier je 100000 Zeilen, dasselbe Ergebnis.
    DevStateReader reader;
    int portions = 0;
    auto status = reader.open(file) ? DevStateReader::Status::Reading : DevStateReader::Status::Broken;
    bool rising = true;
    for (int last = -1; portions < 100 && status == DevStateReader::Status::Reading; ++portions) {
        int n = 0;
        status = reader.advance([&n] { return ++n >= 100000; });
        rising = rising && reader.percent() > last;
        last = reader.percent();
    }
    check(status == DevStateReader::Status::Done && portions == 20 && rising && reader.take().inputs == worst.inputs,
          "in 20 Portionen gelesen, gleich wie am Stück (" + std::to_string(portions) + ")");
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_devstate_dir) {
    std::error_code ec;
    // Das Testprogramm liegt nach tools/build.ps1 in <arbeitsbaum>/.local/bin: dann .local/devstates daneben.
    const std::filesystem::path exe = evermore::test::exe_dir();
    const auto found = devstate_dir(exe);
    if (exe.parent_path().filename() == ".local")
        check(found == exe.parent_path() / "devstates", "Ordner der Plätze im Arbeitsbaum: " + found.string());
    // Ein .local ohne .git daneben (wie ~/.local im Benutzerprofil) zählt nicht als Arbeitsbaum.
    // Außerhalb des Repos (sonst fände die Suche dessen .local): eigener Unterordner im Temp-Ordner.
    const std::filesystem::path fake =
        std::filesystem::temp_directory_path() / ("re-evermore-test-devstate-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(fake / ".local", ec);
    std::filesystem::create_directories(fake / "bin", ec);
    const auto outside = devstate_dir(fake / "bin");
    check(outside.parent_path().filename() == "re-evermore" && outside.parent_path().parent_path() != fake,
          ".local ohne .git: LOCALAPPDATA/re-evermore/devstates, ist " + outside.string());
    std::filesystem::create_directories(fake / ".git", ec);
    check(devstate_dir(fake / "bin") == fake / ".local" / "devstates", "mit .git: .local/devstates im Arbeitsbaum");
    std::filesystem::remove_all(fake, ec);
}

EVERMORE_TEST(game_options_switches) {
    check(!parse_options({}).room && parse_options({}).logic_hz == 60, "Vorgaben: ohne -room Einschalten, 60 Hz");
    const Options o = parse_options({L"-rom", L"x.sfc", L"-hz", L"50", L"-start", L"name-junge", L"-sram", L"a.srm",
                                     L"-keys", L"2153:Enter", L"-room", L"49"});
    check(o.error.empty() && o.logic_hz == 50 && o.start == "name-junge" && o.sram == L"a.srm" &&
              o.keys == "2153:Enter" && o.room == 49,
          "-hz 50 -start -sram -keys -room gelesen");
    check(!parse_options({L"-rom", L"x.sfc", L"-hz", L"55"}).error.empty(), "-hz nur 50 oder 60");
    check(!parse_options({L"-start", L"x"}).error.empty(), "-start ohne -rom ist ein Fehler");
    check(!parse_options({L"-keys", L"1:Enter"}).error.empty() && !parse_options({L"-sram", L"a.srm"}).error.empty(),
          "-keys und -sram ohne -rom sind Fehler");
    check(!parse_options({L"-quit", L"nan"}).error.empty() && !parse_options({L"-quit", L"-1"}).error.empty(),
          "-quit nan und -quit -1 abgelehnt");
}

namespace {

// Befehle der Titelszene an den Ton gegen den Port-Mitschnitt desselben Laufs (START in Schritt kSliceStartStep),
// im Takt des Originals: der Ablauf baut keine Ruckler nach (docs/plan.md), ein Befehl eines Takts kommt darum um
// genau die Bilder früher, die das Original bis zu diesem Takt verloren hat. Die zählt bis START nmi.txt des
// Titelorakels (Bild F, Takt t: F - t wächst um jeden verlorenen Takt; Befehle eines Takts tragen das Bild vor dem,
// das ihn zeigt); danach zählt der Tastendruck mit kSliceStartSoundLag.
void check_title_sounds(const std::string& rom_dir, const std::vector<SoundCommand>& title_sounds) {
    const auto ports = evermore::test::load_port_commands(rom_dir + "/../apu/slice/ports.txt", 380, 2173);
    if (ports.empty()) return skip("kein Port-Mitschnitt unter " + rom_dir + "/../apu/slice");
    const auto clock =
        evermore::test::PassClock::from_nmi(evermore::test::load_nmi(rom_dir + "/../title/oracle/nmi.txt"));
    if (clock.empty()) return skip("kein nmi.txt unter " + rom_dir + "/../title/oracle");
    const auto lost_before = [&](int frame) {  // verlorene Bilder bis zum Takt, dessen Befehle Bild frame tragen
        if (frame > evermore::test::kSliceStartStep) return kSliceStartSoundLag;  // START und Ausblenden: per Taste
        return clock.lost(frame + 1);
    };
    bool same = title_sounds.size() == ports.size();
    std::string text;
    for (std::size_t i = 0; i < title_sounds.size(); ++i) {
        const SoundCommand& c = title_sounds[i];
        text += evermore::format(" {}:{:02X}", c.frame, c.cmd);
        if (i >= ports.size()) continue;
        const SoundCommand& p = ports[i];
        same = same && c.cmd == p.cmd && c.p0 == p.p0 && c.p1 == p.p1 && c.frame == p.frame - lost_before(p.frame);
    }
    check(same, std::to_string(title_sounds.size()) + " Tonbefehle der Titelszene wie im Mitschnitt (" +
                    std::to_string(ports.size()) + "), Bilder um die verlorenen Takte früher, Ausblenden $28 F0..10 " +
                    "im Mitschnitt in Bild 2155-2169:" + text);
}

}  // namespace

EVERMORE_TEST_DATA(game_skip_intro) {
    // Einstellung "Intro überspringen": Logo und Titelaufbau laufen ohne Bild bis "Press START", der Vorspann bis Karte
    // 70. Der Stand ist genau der, den der Ablauf ohne Überspringen mit leeren Tasten erreicht (gleiche Logikbilder).
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    GameSetup setup;
    setup.skip_intro = true;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    const Scene& title = game.flow().scene();
    check(title.kind() == SceneKind::Boot && title.frame() == kTitlePressStartFrame,
          "Einschalten: gleich beim Titel mit Press START, ist Bild " + std::to_string(title.frame()));
    Flow plain(*data, std::make_unique<BootStage>(*data));
    while (plain.scene().frame() < kTitlePressStartFrame) plain.step(0);
    check(same_ppu(title.ppu(), plain.scene().ppu()), "Titelbild gleich dem ohne Überspringen");
    check(game.flow().ticks() == plain.ticks(), "dieselben Logikbilder gespielt, nur ohne Echtzeit");

    // Vorspann: START im Titel, Name, START. Der Vorspann wird beim Eintritt übersprungen und endet auf Karte 70.
    Window w = hidden_window();
    std::string err;
    auto script = KeyScript::parse(start_keys(evermore::test::kSliceStartStep) + ",2300:Up,2310:S,2320:Enter", err);
    if (!script) return check(false, "-keys gelesen: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Field; ++i) game.update(keys, 1);
    const Scene& field = game.flow().scene();
    check(field.kind() == SceneKind::Field && field.info().map == kIntroEndMap,
          "nach der Namenseingabe gleich auf Karte 70 (Vorspann übersprungen)");
    check(field.frame() < 20000 && field.frame() > 18000, "Bild der Karte wie nach dem ganzen Vorspann (ca. 18460)");
}

EVERMORE_TEST_DATA(game_esc_skips_film) {
    // Esc überspringt einen laufenden Film auch mit der Einstellung aus und öffnet dort nicht das Menü; im Titel
    // danach (Press START) öffnet Esc wieder das Menü.
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    GameSetup setup;  // skip_intro aus
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    FakeKeys keys;
    const debug::KeyDown q = keys.query();
    for (int i = 0; i < 100; ++i) game.update(q, 1);
    check(game.flow().scene().frame() < 200, "ohne Einstellung: Logo läuft in Echtzeit");
    evermore::test::tap(game, keys, VK_ESCAPE);
    check(game.flow().scene().frame() == kTitlePressStartFrame, "Esc im Logo: Film übersprungen");
    check(!game.debug_state().menu, "Esc hat das Menü nicht geöffnet");
    evermore::test::tap(game, keys, VK_ESCAPE);
    check(game.debug_state().menu, "Esc beim Titel (kein Film mehr): Menü der Plätze");
}

EVERMORE_TEST_DATA(game_flow_logo_to_intro) {
    // Ganzer Ablauf unsichtbar: START über den Testkanal an das versteckte Fenster, dann in der Namenseingabe
    // ein Zeichen (hoch, B) und START, weiter in den Vorspann (Karte 49, scene/intro.h).
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    Window w = hidden_window();
    std::vector<std::pair<int, int>> songs;  // Bild, Lied
    evermore::test::SoundLog sound;
    GameSetup setup;
    Game* game_ptr = nullptr;
    sound.on_song = [&](int song) { songs.emplace_back(game_ptr ? game_ptr->flow().scene().frame() : 1, song); };
    setup.sound = &sound;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    game_ptr = &game;
    std::string err;
    // START wie im Slice-Orakel (Port-Mitschnitt apu/slice und trace.csv sind dieser Lauf).
    auto script = KeyScript::parse(start_keys(evermore::test::kSliceStartStep) + ",2300:Up,2310:S,2320:Enter", err);
    if (!script) return check(false, "-keys gelesen: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    int name_first = 0;
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Intro; ++i) {
        game.update(keys, 1);
        if (!name_first && game.flow().scene().kind() == SceneKind::NameEntry) name_first = game.flow().scene().frame();
    }
    check(name_first == 2173 - kSliceNameEntryLag,
          "Namenseingabe im Takt des Orakels (dort ab Bild 2173), ist " + std::to_string(name_first));
    const Scene& intro = game.flow().scene();
    const int intro_first = intro.frame();
    check(intro.kind() == SceneKind::Intro && intro.info().map == kPrologueMap,
          "danach der Vorspann auf Karte 49, ab Bild " + std::to_string(intro_first));
    // Lader 28 Bilder (wie im Orakel 2619 bis 2646), Lied laden 86 Bilder, dann setzt SET_BRIGHTNESS die Kamera.
    run_until(game, keys, intro_first + 200);
    check(game.flow().scene().info().camera_x == kPrologueCameraX &&
              game.flow().scene().info().camera_y == kPrologueCameraY,
          "Kamera aus dem Skript auf (120, 8)");
    // Der Vorspann endet regulär (IntroScene::done): Karte 70 bekommt seine Übergabe (FieldStage::after_script), nicht
    // den Rückfall des Ablaufs, und der Spieler steuert den Jungen.
    for (int i = 0; i < 20000 && game.flow().scene().kind() == SceneKind::Intro; ++i) game.update(keys, 1);
    const auto* field = dynamic_cast<const FieldStage*>(&game.flow().scene());
    check(field && field->info().map == kIntroEndMap && field->handed_over() && field->actors(),
          "nach dem Vorspann Karte 70 mit seiner Übergabe und Spielerfigur, ab Bild " +
              std::to_string(game.flow().scene().frame()));
    // Das Ausblenden des Titels schaltet die Musik ab (im Port-Mitschnitt $1A in Bild 2169, Lied aus ab 2171), die
    // Namenseingabe startet ihr Lied selbst (trace.csv: Lied 22 ab 2187); beides im Takt des Orakels.
    const std::vector<std::pair<int, int>> want = {
        {1, 0}, {422, 1}, {2171 - kSliceStartSoundLag, 0}, {2187 - kSliceNameEntryLag, 22}};
    check(
        songs.size() >= 5 && std::vector(songs.begin(), songs.begin() + 4) == want && songs[4].second == 29,
        "Lieder: still, Titel ab 422, aus nach dem Ausblenden, Namenseingabe, dann Lied 29 im Vorspann:" + [&] {
            std::string t;
            for (const auto& [f, song] : songs) t += " " + std::to_string(song) + "@" + std::to_string(f);
            return t;
        }());
    check(!IsWindowVisible(w.hwnd()), "Fenster blieb unsichtbar");
    while (!sound.commands.empty() && sound.commands.back().frame >= 2173) sound.commands.pop_back();  // bis Namen
    check_title_sounds(rom_dir, sound.commands);
}

EVERMORE_TEST_DATA(game_flow_load_menu_new_game) {
    // Mit gültigem Spielstand führt START ins Lademenü; dreimal hoch auf "New Game", B: Namenseingabe.
    Sram sram;
    try {
        sram = load_sram(evermore::test::rom_file(rom_dir, "../save/menu_a.srm"));
    } catch (const std::runtime_error&) {
        return skip(rom_dir + "/../save/menu_a.srm fehlt");
    }
    const auto data = game_data(rom_dir, sram);
    if (!data) return check(false, "Europa-ROM geladen");
    check(data->any_save(), "menu_a.srm hat gültige Plätze");
    Flow flow(*data, std::make_unique<BootStage>(*data));
    std::vector<SceneKind> kinds = {flow.scene().kind()};
    for (int i = 0; i < 3000 && flow.scene().frame() < 2400; ++i) {
        const int f = flow.scene().frame();
        std::uint16_t b = 0;
        if (f >= evermore::test::kSceneRunStartStep &&
            f < evermore::test::kSceneRunStartStep + evermore::test::kStartHeldSteps)
            b = static_cast<std::uint16_t>(Pad::Start);
        if (f == 2300 || f == 2310 || f == 2320) b = static_cast<std::uint16_t>(Pad::Up);
        if (f == 2330) b = static_cast<std::uint16_t>(Pad::B);
        flow.step(b);
        if (flow.scene().kind() != kinds.back()) kinds.push_back(flow.scene().kind());
    }
    check(kinds == std::vector<SceneKind>{SceneKind::Boot, SceneKind::LoadSelect, SceneKind::NameEntry},
          "Titel, Lademenü, Namenseingabe");
}

EVERMORE_TEST_DATA(game_pause_step_and_snapshot) {
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    Game game(*data, std::make_unique<BootStage>(*data), GameSetup{});
    FakeKeys k;
    run_until(game, k.query(), 600);
    const int at = game.flow().scene().frame();
    tap(game, k, 'P');
    for (int i = 0; i < 5; ++i) game.update(k.query(), 1);
    check(game.flow().scene().frame() == at && game.debug_state().paused, "Pause: Bildnummer steht");
    tap(game, k, VK_OEM_PERIOD);
    check(game.flow().scene().frame() == at + 1, "Punkt: genau ein Bild weiter");
    tap(game, k, 'P');
    game.update(k.query(), 1);
    check(game.flow().scene().frame() == at + 2, "weiter nach der Pause");

    // Schnappschuss in Platz 3 (Titel mit Kamerafahrt: jedes Bild ändert Register und Tilemaps).
    tap(game, k, '3');
    tap(game, k, VK_F5);
    const PpuState saved = game.flow().scene().ppu();
    const int saved_frame = game.flow().scene().frame();
    run_until(game, k.query(), saved_frame + 50);
    check(!same_ppu(game.flow().scene().ppu(), saved), "50 Bilder später ist der PpuState ein anderer");
    tap(game, k, VK_F9);
    check(game.flow().scene().frame() == saved_frame && same_ppu(game.flow().scene().ppu(), saved),
          "F9: PpuState byte-gleich zum Zeitpunkt des Speicherns (Bild " + std::to_string(saved_frame) + ")");
    check(game.message() == "LOADED SLOT 3", "Meldung: " + game.message());
    tap(game, k, '4');
    tap(game, k, VK_F9);
    check(game.message() == "SLOT 4 EMPTY" && game.flow().scene().frame() == saved_frame, "leerer Platz lädt nichts");
    tap(game, k, VK_F8);
    check(game.flow().scene().frame() == 1 && game.flow().ticks() == 0, "F8: Szene von vorn (Logo ab Bild 1)");

    // Ebenen ausblenden wirkt nur im Bild, nicht im PpuState.
    run_until(game, k.query(), 1300);
    const PpuState before = game.flow().scene().ppu();
    const Image all = game.picture();
    tap(game, k, VK_F2);
    tap(game, k, VK_F3);
    const Image hidden = game.picture();
    check(same_ppu(before, game.flow().scene().ppu()) && hidden.pixels != all.pixels,
          "F2/F3: Bild ohne BG1/BG2, PpuState unverändert");
}

EVERMORE_TEST_DATA(game_field_snapshot_replay) {
    // Kartenszene direkt (wie -room): rollen, sichern, weiter rollen, laden; dazu das Nachspielen aus den Eingaben
    // (Weg der Platz-Dateien) bis zum selben Stand.
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const Room& room = *data->room(kPrologueMap);
    Game game(*data, std::make_unique<FieldStage>(room, FieldStage::Start{}), GameSetup{});
    FakeKeys k;
    k.down[VK_RIGHT] = k.down[VK_DOWN] = true;
    for (int i = 0; i < 30; ++i) game.update(k.query(), 1);
    k.down[VK_RIGHT] = k.down[VK_DOWN] = false;
    tap(game, k, VK_F5);
    const PpuState saved = game.flow().scene().ppu();
    const auto inputs = game.flow().inputs();
    const int max_y = std::max(0, room.height * 16 - kSnesHeight);
    check(game.flow().scene().info().camera_x == 60 && game.flow().scene().info().camera_y == std::min(60, max_y),
          "30 Bilder rechts und runter: Kamera (60, 60), unten begrenzt auf die Karte");
    k.down['S'] = k.down[VK_RIGHT] = true;  // mit B schneller
    for (int i = 0; i < 20; ++i) game.update(k.query(), 1);
    k.down['S'] = k.down[VK_RIGHT] = false;
    check(!same_ppu(game.flow().scene().ppu(), saved), "weiter gerollt: anderer PpuState");
    tap(game, k, VK_F9);
    check(same_ppu(game.flow().scene().ppu(), saved), "geladen: PpuState byte-gleich");
    Flow replayed(*data, std::make_unique<FieldStage>(room, FieldStage::Start{}));
    replayed.replay(inputs);
    check(same_ppu(replayed.scene().ppu(), saved), "nachgespielt aus den Eingaben: derselbe PpuState");
    // Verteilt über mehrere Durchläufe (Laden aus Dateien, game/replay.h): Portionen zu drei Bildern, dasselbe Ziel.
    Flow chunked(*data, replayed.origin().clone());
    Replay r(inputs);
    int portions = 0;
    for (int guard = 0; guard < 1000 && !r.done(); ++guard, ++portions) {
        int n = 0;
        r.advance([&chunked](std::uint16_t b) { chunked.step(b); }, [&n] { return ++n >= 3; });
    }
    check(
        portions == static_cast<int>((inputs.size() + 2) / 3) && same_ppu(chunked.scene().ppu(), saved) &&
            chunked.ticks() == inputs.size(),
        "in Portionen zu drei Bildern nachgespielt: derselbe PpuState nach " + std::to_string(portions) + " Portionen");
    // Zeitbedarf des Nachspielens (Grundlage des Zeitbudgets beim Laden aus Dateien, GameSetup::replay_budget_ms).
    const auto t0 = std::chrono::steady_clock::now();
    replayed.replay(std::vector<std::uint16_t>(3000, 0));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("     Nachspielen: 3000 Kartenbilder in %.0f ms\n", ms);
}

EVERMORE_TEST_DATA(game_start_from_checkpoint) {
    const auto root = oracle_root(evermore::test::rom_file(rom_dir));
    const auto field_dir = find_checkpoint(root, "vorspann-podunk-einblenden");
    const auto title_dir = find_checkpoint(root, "titel-schwenk-mitte");
    const auto name_dir = find_checkpoint(root, "name-junge");
    if (field_dir.empty() || title_dir.empty() || name_dir.empty())
        return skip("Prüfpunkte 09, 19 und 23 des Orakels fehlen unter " + root.string());
    auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    std::string err;
    auto field = scene_from_checkpoint(*data, field_dir, err);
    if (!field) return check(false, "Kartenszene aus dem Prüfpunkt: " + err);
    check(field->kind() == SceneKind::Field && field->frame() == 3407 && field->info().map == kPrologueMap,
          "23-vorspann-podunk-einblenden: Kartenszene, Karte 49, Bild 3407");
    check(field->info().camera_x == 120 && field->info().camera_y == 8 && field->song() == 29,
          "Kamera (120, 8) und Lied 29 aus dem WRAM");
    PpuState want;
    bool static_frame = false;
    if (!load_oracle_checkpoint(field_dir.wstring(), want, static_frame, err))
        return check(false, "Abzug 23 geladen: " + err);
    const PpuState& got = field->ppu();
    bool cg = true;
    for (std::size_t i = 16; i < 128; ++i) cg = cg && got.cgram[i] == want.cgram[i];
    check(cg && got.regs.bgmode == want.regs.bgmode && got.regs.inidisp == want.regs.inidisp &&
              std::equal(got.vram.begin() + 0x4000, got.vram.begin() + 0xC000, want.vram.begin() + 0x4000),
          "erstes Bild: Zeichen, CGRAM 16-127 und Register wie im Abzug");
    auto title = scene_from_checkpoint(*data, title_dir, err);
    if (!title) return check(false, "Titel aus dem Prüfpunkt: " + err);
    check(title->kind() == SceneKind::Boot && title->frame() == 1281, "09-titel-schwenk-mitte: Titel in Bild 1281");
    PpuState want_title;
    if (!load_oracle_checkpoint(title_dir.wstring(), want_title, static_frame, err))
        return check(false, "Abzug 09 geladen: " + err);
    check(title->ppu().cgram == want_title.cgram && title->ppu().vram == want_title.vram,
          "Titel: VRAM und CGRAM gleich dem Abzug");
    auto name = scene_from_checkpoint(*data, name_dir, err);
    check(name && name->kind() == SceneKind::NameEntry && name->frame() == 2287,
          "19-name-junge: Namenseingabe in Bild 2287 (Ablauf mit START des Orakels nachgespielt)");
    check(find_checkpoint(root, "gibt-es-nicht").empty(), "unbekannter Prüfpunkt: nicht gefunden");
}

EVERMORE_TEST_DATA(game_flow_load_confirm) {
    // Lademenü mit Ladefrage über den Testkanal -keys (S = B, Pfeile): B auf Platz 3 ("Engine", Karte 70), in der
    // Ladefrage runter auf "No" und B: zurück ins Menü; dort wieder B und in der Ladefrage B auf "Yes": schwarz, dann
    // die Karte des Spielstands.
    Sram sram;
    try {
        sram = load_sram(evermore::test::rom_file(rom_dir, "../save/menu_a.srm"));
    } catch (const std::runtime_error&) {
        return skip(rom_dir + "/../save/menu_a.srm fehlt");
    }
    const auto data = game_data(rom_dir, sram);
    if (!data) return check(false, "Europa-ROM geladen");
    Window w = hidden_window();
    Game game(*data, std::make_unique<BootStage>(*data), GameSetup{});
    std::string err;
    auto script = KeyScript::parse(
        start_keys(evermore::test::kSceneRunStartStep) + ",2300:S,2345:Down,2355:S,2420:S,2470:S", err);
    if (!script) return check(false, "-keys gelesen: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    std::vector<std::string> names;
    std::uint8_t last_before_field = 0;
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Intro; ++i) {
        const std::uint8_t before = game.flow().scene().ppu().regs.inidisp;
        game.update(keys, 1);
        const std::string n = game.flow().scene().name();
        if (names.empty() || names.back() != n) names.push_back(n);
        if (game.flow().scene().kind() == SceneKind::Intro) last_before_field = before;
    }
    const std::vector<std::string> want = {"BOOT", "LOAD MENU", "LOAD CONFIRM", "LOAD MENU", "LOAD CONFIRM", "INTRO"};
    std::string seen;
    for (const auto& n : names) seen += " " + n;
    check(names.size() == want.size() && std::equal(want.begin(), want.end(), names.begin()),
          "Titel, Menü, Ladefrage, Nein: Menü, Ladefrage, Ja: der Lader:" + seen);
    const Scene& loader = game.flow().scene();
    check(loader.kind() == SceneKind::Intro && loader.info().map == 70 && last_before_field == 0x8F,
          "Karte 70 des Spielstands, der Lader beginnt im schwarzen Bild (Karte " + std::to_string(loader.info().map) +
              ")");
}

EVERMORE_TEST_DATA(game_flow_name_entry_fades) {
    // Vorgabe: der Übergang aus der Namenseingabe soll ein- und ausblenden wie das Original. Über den
    // Testkanal -keys mit der Belegung aus input.h (Enter = START, S = B): Namenseingabe ab 2173, ein Zeichen, Enter.
    // Erwartet wie im Orakel (.local/name/oracle_boy): schwarz bis zum Einblenden, Helligkeit 1 bis 15 Bild für Bild,
    // nach dem Ende 14 bis 1 Bild für Bild, ein schwarzes Bild, erst dann wechselt der Ablauf in den Vorspann.
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    Window w = hidden_window();
    Game game(*data, std::make_unique<BootStage>(*data), GameSetup{});
    std::string err;
    auto script = KeyScript::parse(start_keys(evermore::test::kSceneRunStartStep) + ",2300:Up,2310:S,2320:Enter", err);
    if (!script) return check(false, "-keys gelesen: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    std::vector<std::uint8_t> steps;  // Helligkeit der Namenseingabe, Läufe gleicher Werte zusammengefasst
    std::uint8_t last_before_field = 0;
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Intro; ++i) {
        const bool was_name = game.flow().scene().kind() == SceneKind::NameEntry;
        const std::uint8_t before = game.flow().scene().ppu().regs.inidisp;
        game.update(keys, 1);
        const SceneKind now = game.flow().scene().kind();
        const std::uint8_t v = game.flow().scene().ppu().regs.inidisp;
        if (now == SceneKind::NameEntry && (steps.empty() || steps.back() != v)) steps.push_back(v);
        if (was_name && now == SceneKind::Intro) last_before_field = before;
    }
    std::vector<std::uint8_t> want = {0x8F};
    for (int b = 1; b <= 15; ++b) want.push_back(static_cast<std::uint8_t>(b));
    for (int b = 14; b >= 1; --b) want.push_back(static_cast<std::uint8_t>(b));
    want.push_back(0x8F);
    std::string seen;
    for (std::uint8_t v : steps) seen += " " + std::to_string(v);
    check(steps == want, "Namenseingabe: schwarz, einblenden 1-15, ausblenden 14-1, schwarz:" + seen);
    check(game.flow().scene().kind() == SceneKind::Intro && last_before_field == 0x8F,
          "Wechsel in den Vorspann erst im schwarzen Bild");
}
