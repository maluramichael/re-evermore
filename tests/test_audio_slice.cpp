// Slice audio in game order (docs/slice.md) compared with the original. Each song and its effects from
// driver entry (reimplementation against original driver), then the whole sequence of song changes in engine
// audio (audio/sound) against Mesen2 dumps. Dumps: <rom folder>/../apu/slice/ (slice run with oracle inputs)
// and apu/attract/ (no input, song 37), created by soe.spc_slice in secret-of-evermore-re.
#include "os_compat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "audio/song_data.h"
#include "audio/sound.h"
#include "audio/title_sound.h"
#include "audio_compare.h"
#include "audio_oracle.h"
#include "check.h"
#include "game/game_audio.h"
#include "game/menu_stages.h"
#include "support.h"

using namespace evermore;
using evermore::test::apu_dir;
using evermore::test::check;
using evermore::test::progress;
using evermore::test::skip;

namespace {

// One driver entry in the run and the SNES CPU writes until the next jump to the loader.
struct Segment {
    int n = 0, frame = 0, song = 0;
    std::uint64_t entry = 0;
    long long end = -1;  // Clock of the jump to the loader, -1 if the run ends first.
    std::vector<test::PortWrite> writes;
    std::vector<int> write_frames;
};

std::string field(const std::string& line, const char* key) {
    const size_t p = line.find(key);
    return p == std::string::npos ? std::string() : line.substr(p + std::strlen(key));
}

// ports.txt from tools/mesen/apu_slice.lua contains "entry n=..", "upload .." and port writes.
std::vector<Segment> load_segments(const std::string& dir) {
    std::vector<Segment> out;
    std::ifstream f(dir + "ports.txt");
    std::string line;
    Segment* cur = nullptr;
    while (evermore::test::read_line(f, line)) {
        if (line.rfind("entry ", 0) == 0) {
            Segment& s = out.emplace_back();
            s.n = std::atoi(field(line, "n=").c_str());
            s.frame = std::atoi(field(line, "frame=").c_str());
            s.song = std::atoi(field(line, "song=").c_str());
            s.entry = std::strtoull(field(line, "spccycle=").c_str(), nullptr, 10);
            cur = &s;
        } else if (line.rfind("upload ", 0) == 0) {
            if (cur) cur->end = std::atoll(field(line, "spccycle=").c_str());
            cur = nullptr;
        } else if (cur) {
            if (const auto w = test::parse_port_line(line)) {
                cur->writes.push_back(*w);
                cur->write_frames.push_back(std::atoi(field(line, "frame=").c_str()));
            }
        }
    }
    return out;
}

std::string label_of(const Segment& s) {
    return "Einsprung " + std::to_string(s.n) + " (Bild " + std::to_string(s.frame) + ", Lied " +
           std::to_string(s.song) + ")";
}

// Compare the reimplementation with the original driver for each segment from first until the jump to the loader
// (otherwise 60 s). A missing log skips the test. A present log must have at least expected segments.
void check_segments(const std::string& dir, int first, int expected, int& exact, int& total) {
    if (!test::require_dump(dir + "ports.txt", "Port-Protokoll")) return;
    const std::vector<Segment> segs = load_segments(dir);
    char only[16] = {};  // EVERMORE_AUDIO_SEGMENT=<n> limits the comparison to one segment during reimplementation.
    const int only_n = GetEnvironmentVariableA("EVERMORE_AUDIO_SEGMENT", only, sizeof(only)) > 0 ? std::atoi(only) : 0;
    char cov_path[MAX_PATH] = {};  // EVERMORE_AUDIO_COVERAGE=<file> records the original's instruction addresses.
    const bool coverage = GetEnvironmentVariableA("EVERMORE_AUDIO_COVERAGE", cov_path, MAX_PATH) > 0;
    std::vector<std::uint32_t> hits(coverage ? 0x10000 : 0, 0);
    test::CompareOptions opt;
    if (coverage) opt.coverage = &hits;
    for (const Segment& s : segs) {
        if (only_n ? s.n != only_n : s.n < first) continue;
        const test::ApuDump start = test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_");
        if (!start.ok) return skip("Abzug e" + std::to_string(s.n) + " fehlt oder ist unvollständig in " + dir);
        const auto from = static_cast<long long>(s.entry);
        const auto n = static_cast<std::size_t>(s.end > from ? (s.end - from) / 64 : 32040 * 60);
        ++total;
        if (test::compare_driver(label_of(s), start, s.writes, n, opt)) ++exact;
    }
    if (!only_n)
        check(total >= expected,
              std::to_string(total) + " of at least " + std::to_string(expected) + " segments in the log");
    if (FILE* fc = coverage ? std::fopen(cov_path, "wb") : nullptr) {
        for (size_t pc = 0; pc < hits.size(); ++pc)
            if (hits[pc]) std::fprintf(fc, "%04zX %u\n", pc, hits[pc]);
        std::fclose(fc);
    }
}

}  // namespace

// All songs and effects in slice order: for each driver entry after an upload, compare against the original
// driver until the next upload using the commands sent by the game during the slice run.
// The first jump to $0700 (frame 311) runs the 212-byte loader uploaded before the driver. Entry
// 2 (frame 325) starts the driver without song data. ESA is still 0 and DSP echo writes into
// the zero page, changing table pointer $00/$01 while the driver runs. The driver then reads I/O registers through
// [$00]+Y (at the original bus clock in the reimplementation). Comparison starts at entry 2.
EVERMORE_TEST_DATA(audio_slice_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!test::require_dump(dir + "e2_aram.bin", "Slice-Abzug (soe.spc_slice)")) return;
    int exact = 0, total = 0;
    check_segments(dir, 2, 18, exact, total);
    char only[4] = {};  // EVERMORE_AUDIO_SEGMENT limits coverage to one part, so omit the progress count.
    if (GetEnvironmentVariableA("EVERMORE_AUDIO_SEGMENT", only, sizeof(only)) == 0)
        progress("audio_slice_segments", exact, total);
}

// With no input, the title screen times out, followed by song 37 (entry 5 of the no-input run; 1 to 3 match the slice,
// and at entry 4 the title runs longer and fades out).
EVERMORE_TEST_DATA(audio_attract_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "attract/";
    if (!test::require_dump(dir + "e5_aram.bin", "Abzug ohne Eingabe (soe.spc_slice --attract)")) return;
    int exact = 0, total = 0;
    check_segments(dir, 4, 2, exact, total);
}

namespace {

// Sound RAM can differ at entry in regions the driver clears ($109F) or uses as its stack,
// because the loader leaves data there.
bool cleared_by_driver(int a) {
    return a < 0x0700 || (a >= 0xFC00 && a < 0xFE00) || a >= 0xFF00;
}

// Engine APU state at entry compared with the original dump at the same point.
void check_entry(audio::Apu& apu, const std::string& dir, const Segment& s) {
    test::ApuDump d = test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_");
    if (!d.ok) return skip("Abzug e" + std::to_string(s.n) + " fehlt oder ist unvollständig in " + dir);
    for (int a = 0; a < 0x10000; ++a)
        if (cleared_by_driver(a)) d.aram[static_cast<size_t>(a)] = apu.ram[a];
    // Timer counters and outputs freeze when the loader disables the timers (the timing depends on the SNES CPU
    // upload). The driver resets both when enabling the timers ($0700: $F1 = $87).
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        d.state[k + "stage2"] = std::to_string(apu.timer[t].stage2);
        d.state[k + "output"] = std::to_string(apu.timer[t].output);
    }
    // During upload the DSP keeps decoding released voices from sound RAM as the SNES CPU overwrites it a byte at a
    // time. The engine writes all song data at the end. Buffer, BRR position and ENDX therefore differ for silent
    // voices. check_chain_pcm verifies whether those differences reach the output. At power-on Mesen2 reports FLG = 0,
    // while the engine uses $E0 like ares (reset, mute, echo writes disabled). Output from entry 2 still matches bit
    // for bit (audio_title_sound_matches_original).
    const auto upload_only = [](const std::string& line) {
        for (const char* k :
             {"voices[", "brrHeader", "brrData", "voiceEndBuffer", "dsp[124]", "dsp[108]: ist 224, Mesen 0"})
            if (line.find(k) != std::string::npos) return true;
        return false;
    };
    std::string msg = "Ton der Engine beim " + label_of(s) + " gleich dem Original (ohne Stimmen-Innenzustand)";
    bool same = true;
    for (const std::string& line : test::diff_apu(apu, d))
        if (!upload_only(line)) {
            same = false;
            msg += "\n       " + line;
        }
    check(same, msg);
}

}  // namespace

namespace {

// Compare output for each segment with the original (reference APU from the entry dump, same commands).
// Output must match bit for bit until the next upload.
void check_chain_pcm(const std::string& dir, const std::vector<const Segment*>& order,
                     const std::vector<std::size_t>& entry_sample, const std::vector<std::int16_t>& ours) {
    for (size_t i = 0; i < order.size() && i < entry_sample.size(); ++i) {
        const Segment& s = *order[i];
        // Until the next upload, or 60 s for the last song (as in check_segments).
        const auto from_cycle = static_cast<long long>(s.entry);
        const auto n = static_cast<std::size_t>(s.end > from_cycle ? (s.end - from_cycle) / 64 : 32040 * 60);
        test::ApuOracle o;
        o.load(test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_"));
        o.set_port_log(s.writes);
        o.run_samples(n);
        const size_t from = entry_sample[i];
        const size_t len = std::min({n * 2, o.apu.samples.size(), ours.size() - std::min(ours.size(), from)});
        size_t first = len;
        for (size_t k = 0; k < len; ++k)
            if (ours[from + k] != o.apu.samples[k]) {
                first = k;
                break;
            }
        check(len == n * 2 && first == len,
              "engine output in " + label_of(s) + " matches bit for bit (" + std::to_string(len / 2) + " samples" +
                  (first < len ? ", first difference at sample " + std::to_string(first / 2) : "") + ")");
    }
}

}  // namespace

// Full sequence in engine audio (audio::Sound): start from the dump at entry 3, then use only the timed SNES CPU
// commands and each upload's end. Song data comes from extraction. At every later entry,
// the audio chip must match the original (sound RAM with echo buffer, DSP registers and
// internal state, timers). Together with audio_slice_matches_original, this checks every song change, fade-out and
// effect over music bit for bit. It also checks the scene time base: through entry 8 each
// write from frame F is in [frame_master(F), frame_master(F + 1)). From frame 12650 (lab), 181 of the 6004
// writes, all in entries 9 to 19, can occur up to 0.094 frames earlier (lines 196 to 224) and already carry the
// next frame number. Writes just after frame wrap stay at lines 225.0 to 225.5, so the time base
// stays stable. The main loop may be running in lag frames (unverified). Later scene command tables therefore
// need a signed offset or a frame derived from the master clock.
EVERMORE_TEST_DATA(audio_sound_chain_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!test::require_dump(dir + "e3_aram.bin", "Slice-Abzug (soe.spc_slice)")) return;
    if (!test::require_dump(dir + "ports.txt", "Port-Protokoll")) return;
    const std::vector<Segment> segs = load_segments(dir);
    char from_env[8] = {};  // EVERMORE_AUDIO_CHAIN_FROM=<n> starts the sequence at entry n for debugging.
    const int first =
        GetEnvironmentVariableA("EVERMORE_AUDIO_CHAIN_FROM", from_env, sizeof(from_env)) > 0 ? std::atoi(from_env) : 3;
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    check(test::load_apu_state(test::load_apu_dump(dir + "e" + std::to_string(first) + "_"), snd.apu()),
          "dump e" + std::to_string(first) + " loaded");
    int frames_ok = 0, frames_all = 0;
    std::size_t next = 0;
    for (const Segment& s : segs) {
        if (s.n < first) continue;
        snd.upload_done(s.entry, s.song);
        for (size_t i = 0; i < s.writes.size(); ++i) {
            snd.write_port(s.writes[i].target, s.writes[i].port, s.writes[i].value);
            if (s.n > 8) continue;
            const double mc = s.writes[i].target / audio::kClockRatio;
            const int f = s.write_frames[i];
            ++frames_all;
            if (mc >= static_cast<double>(audio::frame_master(f)) &&
                mc < static_cast<double>(audio::frame_master(f + 1)))
                ++frames_ok;
        }
    }
    check(frames_ok == frames_all, "time base: " + std::to_string(frames_ok) + " of " + std::to_string(frames_all) +
                                       " writes through entry 8 in their logged frame");
    std::vector<const Segment*> order;
    for (const Segment& s : segs)
        if (s.n >= first) order.push_back(&s);
    if (order.empty()) return skip("Port-Protokoll ohne Einsprung " + std::to_string(first) + " in " + dir);
    if (first == 3) check(order.size() >= 17, "entries 3 through 19 in the log (" + std::to_string(order.size()) + ")");
    std::vector<std::size_t> entry_sample;  // Index into snd.apu().samples at each entry.
    snd.on_enter = [&] {
        if (next > 0 && next < order.size()) check_entry(snd.apu(), dir, *order[next]);
        entry_sample.push_back(snd.apu().samples.size());
        ++next;
    };
    if (order.back()->end > 0)
        snd.run_until(static_cast<std::uint64_t>(order.back()->end));
    else
        snd.run_until(order.back()->entry + 64ull * 32040 * 61);
    check(snd.unsupported_pc() == 0, "all driver paths implemented");
    check(next == order.size(),
          "all " + std::to_string(order.size()) + " entries reached (" + std::to_string(next) + ")");
    check_chain_pcm(dir, order, entry_sample, snd.apu().samples);
}

// evermore.exe from power-on: engine audio without any dump (audio chip in its power-on state and only extracted
// data), driven by send_title_sound as in evermore.exe. Compare every entry with the original and the output of each
// segment bit for bit, including 60 s of song 37.
EVERMORE_TEST_DATA(audio_title_sound_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "attract/";
    if (!test::require_dump(dir + "e5_aram.bin", "Abzug ohne Eingabe (soe.spc_slice --attract)")) return;
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    audio::send_title_sound(snd);
    std::vector<const Segment*> order;
    const std::vector<Segment> segs = load_segments(dir);
    for (const Segment& s : segs)
        if (s.n >= 2) order.push_back(&s);
    if (order.size() != 4) return skip("Port-Protokoll ohne Einsprung 2 bis 5 in " + dir);
    const Segment& last = *order.back();
    std::vector<std::size_t> entry_sample;
    snd.on_enter = [&] {
        const size_t i = entry_sample.size();
        if (i < order.size()) check_entry(snd.apu(), dir, *order[i]);
        entry_sample.push_back(snd.apu().samples.size());
    };
    snd.run_until(last.end > 0 ? static_cast<std::uint64_t>(last.end) : last.entry + 64ull * 32040 * 61);
    check(snd.unsupported_pc() == 0, "all driver paths implemented");
    check(entry_sample.size() == order.size(), "all entries reached");
    check_chain_pcm(dir, order, entry_sample, snd.apu().samples);
}

namespace {

// target of the port 0 write for the first (last = false) or last command cmd in the segment, -1 if there is none.
// p0 receives the value written to port 0.
double command_target(const Segment& s, std::uint8_t cmd, bool last, int* p0 = nullptr) {
    double found = -1;
    double port0 = -1;
    int value0 = -1;
    for (const test::PortWrite& w : s.writes) {
        if (w.port == 0) {
            port0 = w.target;
            value0 = w.value;
        }
        if (w.port == 3 && w.value == cmd) {
            found = port0;
            if (p0) *p0 = value0;
            if (!last) break;
        }
    }
    return found;
}

}  // namespace

// play_song schedules audio without exact game-logic timing: estimated upload (upload_master) and command $02
// kCommand02Delay after entry. Compare both for each song change in the slice run and check execution too.
EVERMORE_TEST_DATA(audio_play_song_estimate) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!test::require_dump(dir + "ports.txt", "Port-Protokoll")) return;
    const std::vector<Segment> segs = load_segments(dir);
    if (segs.size() < 4) return skip("Port-Protokoll ohne Liedwechsel in " + dir);
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    const double frame = static_cast<double>(audio::kMasterPerFrame) * audio::kClockRatio;
    double worst_upload = 0, worst_02 = 0, worst_06 = 0;
    int uploads = 0, start_param_ok = 0;
    for (size_t i = 1; i < segs.size(); ++i) {
        const Segment& s = segs[i];
        if (s.n < 4) continue;  // Start at song 1. The game loads the driver and song 0 at power-on.
        const double cmd0e = command_target(segs[i - 1], 0x0E, true);
        const double cmd02 = command_target(s, 0x02, false);
        if (cmd0e < 0 || cmd02 < 0) continue;
        const double estimate = cmd0e + static_cast<double>(snd.upload_master(s.song)) * audio::kClockRatio;
        worst_upload = std::max(worst_upload, std::abs(estimate - static_cast<double>(s.entry)) / frame);
        worst_02 = std::max(
            worst_02, std::abs(cmd02 - static_cast<double>(s.entry) - static_cast<double>(audio::kCommand02Delay)));
        int p06 = -1;
        const double cmd06 = command_target(s, 0x06, false, &p06);
        if (p06 == s.song - 1) ++start_param_ok;
        worst_06 = std::max(
            worst_06, std::abs((cmd06 - cmd02) / audio::kClockRatio - static_cast<double>(audio::kCommand06Delay)));
        ++uploads;
    }
    check(uploads >= 16, std::to_string(uploads) + " song changes with $0E and $02 in the log");
    check(worst_upload <= 0.35, "estimated upload within 0.35 frames (" + std::to_string(worst_upload) + ")");
    check(worst_02 <= 512,
          "command $02 kCommand02Delay after entry, within 8 samples (" + std::to_string(worst_02) + " half clocks)");
    check(start_param_ok == uploads, "command $06 with song - 1 at each song change (" +
                                         std::to_string(start_param_ok) + " of " + std::to_string(uploads) + ")");
    check(worst_06 <= 1400,
          "command $06 kCommand06Delay after $02, within 1400 master clocks (" + std::to_string(worst_06) + ")");

    // Without a driver nothing is scheduled. With a driver, send $0E, enter at the estimate and accept $02.
    check(!snd.play_song(audio::frame_master(400), 0), "play_song rejected without a loaded driver");
    snd.upload_done(segs[1].entry, -1);  // Driver as at power-on (entry 2).
    const std::uint64_t mc = audio::frame_master(326);
    check(snd.play_song(mc, 0), "play_song with a loaded driver");
    std::vector<std::uint64_t> entries;
    snd.on_enter = [&] { entries.push_back(snd.apu().cycle); };
    const auto expected =
        static_cast<std::uint64_t>(static_cast<double>(mc + snd.upload_master(0)) * audio::kClockRatio);
    snd.run_until(expected + 2 * static_cast<std::uint64_t>(frame));
    check(entries.size() == 2 && entries[1] >= expected && entries[1] < expected + 64,
          "entry for song 0 at the estimated time");
    check(snd.apu().ram[0xED] == 2, "command $02 accepted after upload (counter 2 in $ED)");
    check(snd.unsupported_pc() == 0, "all driver paths implemented");
}

// Game audio (game::GameAudio) as in the game with -hz 50: power-on through frame 379 from the title script,
// then the title scene commands (here from the port recording with START at frame 2153, matching the scene per
// tests/test_title.cpp, title_sound_commands_match_ports) and scene song requests (title from 422,
// name entry from 2187). Advance once per logic frame and pull samples from the buffer as audio output would.
//  1. Through frame 2187, bit-exact against a reference that gets the same commands and song 1 via Sound::play_song_at:
//     GameAudio forwards everything unchanged and in game order (zero tolerance, both sides estimate
//     upload time the same way).
//  2. Compared with the measured title script, only the upload estimate differs. Entry for song 1 must be within
//     kUploadEstimateTolerance (sound.h: linear approximation across the 16 song changes, within 0.34 frames).
EVERMORE_TEST_DATA(audio_game_audio_follows_scenes) {
    constexpr int kTitleSong = 1, kTitleSongFrame = 422, kNameSongFrame = 2187;  // Songs as in test_game.cpp.
    constexpr double kUploadEstimateTolerance = 0.34;                            // Frames.
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    const auto ports = test::load_port_commands(rom_dir + "/../apu/slice/ports.txt", 380, kNameSongFrame);
    if (ports.empty()) return skip("kein Port-Mitschnitt unter " + rom_dir + "/../apu/slice");
    game::GameAudio ga(rom, false, game::kPalLogicHz);  // Fresh engine build in its power-on state.
    audio::Sound& snd = *ga.sound();
    std::vector<std::uint64_t> entries;
    snd.on_enter = [&] { entries.push_back(snd.apu().cycle); };
    audio::Sound ref(audio::extract_songs(rom));
    audio::send_title_frames(ref, 0, 379);
    ga.song(0);
    std::vector<std::int16_t> a, step;
    std::size_t k = 0;
    for (int f = 2; f <= 2400; ++f) {  // Frame 1 is power-on, and each step advances to the next frame.
        // Same order as Game::run_steps: commands for the step, then the song, then the step itself.
        for (; k < ports.size() && ports[k].frame == f; ++k) {
            ga.command(ports[k]);
            ref.send(f, ports[k].cmd, ports[k].p0, ports[k].p1);
        }
        if (f == kTitleSongFrame) {
            ga.song(kTitleSong);
            ref.play_song_at(f, kTitleSong);
        }
        if (f == kNameSongFrame) ga.song(game::kNameSong);
        ga.step(false);
        step.resize(ga.samples().size() * 2);
        ga.samples().pull(step.data(), step.size() / 2);
        a.insert(a.end(), step.begin(), step.end());
    }
    const auto change = audio::apu_cycle(audio::frame_master(kNameSongFrame));
    ref.run_until(change);
    const auto n = static_cast<std::ptrdiff_t>(change / 64 * 2);
    const std::vector<std::int16_t>& b = ref.apu().samples;
    const bool long_enough = static_cast<std::ptrdiff_t>(a.size()) >= n && static_cast<std::ptrdiff_t>(b.size()) >= n;
    const auto first = long_enough ? std::mismatch(a.begin(), a.begin() + n, b.begin()).first - a.begin() : 0;
    check(long_enough && first == n,
          "bit-exact through frame 2187 against the reference with the same commands (" + std::to_string(n / 2) +
              " samples" + (first < n ? ", first difference at " + std::to_string(first / 2) : std::string()) + ")");
    audio::Sound title(audio::extract_songs(rom));
    std::vector<std::uint64_t> measured;
    title.on_enter = [&] { measured.push_back(title.apu().cycle); };
    audio::send_title_sound(title);
    title.run_until(change);
    const double cycles_per_frame = static_cast<double>(audio::kMasterPerFrame) * audio::kClockRatio;
    const double off = entries.size() >= 3 && measured.size() >= 3
                           ? (static_cast<double>(entries[2]) - static_cast<double>(measured[2])) / cycles_per_frame
                           : 99.0;
    check(std::abs(off) <= kUploadEstimateTolerance,
          evermore::format("song 1 entry differs from the measured frame by {:+.3f} (tolerance {:.2f})", off,
                           kUploadEstimateTolerance));
    // Steps through frame 2400 cover the upload of song 22 (just over 75 frames).
    check(entries.size() == 4, "driver and songs 0, 1 and 22 loaded (" + std::to_string(entries.size()) + " entries)");
    check(snd.apu().ram[0xED] == 3, "commands $02 and $06 accepted after upload (counter 3 in $ED)");
    check(snd.unsupported_pc() == 0, "all driver paths implemented");
}
