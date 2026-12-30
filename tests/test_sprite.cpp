// Figuren-Ausgabe (engine/sprite) gegen das Slice-Orakel (docs/slice.md). Die Spur der Figurenaufrufe
// (secret-of-evermore-re tools/mesen/sprite_trace.lua, abgelegt unter <orakel>/sprite/trace.txt) nennt Bild für
// Bild, was die Spiellogik bei der Figurengrafik bestellt: Metasprite, Bildschirmposition und Attribut je Aufruf
// von sprite_compose, Paletten, Bildwechsel und NMI. Positionen und Animationsstand kommen damit aus dem Original,
// solange Skripte und Bewegung fehlen. Daraus baut die SNES-Ausgabe ab dem Einschalten alles selbst; an jedem
// Prüfpunkt muss sie byte-genau gleich dem Orakel sein:
//   - OAM (512 + 32 Byte)
//   - Sprite-Zeichen VRAM $C000-$FFFF
//   - OBJ-Paletten CGRAM 128-255
// Fremde Schreibzugriffe in diese Bereiche (Überblendungen der Titelpaletten, das Löschen des VRAM beim
// Einschalten) stehen als eigene Ereignisse in der Spur und werden übernommen.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "sprite/actor.h"
#include "sprite/actor_snes.h"
#include "sprite/anim.h"
#include "sprite/obj_palette_snes.h"
#include "sprite/sprite_snes.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

// Ganze Datei, leer wenn sie fehlt (Größen prüfen die Aufrufer).
std::vector<std::uint8_t> file_bytes(const std::filesystem::path& p) {
    std::vector<std::uint8_t> out;
    if (!evermore::test::read_file(p, out)) out.clear();
    return out;
}

std::vector<std::uint8_t> hex_bytes(const std::string& s) {
    std::vector<std::uint8_t> out(s.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<std::uint8_t>(std::stoi(s.substr(2 * i, 2), nullptr, 16));
    return out;
}

struct Checkpoint {
    std::string name;
    std::filesystem::path dir;
};

// Prüfpunkte nach Bildnummer (state.json, "frame"), unabhängig von Nummern und Namen der Ordner.
std::map<int, Checkpoint> checkpoints(const std::filesystem::path& root) {
    std::map<int, Checkpoint> out;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const auto state = it->path() / "state.json";
        if (!it->is_directory() || !std::filesystem::exists(it->path() / "oam.bin")) continue;
        std::ifstream f(state);
        std::string line;
        while (evermore::test::read_line(f, line)) {
            const auto at = line.find("\"frame\":");
            if (at == std::string::npos) continue;
            out[std::atoi(line.c_str() + at + 8)] = {it->path().filename().string(), it->path()};
            break;
        }
    }
    return out;
}

std::string first_diff(const std::uint8_t* a, const std::uint8_t* b, std::size_t n, std::size_t base) {
    for (std::size_t i = 0; i < n; ++i)
        if (a[i] != b[i]) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "erste Abweichung bei $%04zX: %02X statt %02X", base + i, a[i], b[i]);
            return buf;
        }
    return "";
}

// Spielt die Ereignisse der Spur auf der eigenen SNES-Ausgabe ab (Format: Kopf von sprite_trace.lua).
struct Replay {
    explicit Replay(evermore::span<const std::uint8_t> rom) : snes(rom), pal(rom) {}
    SpriteSnes snes;
    ObjPaletteSnes pal;
    int d9_mismatch = 0, unknown = 0, bad_draws = 0, first_bad_draw = -1;
    int shadows = 0, shadows_ok = 0, first_bad_shadow = -1;
    std::string first_bad_detail;
    std::map<unsigned, int> direct_calls;  // sprite_compose direkt ($809032) je Rücksprungadresse
    std::vector<SpriteDraw> frame_walker;  // Aufträge der Anzeigeliste im laufenden Bild

    void event(const std::string& line, int frame) {
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (tag == "C" || tag == "W") return draw(in, tag == "W", frame);
        if (tag == "I") return snes.full_init();
        if (tag == "R") return expect_d9(in, [&] { snes.begin_frame(); });
        if (tag == "Z") return snes.finalize();
        if (tag == "N") return nmi(in);
        if (tag == "S") return reserve(in);
        if (tag == "U") return snes.unreserve();
        if (tag == "B") {
            unsigned left = 0;
            in >> left;
            return snes.share_budget_with_tiles(static_cast<std::uint16_t>(left));
        }
        if (tag == "P") return palette(in);
        if (tag == "G") return colors(in);
        if (tag == "V") return vram(in);
        if (tag == "H") return shadow(in, frame);
        // O: PPU-OAM des Spurlaufs (Prüfung siehe trace_matches_oracle); Q: OAM-DMA des full_init.
        if (tag == "O" || tag == "Q") return;
        ++unknown;
    }

    void draw(std::istringstream& in, bool walker, int frame) {
        unsigned x = 0, y = 0, a = 0, m = 0, ptr = 0, ret = 0, budget = 0x100, d3 = 0;
        in >> std::hex >> x >> y >> a >> m >> ptr >> ret >> budget >> d3;
        if (budget < 0x100 && (budget != static_cast<unsigned>(snes.load_budget()) || d3 != snes.oam_offset())) {
            if (first_bad_draw < 0) first_bad_draw = frame;
            ++bad_draws;
        }
        SpriteDraw d;
        d.x = static_cast<std::uint16_t>(x);
        d.y = static_cast<std::uint16_t>(y);
        d.attr = static_cast<std::uint8_t>(a);
        d.mask = walker ? static_cast<std::uint8_t>(m & 0xFE) : 0xCE;
        d.metasprite = ptr;
        snes.compose(d);
        if (walker)
            frame_walker.push_back(d);
        else
            ++direct_calls[ret];
    }
    template <class F>
    void expect_d9(std::istringstream& in, F f) {
        int d9 = 0;
        in >> d9;
        if ((d9 != 0) != snes.nmi_ready()) ++d9_mismatch;
        f();
    }
    void nmi(std::istringstream& in) {
        int f3c = 0, d9 = 0, f3e = 0;
        in >> f3c >> d9 >> f3e;
        if ((d9 != 0) != snes.nmi_ready()) ++d9_mismatch;
        if (f3c == 0) snes.nmi();
        if (f3e == 0) pal.nmi();
    }
    void reserve(std::istringstream& in) {
        unsigned a = 0, b = 0;
        in >> std::hex >> a >> b;
        snes.reserve(static_cast<std::uint16_t>(a), static_cast<std::uint16_t>(b));
    }
    void palette(std::istringstream& in) {
        unsigned ptr = 0;
        int x = 0, blank = 0;
        in >> std::hex >> ptr >> std::dec >> x >> blank;
        pal.load(x / 2, static_cast<std::uint16_t>(ptr), blank != 0);
    }
    void colors(std::istringstream& in) {
        int idx = 0;
        std::string h;
        in >> idx >> h;
        const auto b = hex_bytes(h);
        for (std::size_t i = 0; i + 1 < b.size(); i += 2, ++idx)
            if (idx >= 128 && idx < 256)
                pal.cgram[static_cast<std::size_t>(idx - 128)] =
                    static_cast<std::uint16_t>((b[i] | b[i + 1] << 8) & 0x7FFF);
    }
    // Byteweise wie die PPU: VMAIN Bit 7 erhöht nach dem hohen Byte, sonst nach dem niedrigen; Schritt 1/32/128.
    void vram(std::istringstream& in) {
        unsigned word = 0, vmain = 0;
        int half = 0;
        std::string h;
        in >> std::hex >> word >> std::dec >> half >> std::hex >> vmain >> h;
        static constexpr unsigned kStep[4] = {1, 32, 128, 128};
        for (std::uint8_t v : hex_bytes(h)) {
            snes.vram[(word * 2 + static_cast<unsigned>(half)) & 0xFFFF] = v;
            const bool step = (half == 1) == ((vmain & 0x80) != 0);
            if (step) word = (word + kStep[vmain & 3]) & 0x7FFF;
            half = (half == 0 && !step) ? 1 : 0;
        }
    }
    void shadow(std::istringstream& in, int frame) {
        std::string h;
        in >> h;
        const auto want = hex_bytes(h);
        const auto got = snes.shadow();
        ++shadows;
        if (std::equal(want.begin(), want.end(), got.begin(), got.end()))
            ++shadows_ok;
        else if (first_bad_shadow < 0) {
            first_bad_shadow = frame;
            first_bad_detail = first_diff(got.data(), want.data(), want.size(), 0);
        }
    }
};

struct Score {
    int checked = 0, oam = 0, vram = 0, cgram = 0, actors_checked = 0, actors = 0;
};

std::string draw_text(const SpriteDraw& d) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%04X,%04X a%02X m%02X $%06X", d.x, d.y, d.attr, d.mask, d.metasprite);
    return buf;
}

// Figurenschicht: die Anzeigeliste aus den Figuren im WRAM des Prüfpunkts muss genau die Aufträge ergeben, die das
// Spiel im Durchlauf der Hauptschleife dieses Abzugs an sprite_compose gab (bis zum nächsten finalize; in
// Bildern mit verlorenem Takt liegt der Durchlauf hinter dem Abzug). Ohne Aufträge zeichnet die Szene keine
// Figuren (Namenseingabe); dann gibt es nichts zu vergleichen.
void compare_actors(const Checkpoint& cp, const std::vector<SpriteDraw>& want, Score& score) {
    if (want.empty()) return;
    ++score.actors_checked;
    const auto wram = file_bytes(cp.dir / "wram.bin");
    if (wram.size() != 0x20000) return check(false, cp.name + ": WRAM-Abzug unvollständig");
    const auto got = actor_draws(actors_from_wram(wram), actor_view_from_wram(wram));
    std::string diff;
    for (std::size_t i = 0; i < std::max(got.size(), want.size()) && diff.empty(); ++i) {
        const std::string g = i < got.size() ? draw_text(got[i]) : "-";
        const std::string w = i < want.size() ? draw_text(want[i]) : "-";
        if (g != w) {
            diff = "Auftrag ";
            diff += std::to_string(i) + ": ";
            diff += g;
            diff += " statt ";
            diff += w;
        }
    }
    score.actors += diff.empty();
    check(diff.empty(), cp.name + ": Anzeigeliste der Figuren " + diff);
}

void compare(const Checkpoint& cp, const Replay& r, Score& score) {
    const auto oam = file_bytes(cp.dir / "oam.bin");
    const auto vram = file_bytes(cp.dir / "vram.bin");
    const auto cg = file_bytes(cp.dir / "cgram.bin");
    if (oam.size() != 544 || vram.size() != 0x10000 || cg.size() != 512)
        return check(false, cp.name + ": Abzug unvollständig");
    ++score.checked;
    const std::string d_oam = first_diff(r.snes.oam.data(), oam.data(), 544, 0);
    const std::string d_vram = first_diff(r.snes.vram.data() + 0xC000, vram.data() + 0xC000, 0x4000, 0xC000);
    std::vector<std::uint8_t> mine(256);
    for (std::size_t i = 0; i < 128; ++i) {
        mine[2 * i] = static_cast<std::uint8_t>(r.pal.cgram[i]);
        mine[2 * i + 1] = static_cast<std::uint8_t>(r.pal.cgram[i] >> 8);
    }
    const std::string d_cg = first_diff(mine.data(), cg.data() + 256, 256, 256);
    score.oam += d_oam.empty();
    score.vram += d_vram.empty();
    score.cgram += d_cg.empty();
    check(d_oam.empty(), cp.name + ": OAM " + d_oam);
    check(d_vram.empty(), cp.name + ": Sprite-VRAM " + d_vram);
    check(d_cg.empty(), cp.name + ": OBJ-CGRAM (Byte im CGRAM) " + d_cg);
}

// Passt die Spur zum Orakel? An jedem Prüfpunkt nach finalize ($D9 = 1) muss der zuletzt in der Spur abgelegte
// OAM-Schatten gleich dem Schatten im WRAM-Abzug sein. Sonst ist die Spur veraltet (andere Eingaben im Orakel).
bool trace_matches_oracle(const std::filesystem::path& trace_path, const std::map<int, Checkpoint>& cps) {
    std::ifstream trace(trace_path);
    std::string line, last_shadow;
    while (evermore::test::read_line(trace, line)) {
        if (line.rfind("H ", 0) == 0) last_shadow = line.substr(2);
        if (line.rfind("f ", 0) != 0) continue;
        const auto it = cps.find(std::atoi(line.c_str() + 2));
        if (it == cps.end() || last_shadow.empty()) continue;
        const auto wram = file_bytes(it->second.dir / "wram.bin");
        if (wram.size() != 0x20000 || wram[0xD9] != 1) continue;
        if (hex_bytes(last_shadow) != std::vector<std::uint8_t>(wram.begin() + 0xAC42, wram.begin() + 0xAC42 + 544))
            return false;
    }
    return true;
}

// Einstieg mitten im Spiel: SpriteSnes aus dem WRAM eines Prüfpunkts (nach finalize), VRAM und OAM aus dessen
// Abzug, dann die Spur bis zum nächsten Prüfpunkt weiter; dort muss es gleich dem Orakel sein.
struct Resume {
    std::unique_ptr<Replay> replay;
    std::string from;
};

void start_resume(Resume& res, const Checkpoint& cp, evermore::span<const std::uint8_t> rom) {
    res.replay.reset();
    const auto wram = file_bytes(cp.dir / "wram.bin");
    const auto vram = file_bytes(cp.dir / "vram.bin");
    const auto oam = file_bytes(cp.dir / "oam.bin");
    if (wram.size() != 0x20000 || vram.size() != 0x10000 || oam.size() != 544 || wram[0xD9] != 1) return;
    res.replay = std::make_unique<Replay>(rom);
    res.replay->snes.restore_from_wram(wram);
    res.replay->snes.vram = vram;
    std::copy(oam.begin(), oam.end(), res.replay->snes.oam.begin());
    res.from = cp.name;
}

bool resume_matches(const Resume& res, const Checkpoint& cp) {
    const auto oam = file_bytes(cp.dir / "oam.bin");
    const auto vram = file_bytes(cp.dir / "vram.bin");
    const SpriteSnes& s = res.replay->snes;
    const bool ok = oam.size() == 544 && vram.size() == 0x10000 && std::equal(oam.begin(), oam.end(), s.oam.begin()) &&
                    std::equal(vram.begin() + 0xC000, vram.end(), s.vram.begin() + 0xC000);
    check(ok, "Einstieg bei " + res.from + ", weiter bis " + cp.name + ": OAM und Sprite-VRAM");
    return ok;
}

}  // namespace

EVERMORE_TEST_DATA(sprite_matches_oracle) {
    const auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    const auto trace_path = root / "sprite" / "trace.txt";
    if (!evermore::test::require_dump(trace_path, "Figurenspur (tools/mesen/sprite_trace.lua)")) return;
    std::ifstream trace(trace_path);
    const auto cps = checkpoints(root);
    if (cps.empty()) return skip("kein Orakel unter " + root.string());
    if (!trace_matches_oracle(trace_path, cps)) return skip("Figurenspur passt nicht mehr zum Orakel, neu aufnehmen");
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");

    Replay r(rom);
    Resume res;
    Score score;
    int frame = 0, resumed = 0, resumed_ok = 0;
    const Checkpoint* actors_due = nullptr;  // Prüfpunkt, dessen Durchlauf erst im nächsten Bild finalize erreicht
    std::string line;
    while (evermore::test::read_line(trace, line)) {
        if (line.empty()) continue;
        // Der Durchlauf der Hauptschleife reicht bis finalize; ein neuer Bildbeginn (R) heißt, dass der Durchlauf
        // des Abzugs keine Figuren gezeichnet hat.
        if (line[0] == 'R') actors_due = nullptr;
        if (line[0] == 'Z' && actors_due) {
            compare_actors(*actors_due, r.frame_walker, score);
            actors_due = nullptr;
        }
        if (line[0] != 'f') {
            r.event(line, frame);
            if (res.replay) res.replay->event(line, frame);
            continue;
        }
        const int done = std::atoi(line.c_str() + 2);
        frame = done + 1;
        if (const auto it = cps.find(done); it != cps.end()) {
            compare(it->second, r, score);
            if (!r.frame_walker.empty() || r.snes.nmi_ready())
                compare_actors(it->second, r.frame_walker, score);
            else
                actors_due = &it->second;
            if (res.replay) {
                ++resumed;
                resumed_ok += resume_matches(res, it->second);
            }
            start_resume(res, it->second, rom);
        }
        r.frame_walker.clear();
    }
    if (score.checked == 0) return skip("kein Prüfpunkt in der Figurenspur");
    check(resumed > 0, "Einstieg aus dem WRAM an mindestens einem Prüfpunkt geprüft");
    check(r.unknown == 0, "unbekannte Ereignisse in der Spur: " + std::to_string(r.unknown));
    check(r.bad_draws == 0, "Ladebudget und OAM-Stand vor sprite_compose wie im Original (Abweichungen " +
                                std::to_string(r.bad_draws) + ", erste in Bild " + std::to_string(r.first_bad_draw) +
                                ")");
    check(r.d9_mismatch == 0, "$D9 der Spur weicht vom eigenen Bildablauf ab: " + std::to_string(r.d9_mismatch));
    check(r.snes.stray_accesses() == 0 && r.pal.rom_misses() == 0,
          "Zugriffe außerhalb des nachgebildeten WRAM oder der ROM: " + std::to_string(r.snes.stray_accesses()));
    check(r.shadows_ok == r.shadows, "OAM-Schatten nach finalize: " + std::to_string(r.shadows_ok) + " von " +
                                         std::to_string(r.shadows) + " gleich, erste Abweichung in Bild " +
                                         std::to_string(r.first_bad_shadow) + ", " + r.first_bad_detail);
    std::printf("  sprite: %d Prüfpunkte, OAM %d, VRAM %d, CGRAM %d gleich; Schatten %d/%d Bilder\n", score.checked,
                score.oam, score.vram, score.cgram, r.shadows_ok, r.shadows);
    std::printf("  sprite: Anzeigeliste %d von %d Prüfpunkten mit Figuren gleich, Einstieg aus dem WRAM %d von %d\n",
                score.actors, score.actors_checked, resumed_ok, resumed);
    for (const auto& [ret, n] : r.direct_calls) std::printf("  sprite: direkt aus $%06X: %d Aufrufe\n", ret, n);
    evermore::test::progress("sprite_checkpoints_oam", score.oam, score.checked);
    evermore::test::progress("sprite_checkpoints_vram", score.vram, score.checked);
    evermore::test::progress("sprite_checkpoints_cgram", score.cgram, score.checked);
    evermore::test::progress("sprite_checkpoints_actors", score.actors, score.actors_checked);
    evermore::test::progress("sprite_resume_from_wram", resumed_ok, resumed);
}

namespace {

// Ein Takt ohne Wirkung außerhalb der Animation muss den ganzen Figurenblock ergeben. Mit Bewegung, Ton oder
// Skriptaufruf ändert fremder Code weitere Felder (Lage, Richtung, +$12, +$14); dann zählen die Felder, die die VM
// schreibt und der fremde Code nicht: Zeiger, Bank, Marke, Warten, Metasprites (+$00 bis +$0B), +$0E, +$10, +$16,
// +$2E, +$42, +$44, +$68, +$82, +$88, +$8A.
bool anim_block_equal(const ActorBlock& a, const std::vector<std::uint8_t>& b, bool whole, std::string& where) {
    static constexpr std::pair<std::size_t, std::size_t> kVmFields[] = {
        {0x00, 0x0C}, {0x0E, 0x12}, {0x16, 0x18}, {0x2E, 0x30}, {0x42, 0x46}, {0x68, 0x6A}, {0x82, 0x84}, {0x88, 0x8C}};
    auto differs = [&](std::size_t i) {
        if (a.bytes[i] == b[i]) return false;
        char buf[64];
        std::snprintf(buf, sizeof buf, "+$%02zX: %02X statt %02X", i, a.bytes[i], b[i]);
        where = buf;
        return true;
    };
    if (whole) {
        for (std::size_t i = 0; i < ActorBlock::kSize; ++i)
            if (differs(i)) return false;
        return true;
    }
    for (const auto& [from, to] : kVmFields)
        for (std::size_t i = from; i < to; ++i)
            if (differs(i)) return false;
    return true;
}

}  // namespace

// Animations-VM (engine/sprite/anim) gegen die Spur tools/mesen/sprite_anim.lua (<orakel>/sprite/anim.txt): jeder
// Aufruf des Verteilers $9080D2 bis zur ersten spielbaren Karte, Figurenblock vorher und nachher. Der eigene Takt
// auf dem Block von vorher muss die Animationsfelder von nachher ergeben.
EVERMORE_TEST_DATA(sprite_anim_matches_trace) {
    const auto path = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "sprite" / "anim.txt";
    if (!evermore::test::require_dump(path, "Spur der Animations-VM (tools/mesen/sprite_anim.lua)")) return;
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const SpriteRom reader(rom);
    std::ifstream in(path);
    std::string line, first_bad;
    int calls = 0, complete = 0, equal = 0, with_outside = 0, bad_shown = 0, malformed = 0, whole = 0;
    std::map<int, int> stopped;
    while (evermore::test::read_line(in, line)) {
        std::istringstream ls(line);
        std::string tag, before, ops, after;
        int frame = 0;
        unsigned entity = 0;
        ls >> tag >> frame >> std::hex >> entity >> before >> ops >> after;
        if (tag != "A" || after == "-") continue;
        if (before.size() != 2 * ActorBlock::kSize || after.size() != before.size()) {
            ++malformed;
            continue;
        }
        ++calls;
        ActorBlock block;
        const auto b = hex_bytes(before);
        std::copy(b.begin(), b.end(), block.bytes.begin());
        const AnimTick t = anim_tick(reader, block, static_cast<std::uint16_t>(entity));
        if (!t.complete) {
            ++stopped[t.stopped_at];
            continue;
        }
        ++complete;
        with_outside += !t.outside.empty();
        std::string where;
        whole += t.outside.empty();
        if (anim_block_equal(block, hex_bytes(after), t.outside.empty(), where))
            ++equal;
        else if (++bad_shown <= 6) {
            first_bad += "; Bild ";
            first_bad += std::to_string(frame) + ", Figur " + std::to_string(entity) + ", Opcodes ";
            first_bad += ops;
            first_bad += ": ";
            first_bad += where;
        }
    }
    if (complete == 0) return skip("keine nachgebauten Aufrufe in " + path.string());
    check(malformed == 0, "Zeilen der Spur mit falscher Länge: " + std::to_string(malformed));
    check(equal == complete, "Animationsfelder nach dem Takt: " + std::to_string(equal) + " von " +
                                 std::to_string(complete) + " gleich" + first_bad);
    check(reader.misses() == 0, "Skriptzeiger in der ROM");
    std::printf("  anim: %d Aufrufe, %d ganz nachgebaut, davon %d gleich (%d ganzer Block, %d mit fremder Wirkung)\n",
                calls, complete, equal, whole, with_outside);
    for (const auto& [op, n] : stopped) std::printf("  anim: Opcode $%02X nicht nachgebaut: %d Aufrufe\n", op, n);
    evermore::test::progress("sprite_anim_calls", equal, calls);
}

// --- Fälle ohne Spieldaten: eine künstliche ROM mit eigenen Tabellen -------------------------------------------

namespace {

constexpr std::size_t kFakeRomSize = 0x300000;
constexpr std::size_t kFakeSmallTable = 0x190000, kFakeLargeTable = 0x2E0000;  // $D90000, $EE0000
constexpr std::size_t kFakeSmallData = 0x220000;                               // Bank $E2 = $D2 + $10
constexpr std::size_t kFakeLargeData = 0x1A0000;                               // Bank $DA = $DA + $00
constexpr std::size_t kFakeMeta = 0x030000;                                    // Metasprites ab $C3:0000
constexpr std::uint32_t kFakeMetaSnes = 0xC30000;
constexpr std::size_t kNameTable = 0x9478, kTileTable = 0x94D8, kVramTable = 0x9538;  // $80:9478 ff.
constexpr std::uint8_t kSmallBankByte = 0x10, kCompressed = 0x80;
constexpr std::size_t kHighTable = 0x200;

// 16x16-Platztabellen wie in der Europa-ROM und je Block eigene Grafik (jedes Byte = Blocknummer, 16x16 mit Bit 7).
std::vector<std::uint8_t> fake_rom() {
    std::vector<std::uint8_t> rom(kFakeRomSize, 0);
    for (int s = 0; s < 96; ++s) {
        const int q = s < 32 ? s : s - 32;
        const int tile = (s < 32 ? 0x80 : 0) + (q & 7) * 2 + (q >> 3) * 32;
        rom[kNameTable + s] = s < 32 ? 0 : 1;
        rom[kTileTable + s] = static_cast<std::uint8_t>(tile);
        write_u16(rom, kVramTable + 2 * s, static_cast<std::uint16_t>((s < 32 ? 0x6000 : 0x7000) + tile * 16));
    }
    for (int b = 0; b < 64; ++b) {
        write_u16(rom, kFakeSmallTable + 3 * b, static_cast<std::uint16_t>(b * 32));
        rom[kFakeSmallTable + 3 * b + 2] = kSmallBankByte;
        std::fill_n(rom.begin() + kFakeSmallData + b * 32, 32, static_cast<std::uint8_t>(b));
        write_u16(rom, kFakeLargeTable + 3 * b, static_cast<std::uint16_t>(b * 128));
        std::fill_n(rom.begin() + kFakeLargeData + b * 128, 128, static_cast<std::uint8_t>(0x80 | b));
    }
    return rom;
}

struct Chunk {
    std::uint8_t flags;
    std::int8_t x, y;
    std::uint16_t block;
};

// Metasprite an Versatz at in Bank $C3: Kopf mit Rahmen (links, oben, Breite, Höhe), dann die Stücke.
std::uint32_t put_meta(std::vector<std::uint8_t>& rom, std::size_t at, const std::vector<Chunk>& chunks) {
    std::uint8_t* p = &rom[kFakeMeta + at];
    const std::uint8_t head[6] = {static_cast<std::uint8_t>(chunks.size()), 6, 0, 0, 32, 32};
    std::copy(std::begin(head), std::end(head), p);
    for (std::size_t i = 0; i < chunks.size(); ++i) {
        std::uint8_t* c = p + 6 + 5 * i;
        c[0] = chunks[i].flags;
        c[1] = static_cast<std::uint8_t>(chunks[i].x);
        c[2] = static_cast<std::uint8_t>(chunks[i].y);
        write_u16(evermore::span<std::uint8_t>(c + 3, 2), 0, chunks[i].block);
    }
    return kFakeMetaSnes + static_cast<std::uint32_t>(at);
}

SpriteDraw draw_at(std::uint32_t meta, std::uint16_t x, std::uint16_t y) {
    SpriteDraw d;
    d.x = x;
    d.y = y;
    d.attr = 0x30;  // Priorität 3
    d.metasprite = meta;
    return d;
}

void run_frame(SpriteSnes& s, std::initializer_list<SpriteDraw> draws) {
    s.begin_frame();
    for (const SpriteDraw& d : draws) s.compose(d);
    s.finalize();
    s.nmi();
}

}  // namespace

EVERMORE_TEST(sprite_block_codec) {
    std::vector<std::uint8_t> rom = fake_rom();
    // Block 5 komprimiert: Statusbyte $FE (Wort 0 aus dem Strom, Wörter 1-7 null), Statusbyte $00 (acht Wörter).
    rom[kFakeSmallTable + 3 * 5 + 2] = kSmallBankByte | kCompressed;
    std::uint8_t* src = &rom[kFakeSmallData + 5 * 32];
    const std::uint8_t stream[4] = {0xFE, 0x11, 0x22, 0x00};
    std::copy(std::begin(stream), std::end(stream), src);
    for (int i = 0; i < 16; ++i) src[4 + i] = static_cast<std::uint8_t>(0x40 + i);
    const SmallBlock b = SpriteRom(rom).small_block(5);
    check(b[0] == 0x11 && b[1] == 0x22 && b[2] == 0 && b[15] == 0, "Statusbit 0 liest ein Wort, Bit 1 gibt Null");
    check(b[16] == 0x40 && b[31] == 0x4F, "zweite Gruppe ganz aus dem Strom");
    check(SpriteRom(rom).small_block(6)[0] == 6, "unkomprimierter Block roh");
    const SpriteRom reader(rom);
    check(reader.byte(0xFF0000) == 0 && reader.misses() == 1, "Lesen außerhalb der ROM gibt 0 und zählt");
}

EVERMORE_TEST(sprite_slot_lru) {
    std::vector<std::uint8_t> rom = fake_rom();
    const auto ab = put_meta(rom, 0x00, {{0x00, 0, 0, 1}, {0x00, 8, 0, 2}});
    const auto c = put_meta(rom, 0x40, {{0x00, 0, 0, 3}});
    const auto ad = put_meta(rom, 0x80, {{0x00, 0, 0, 1}, {0x00, 8, 0, 4}});
    SpriteSnes s(rom);
    s.full_init();
    run_frame(s, {draw_at(ab, 16, 16)});
    check(s.oam[2] == 0 && s.oam[6] == 1, "erste Blöcke auf den Plätzen 0 und 1");
    check(s.vram[0xC000] == 1 && s.vram[0xC020] == 2, "Grafik im NMI an $C000 + 32 * Platz");
    run_frame(s, {draw_at(c, 16, 16)});
    check(s.oam[2] == 2, "neuer Block auf einem nie benutzten Platz, nicht auf dem des Vorbilds");
    run_frame(s, {draw_at(ad, 16, 16)});
    check(s.oam[2] == 0 && s.oam[6] == 3, "Treffer bleibt auf seinem Platz, der nächste neue nimmt Platz 3");
    check(s.oam[8] == 0xE0 && s.stray_accesses() == 0, "Rest des Schattens leer, kein Fehlzugriff");
}

EVERMORE_TEST(sprite_emit_fast) {
    std::vector<std::uint8_t> rom = fake_rom();
    const auto m = put_meta(rom, 0x00, {{0x01, 0, 0, 1}, {0x01, 16, 0, 2}, {0x41, 0, 16, 3}});
    SpriteSnes s(rom);
    s.full_init();
    run_frame(s, {});  // nach full_init steht $D5 auf $FFFF; erst finalize setzt die hohe Tabelle auf $200
    run_frame(s, {draw_at(m, 0x20, 0x30)});
    check(s.oam[0] == 0x20 && s.oam[1] == 0x30 && s.oam[4] == 0x30 && s.oam[9] == 0x40, "Lage als 8-Bit-Summen");
    check(s.oam[2] == 0x80 && s.oam[3] == 0x30, "16x16-Platz 0: Kachel $80, erste Namenstabelle, Priorität 3");
    check((s.oam[11] & 0x40) != 0, "Spiegelung aus den Stückflags");
    check(s.oam[kHighTable] == 0x2A, "hohe Tabelle: Größenbit je Eintrag, X-Bit 8 null");
}

EVERMORE_TEST(sprite_reserve) {
    std::vector<std::uint8_t> rom = fake_rom();
    const auto a = put_meta(rom, 0x00, {{0x00, 0, 0, 1}});
    const auto b = put_meta(rom, 0x40, {{0x00, 0, 0, 2}});
    SpriteSnes s(rom);
    s.full_init();
    s.reserve(0x6000, 0x600F);  // 8x8-Platz 0
    run_frame(s, {draw_at(a, 16, 16)});
    check(s.oam[2] == 1, "reservierter Platz 0 wird übersprungen");
    s.unreserve();
    run_frame(s, {draw_at(b, 16, 16)});
    check(s.oam[2] == 0, "nach dem Freigeben steht Platz 0 vorn in der freien Liste");
}

// Kartenlader $90D043: je Palettenfamilie 16 Farben ab CGRAM 16 aus dem Puffer, ab der achten also in die OBJ-Zeilen
// (Karte 70 mit 14 Familien: 128-239); alles andere ab 128 ist nach dem Laden leer ($90CBCD).
EVERMORE_TEST(sprite_palette_map_load) {
    check(ObjPaletteSnes::map_load_colors(3) == 0 && ObjPaletteSnes::map_load_colors(7) == 0 &&
              ObjPaletteSnes::map_load_colors(8) == 16 && ObjPaletteSnes::map_load_colors(14) == 112 &&
              ObjPaletteSnes::map_load_colors(40) == 128,
          "Farben ab 128 nach der Zahl der Familien");
    const std::vector<std::uint8_t> rom(16);
    ObjPaletteSnes pal(rom);
    pal.cgram.fill(0x1111);
    const std::vector<std::uint16_t> buffer(ObjPaletteSnes::map_load_colors(14), 0x2222);
    pal.map_load(buffer);
    check(pal.cgram[0] == 0x2222 && pal.cgram[111] == 0x2222 && pal.cgram[112] == 0 && pal.cgram[127] == 0,
          "Puffer ab Farbe 128, der Rest leer");
}

EVERMORE_TEST(sprite_actor_order) {
    auto actor = [](std::uint16_t y, std::uint32_t feet, std::uint32_t body) {
        Actor a;
        a.x = 64;
        a.y = y;
        a.feet = feet;
        a.body = body;
        return a;
    };
    const std::vector<Actor> actors = {actor(100, 0, 0xC30100), actor(50, 0xC30200, 0xC30300), actor(100, 0, 0xC30400)};
    const auto draws = actor_draws(actors, ActorView{});
    std::vector<std::uint32_t> order;
    order.reserve(draws.size());
    for (const SpriteDraw& d : draws) order.push_back(d.metasprite);
    check(order == std::vector<std::uint32_t>{0xC30400, 0xC30100, 0xC30300, 0xC30200},
          "unten im Bild zuerst, bei gleichem Schlüssel die spätere Figur, Füße hinter dem Körper");
    check(draws[0].mask == 0xCE && draws[0].attr == 0x20, "ohne eigene Palette Maske $CE, Priorität 2");
    Actor hidden = actor(100, 0, 0xC30100);
    hidden.visible = false;
    check(actor_draws(std::vector<Actor>{hidden}, ActorView{}).empty(), "unsichtbare Figur zeichnet nichts");
}

// $8FC801: drawing kind 4 shows the segments instead of the figure's own picture, each with its own place and order.
EVERMORE_TEST(sprite_segments_replace_the_figure) {
    Actor a;
    a.x = 64;
    a.y = 100;
    a.body = 0xC30100;
    a.draw_kind = kDrawSegments;
    a.parts = {{0xCE0AAC, 8, {21, -27}}, {0xCE0D98, 1, {3, -9}}, {0xCE0D9F, -128, {0, 0}}};
    const auto draws = actor_draws(std::vector<Actor>{a}, ActorView{});
    check(draws.size() == 3 && draws[0].metasprite == 0xCE0AAC && draws[0].x == 85 && draws[0].y == 73 &&
              draws[1].metasprite == 0xCE0D98 && draws[1].x == 67 && draws[1].y == 91 &&
              draws[2].metasprite == 0xCE0D9F,
          evermore::format("{} segments, the one with the highest order in front", draws.size()));
    a.visible = false;
    check(actor_draws(std::vector<Actor>{a}, ActorView{}).empty(), "a hidden figure shows no segments");
}
