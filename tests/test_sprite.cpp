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

#include "check.h"
#include "sprite/actor.h"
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
        while (std::getline(f, line)) {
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
    explicit Replay(std::span<const std::uint8_t> rom) : snes(rom), pal(rom) {}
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
    const auto got = display_list(actors_from_wram(wram), actor_view_from_wram(wram));
    std::string diff;
    for (std::size_t i = 0; i < std::max(got.size(), want.size()) && diff.empty(); ++i) {
        const std::string g = i < got.size() ? draw_text(got[i]) : "-";
        const std::string w = i < want.size() ? draw_text(want[i]) : "-";
        if (g != w) diff = "Auftrag " + std::to_string(i) + ": " + g + " statt " + w;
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
    while (std::getline(trace, line)) {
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

void start_resume(Resume& res, const Checkpoint& cp, std::span<const std::uint8_t> rom) {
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
    while (std::getline(trace, line)) {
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

// Felder, die ein Takt der Animations-VM bestimmt: Zeiger, Bank, Schleifenmarke, Wartezähler, Metasprites (+$00 bis
// +$0B), Taktzähler +$0E, Zustand +$10, Tempo +$16, +$44 und Zeichenart +$82.
bool anim_fields_equal(const ActorBlock& a, const std::vector<std::uint8_t>& b, std::string& where) {
    static constexpr std::pair<std::size_t, std::size_t> kRanges[] = {
        {0x00, 0x0C}, {0x0E, 0x12}, {0x16, 0x18}, {0x44, 0x46}, {0x82, 0x84}};
    for (const auto& [from, to] : kRanges)
        for (std::size_t i = from; i < to; ++i)
            if (a[i] != b[i]) {
                char buf[64];
                std::snprintf(buf, sizeof buf, "+$%02zX: %02X statt %02X", i, a[i], b[i]);
                where = buf;
                return false;
            }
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
    int calls = 0, complete = 0, equal = 0, with_outside = 0, bad_shown = 0;
    std::map<int, int> stopped;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string tag, before, ops, after;
        int frame = 0;
        unsigned entity = 0;
        ls >> tag >> frame >> std::hex >> entity >> before >> ops >> after;
        if (tag != "A" || after == "-" || before.size() != 2 * sizeof(ActorBlock)) continue;
        ++calls;
        ActorBlock block{};
        const auto b = hex_bytes(before);
        std::copy(b.begin(), b.end(), block.begin());
        const AnimTick t = anim_tick(reader, block, static_cast<std::uint16_t>(entity));
        if (!t.complete) {
            ++stopped[t.stopped_at];
            continue;
        }
        ++complete;
        with_outside += !t.outside.empty();
        std::string where;
        if (anim_fields_equal(block, hex_bytes(after), where))
            ++equal;
        else if (++bad_shown <= 6)
            first_bad += "; Bild " + std::to_string(frame) + ", Figur " + std::to_string(entity) + ", Opcodes " + ops +
                         ": " + where;
    }
    if (calls == 0) return skip("keine Aufrufe in " + path.string());
    check(equal == complete, "Animationsfelder nach dem Takt: " + std::to_string(equal) + " von " +
                                 std::to_string(complete) + " gleich" + first_bad);
    check(reader.misses() == 0, "Skriptzeiger in der ROM");
    std::printf("  anim: %d Aufrufe, %d ganz nachgebaut, davon %d gleich, %d mit fremder Wirkung (Bewegung, Ton)\n",
                calls, complete, equal, with_outside);
    for (const auto& [op, n] : stopped) std::printf("  anim: Opcode $%02X nicht nachgebaut: %d Aufrufe\n", op, n);
    evermore::test::progress("sprite_anim_calls", equal, calls);
}
