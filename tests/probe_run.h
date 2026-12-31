#pragma once
// Die Engine neben einem Mitschnitt von tools/oracle/death_watch.lua (tests/test_death.cpp, tests/test_attacks.cpp,
// tests/test_finds.cpp):
// Einstieg aus dem Zustand eines Bilds, dann Durchlauf für Durchlauf über den Zähler $0B19. Aus dem Mitschnitt kommen
// Tasten, Pokes, der Zufall vor den Figuren und die Weite der Wegsuche (docs/architecture.md, Punkt 6).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "core/format.h"
#include "core/span.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "fight_frames.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/image.h"
#include "gfx/ppu.h"
#include "gfx/ppu_render.h"
#include "scene/game_over.h"
#include "script/memory.h"
#include "script/vm.h"
#include "support.h"

namespace evermore::test {

struct Recording {
    std::filesystem::path dir;
    Trace trace;
    FightFrames frames;
    std::map<int, std::uint16_t> tick_of;        // Bild -> $0B19 am Ende
    std::map<std::uint16_t, int> first, last;    // Takt -> erstes und letztes Bild
    std::map<std::uint16_t, std::uint64_t> rng;  // Takt -> Zufall vor den Figuren
    std::map<int, std::array<std::uint16_t, 256>> cgram;
    std::map<int, IdleSearch> search;  // Bild -> Leerlaufschleife; ältere Mitschnitte haben keine

    // extra: the ranges of DTH_EXTRA, in its order.
    bool load(const std::filesystem::path& from, const std::vector<FightFrames::Range>& extra = {}) {
        dir = from;
        std::vector<FightFrames::Range> ranges = {{0x1400, 0x147F}};
        ranges.insert(ranges.end(), extra.begin(), extra.end());
        if (!read_trace(dir / "trace.csv", trace) || !frames.load(dir / "frames.bin", ranges)) return false;
        std::ifstream in(dir / "trace.csv");
        std::string line;
        evermore::test::read_line(in, line);  // Kopf, der Takt steht in der letzten Spalte
        while (evermore::test::read_line(in, line)) {
            const int frame = std::stoi(line);
            const auto tick = static_cast<std::uint16_t>(std::stoul(line.substr(line.rfind(',') + 1)));
            tick_of[frame] = tick;
            first.try_emplace(tick, frame);
            last[tick] = frame;
        }
        std::ifstream figures(dir / "figures.txt");
        for (int frame = 0; evermore::test::read_line(figures, line);) {
            std::istringstream s(line);
            std::string tick, words;
            s >> frame >> tick >> words;
            rng[static_cast<std::uint16_t>(std::stoul(tick, nullptr, 16))] = std::stoull(words, nullptr, 16);
        }
        std::vector<std::uint8_t> data;
        if (read_file(dir / "cgram.bin", data))
            for (std::size_t at = 0; at + 4 + 512 <= data.size(); at += 4 + 512)
                for (std::size_t i = 0; i < 256; ++i)
                    cgram[static_cast<int>(peek_u32(data, at))][i] = peek_u16(data, at + 4 + 2 * i);
        search = load_idle_search(dir / "search.txt");
        return !tick_of.empty() && !rng.empty() && !cgram.empty();
    }
};

// state_<frame>_{vram,cgram,oam}.bin über s.
inline bool load_recorded_state(const std::filesystem::path& dir, int frame, PpuState& s) {
    const std::string stem = "state_" + std::to_string(frame) + "_";
    std::vector<std::uint8_t> vram, cgram, oam;
    if (!read_file(dir / (stem + "vram.bin"), vram) || !read_file(dir / (stem + "cgram.bin"), cgram) ||
        !read_file(dir / (stem + "oam.bin"), oam) || vram.size() != s.vram.size() || cgram.size() != 512 ||
        oam.size() != s.oam.size())
        return false;
    s.vram = vram;
    for (std::size_t i = 0; i < s.cgram.size(); ++i) s.cgram[i] = peek_u16(cgram, 2 * i);
    std::copy(oam.begin(), oam.end(), s.oam.begin());
    return true;
}

// Sprites, die anders sind. Versteckte (y 224) dürfen in Größe und neuntem x-Bit abweichen: die Bits stammen von
// früheren Bildern.
inline int oam_differs(const PpuState& got, const PpuState& want) {
    int differ = 0;
    for (std::size_t i = 0; i < 128; ++i) {
        const bool low = !std::equal(got.oam.begin() + 4 * i, got.oam.begin() + 4 * i + 4, want.oam.begin() + 4 * i);
        const int bits = (got.oam[512 + i / 4] ^ want.oam[512 + i / 4]) >> (2 * (i % 4)) & 3;
        differ += low || (bits != 0 && want.oam[4 * i + 1] != 0xE0);
    }
    return differ;
}

// Pixels of the image that are not those of a shot_<frame>.rgb.
inline int pixels_that_differ(const Image& image, const std::vector<std::uint8_t>& rgb) {
    int pixels = 0;
    for (std::size_t i = 0; i < image.pixels.size() && 3 * i + 2 < rgb.size(); ++i) {
        const std::uint32_t expected = 0xFF000000u | rgb[3 * i] << 16 | rgb[3 * i + 1] << 8 | rgb[3 * i + 2];
        pixels += image.pixels[i] != expected;
    }
    return pixels;
}

// Bild gleich dem Original: Pixel, OAM und CGRAM im Bild frame des Mitschnitts.
inline void compare_picture(const std::filesystem::path& dir, int frame, const PpuState& got) {
    PpuState want = got;
    std::vector<std::uint8_t> rgb;
    if (!load_recorded_state(dir, frame, want) || !read_file(dir / evermore::format("shot_{}.rgb", frame), rgb))
        return check(false, evermore::format("state_{} und shot_{} liegen unter {}", frame, frame, dir.string()));
    const int pixels = pixels_that_differ(render(got), rgb);
    int colors = 0;
    const int oam = oam_differs(got, want);
    for (std::size_t i = 0; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(pixels == 0 && oam == 0 && colors == 0,
          evermore::format("Bild {}: {} Pixel anders, {} Sprites, CGRAM {} Farben", frame, pixels, oam, colors));
}

struct Poke {
    int frame;  // am Ende dieses Bilds im Original
    std::size_t at;
    std::uint16_t value;
    bool combine;  // verodern
};

// Der Lauf: die Karte map ab dem Zustand wram/base am Ende von Bild entry.
class ProbeRun {
public:
    ProbeRun(const game::GameData& data, const Recording& rec, int map, int entry, std::vector<Poke> pokes,
             evermore::span<const std::uint8_t> wram, const PpuState& base)
        : rec_(rec),
          pokes_(std::move(pokes)),
          stage_(std::make_unique<game::FieldStage>(data, *data.room(map), entry, wram, base, true)) {
        stage_->set_pass_seam([this](script::Vm& vm) { before_figures(vm); },
                              [this](evermore::span<const std::uint8_t> w, int done) { return searches(w, done); });
    }
    bool playable() const { return stage_->actors() != nullptr; }
    game::FieldStage& stage() { return *stage_; }
    const game::FieldStage& stage() const { return *stage_; }
    std::unique_ptr<game::FieldStage> release() { return std::move(stage_); }
    Bytes wram() const { return stage_->wram(); }
    std::uint16_t tick() const { return peek_u16(wram(), script::kTick); }
    const GameOver* over() const { return stage_->script_map()->game_over(); }
    // Die Tasten des Bilds, in dem der Durchlauf des nächsten Takts im Original begann.
    std::uint16_t keys() const {
        const auto it = rec_.first.find(static_cast<std::uint16_t>(tick() + 1));
        if (it == rec_.first.end()) return 0;
        const auto held = rec_.trace.held.find(it->second);
        return held == rec_.trace.held.end() ? 0 : held->second;
    }
    // The last frame of the original in the pass of the engine; 0 when the recording lacks it.
    int frame() const {
        const auto it = rec_.last.find(tick());
        return it == rec_.last.end() ? 0 : it->second;
    }
    void step(std::uint16_t buttons) { stage_->step(buttons); }
    // Das WRAM des Originals am Ende des Durchlaufs mit dem Takt der Engine.
    const std::vector<std::uint8_t>* want() const {
        const auto it = rec_.last.find(tick());
        return it == rec_.last.end() ? nullptr : rec_.frames.at(it->second);
    }

private:
    const IdleSearch* search_of(std::uint16_t tick) const {
        const auto frame = rec_.last.find(tick);
        if (frame == rec_.last.end()) return nullptr;
        const auto it = rec_.search.find(frame->second);
        return it == rec_.search.end() ? nullptr : &it->second;
    }
    // So viele Runden wie im Original; ohne search.txt, bis Zeiger und Zufall stehen wie am Bildende.
    bool searches(evermore::span<const std::uint8_t> wram, int done) const {
        const std::uint16_t tick = peek_u16(wram, script::kTick);
        if (const IdleSearch* s = search_of(tick)) return done < s->rounds;
        const auto it = rec_.last.find(tick);
        const auto* want = it == rec_.last.end() ? nullptr : rec_.frames.at(it->second);
        return want ? search_on(*want, wram, done) : done < kSearchRound;
    }
    void before_figures(script::Vm& vm) {
        const std::uint16_t now = vm.r16(script::kTick);
        if (const auto it = rec_.rng.find(now); it != rec_.rng.end()) set_trace_rng(vm, it->second);
        if (const IdleSearch* s = search_of(now); s && s->rounds > 0) {
            vm.w16(kWramSearchBlock, s->block);
            vm.w16(kWramSearchPhase, s->phase);
        }
        const auto started = rec_.first.find(now);
        if (started == rec_.first.end()) return;
        // The engine has no lost frames, so its count of the NMIs falls behind the one of the original.
        if (const auto* memory = rec_.frames.at(started->second))
            vm.w16(script::kNmiCount, peek_u16(*memory, script::kNmiCount));
        const auto done = [&](const Poke& p) {
            if (started->second <= p.frame) return false;
            const auto at = static_cast<std::uint32_t>(p.at);
            vm.w16(at, p.combine ? static_cast<std::uint16_t>(vm.r16(at) | p.value) : p.value);
            return true;
        };
        pokes_.erase(std::remove_if(pokes_.begin(), pokes_.end(), done), pokes_.end());
    }

    const Recording& rec_;
    std::vector<Poke> pokes_;
    std::unique_ptr<game::FieldStage> stage_;
};

}  // namespace evermore::test
