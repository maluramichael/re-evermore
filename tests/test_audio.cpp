// Ton: S-DSP (third_party/snes_dsp), Referenz-APU (audio_oracle), Nachbau des Treibers, Extraktion und Ton der
// Engine (engine/audio). Die Fälle mit Spieldaten brauchen neben der ROM die APU-Abzüge aus Mesen2 unter
// <rom-ordner>/../apu (tools/mesen/apu_dump.lua in secret-of-evermore-re, nicht im Repo). Die Lieder des Slices
// prüft test_audio_slice.cpp.
#include "os_compat.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "core/format.h"

#include "audio/song_data.h"
#include "audio/sound.h"
#include "audio/title_sound.h"
#include "audio_compare.h"
#include "audio_oracle.h"
#include "check.h"
#include "core/background.h"
#include "core/utf8.h"
#include "game/clock.h"
#include "game/game_audio.h"
#include "re/audio_output.h"
#include "re/file.h"
#include "re/wave.h"
#include "scene/sound_command.h"
#include "snes_dsp.h"
#include "support.h"

using namespace evermore;
using evermore::test::apu_dir;
using evermore::test::check;
using evermore::test::hex;
using evermore::test::skip;

namespace {

// A 16 bit stereo WAV file of the interleaved samples lr, for listening to test output.
bool save_stereo_wav(const std::wstring& path, const std::vector<std::int16_t>& lr) {
    return re::write_file(narrow(path), re::encode_wav(lr.data(), lr.size() / 2, 2, audio::kSampleRate));
}

// Changes the port log of song 1: command $06 (start song) gets the number of another song.
void start_song_instead(std::vector<test::PortWrite>& writes, int song) {
    test::PortWrite* parameter = nullptr;
    for (test::PortWrite& w : writes) {
        if (w.port == 0) parameter = &w;
        if (w.port == 3 && w.value == 0x06 && parameter) parameter->value = static_cast<std::uint8_t>(song - 1);
    }
}

// The sound of the game without a device: a song or silence, effects over it, and what comes out.
class Player {
public:
    explicit Player(const std::vector<std::uint8_t>& rom) : audio(rom, kDevice, game::kPalLogicHz) {
        audio.reset(kPowerOn);
    }
    void effect() { audio.command({0, kSoundSfx, 0x02, 0}); }
    // Samples of the next PAL frames.
    std::vector<std::int16_t> play(int frames) {
        std::vector<std::int16_t> out;
        for (int i = 0; i < frames; ++i) {
            audio.step(false);
            const std::size_t at = out.size(), fresh = audio.samples().size();
            out.resize(at + fresh * 2);
            audio.samples().pull(out.data() + at, fresh);
        }
        return out;
    }
    // A song over kStart frames (upload and start included), then an effect over it.
    std::vector<std::int16_t> song_with_effect() {
        audio.song(kSong);
        std::vector<std::int16_t> out = play(kStart);
        effect();
        const std::vector<std::int16_t> rest = play(kRest);
        out.insert(out.end(), rest.begin(), rest.end());
        return out;
    }

    static constexpr int kSong = 23;  // map 70 after the prologue
    static constexpr int kStart = 240, kRest = 200;
    game::GameAudio audio;

private:
    static constexpr bool kDevice = false, kPowerOn = false;
};

int peak(const std::vector<std::int16_t>& pcm) {
    int top = 0;
    for (const std::int16_t v : pcm) top = std::max(top, std::abs(static_cast<int>(v)));
    return top;
}

}  // namespace

// BRR-Dekoder und Hüllkurve des DSP an einem synthetischen Sample: ein Block mit Filter 0, Verschiebung 12,
// Nibble 1 ergibt 0x800 (12 Bit links, dann 1 rechts) und nach dem Abschneiden auf 15 Bit 0x1000 im Puffer.
EVERMORE_TEST(dsp_brr_direct_gain) {
    static std::uint8_t ram[0x10000] = {};
    // DIR auf Seite 2, Quelle 0 zeigt auf 0x1000 (Start und Schleife)
    ram[0x200] = 0x00;
    ram[0x201] = 0x10;
    ram[0x202] = 0x00;
    ram[0x203] = 0x10;
    ram[0x1000] = 0xC3;  // Verschiebung 12, Filter 0, Schleife, Ende
    for (int i = 1; i < 9; ++i) ram[0x1000 + i] = 0x11;
    snes_dsp::Dsp dsp(ram);
    dsp.reset();
    dsp.write(0x6C, 0x20);  // FLG: kein Reset, nicht stumm, Echo-Schreiben aus
    dsp.write(0x5D, 0x02);  // DIR
    dsp.write(0x00, 0x7F);  // VOL L
    dsp.write(0x01, 0x7F);  // VOL R
    dsp.write(0x02, 0x00);
    dsp.write(0x03, 0x10);  // Tonhöhe 0x1000 = 32 kHz
    dsp.write(0x04, 0x00);  // Quelle 0
    dsp.write(0x05, 0x00);  // GAIN-Modus
    dsp.write(0x07, 0x7F);  // direkte Hüllkurve 0x7F0
    dsp.write(0x0C, 0x7F);
    dsp.write(0x1C, 0x7F);
    dsp.write(0x4C, 0x01);  // KON Stimme 0
    std::vector<std::int16_t> out;
    for (int i = 0; i < 32 * 64; ++i) {
        dsp.step();
        if (dsp.sample_ready()) {
            out.push_back(dsp.sample_left());
            dsp.clear_sample();
        }
    }
    check(out.size() == 64, "64 Samples in 64*32 Schritten");
    check(dsp.s.voice[0].buffer[0] == 0x1000, "BRR: Nibble 1 mit Verschiebung 12 ergibt 0x1000 im Puffer");
    check(dsp.s.voice[0].env == 0x7F0, "direkte Hüllkurve 0x7F0");
    // Gleichwert 0x1000 nach Gauß (Summe der vier Gewichte 2048 -> etwa 0x1000), Hüllkurve 0x7F0/0x800,
    // Stimmen- und Hauptlautstärke je 127/128: etwa 0x1000 * 0.99 * 0.99 * 0.99
    const int last = out.empty() ? 0 : out.back();
    check(last > 0xF00 && last < 0x1000, "stetiger Ausgang nach dem Einschwingen: " + std::to_string(last));
}

// Der Nachbau des Soundtreibers (engine/audio/driver) gegen den echten Treiber in der Referenz-APU, beide ab dem
// Abzug beim Einsprung nach dem Hochladen von Lied 1 und mit denselben Kommandos der SNES-CPU (Titelbild samt
// Klang $0A): gleiche Ablaufpunkte, gleiche DSP-Schreibzugriffe und bit-gleiche 32-kHz-Ausgabe über 30 s.
EVERMORE_TEST_DATA(audio_driver_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1_aram.bin", "APU-Abzug")) return;
    std::vector<std::int16_t> ref;
    test::CompareOptions opt;
    opt.reference = &ref;
    test::compare_driver("Lied 1", test::load_apu_dump(dir + "s1_"), test::load_port_log(dir + "s1_ports.txt"),
                         32040 * 30, opt);
    // Ausgabe des echten Treibers zum Anhören (EVERMORE_AUDIO_REF_WAV=<datei>, nicht im Repo)
    wchar_t ref_wav[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"EVERMORE_AUDIO_REF_WAV", ref_wav, MAX_PATH) > 0) save_stereo_wav(ref_wav, ref);
}

// Bit 6 eines Instruments überspringt die Umrechnung der Tonhöhe ($09A4: BBS $4F.6,$09AA). Die Abzüge enthalten kein
// solches Instrument, der Vorspann im Spiel erreicht es aber (Autopilot, Bild 7240): hier bekommen alle Instrumente
// von Lied 1 das Bit, und Nachbau und echter Treiber müssen gleich bleiben.
EVERMORE_TEST_DATA(audio_instrument_without_pitch_conversion) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1_aram.bin", "APU-Abzug")) return;
    test::ApuDump d = test::load_apu_dump(dir + "s1_");
    const std::vector<test::PortWrite> writes = test::load_port_log(dir + "s1_ports.txt");
    constexpr std::size_t kSamples = 32040 * 10;
    // Wo die Instrumente liegen, sagt der Treiber selbst: $0F59 liest das erste Byte über den Zeiger in $20/$21.
    test::ApuOracle probe;
    if (!probe.load(d)) return check(false, "Abzug s1_ gelesen");
    probe.set_port_log(writes);
    std::set<int> records;
    probe.on_exec = [&probe, &records](std::uint16_t pc) {
        if (pc == 0x0F59) records.insert(probe.apu.ram[0x20] | probe.apu.ram[0x21] << 8);
    };
    probe.run_samples(kSamples);
    for (const int at : records) d.aram[static_cast<std::size_t>(at)] |= 0x40;
    std::vector<std::uint32_t> coverage(0x10000);
    test::CompareOptions opt;
    opt.coverage = &coverage;
    test::compare_driver("Lied 1 ohne Tonhöhenumrechnung", d, writes, kSamples, opt);
    const std::uint32_t taken = coverage[0x09A4] - coverage[0x09A7];  // BBS ausgeführt, CALL danach nicht
    check(!records.empty() && taken > 0,
          evermore::format("{} Instrumente geändert, Zweig {} Mal genommen", records.size(), taken));
}

// Song 12 sets a tempo step (event $FA): $0737 adds it up and lets the sequencer run only when the sum overflows. Port
// against the original driver with the sound RAM of the song from the ROM.
EVERMORE_TEST_DATA(audio_tempo_step_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1z_aram.bin", "Abzug mit gelöschtem RAM")) return;
    constexpr int kSong = 12;
    std::string err;
    test::ApuDump start = test::load_apu_dump(dir + "s1z_");
    if (!start.ok) return check(false, "dump s1z_ read");
    check(audio::build_song_aram(test::load_europe_rom(rom_dir), kSong, start.aram.data(), err),
          "sound RAM built " + err);
    std::vector<test::PortWrite> writes = test::load_port_log(dir + "s1z_ports.txt");
    start_song_instead(writes, kSong);
    std::vector<std::uint32_t> coverage(0x10000);
    test::CompareOptions opt;
    opt.coverage = &coverage;
    test::compare_driver("song 12", start, writes, 32040 * 10, opt);
    check(coverage[0x0737] > coverage[0x073E] && coverage[0x073E] > 0,
          evermore::format("tempo step {} times, sequencer {} times", coverage[0x0737], coverage[0x073E]));
}

// The track list holds 20 places: with 21 tracks the place after them stays $FF and $1707 goes straight on to $1713. No
// song of the game has that many, so song 1 gets a head of its own here.
EVERMORE_TEST_DATA(audio_empty_track_place_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1z_aram.bin", "Abzug mit gelöschtem RAM")) return;
    test::ApuDump start = test::load_apu_dump(dir + "s1z_");
    if (!start.ok) return check(false, "dump s1z_ read");
    std::vector<std::uint8_t>& aram = start.aram;
    constexpr std::uint16_t kSongHeads = 0x1EFA, kHead = 0xD300, kTrack = 0xD340;
    constexpr int kTracks = 21;
    const auto put = [&aram](int at, int value) {
        aram[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(value);
        aram[static_cast<std::size_t>(at) + 1] = static_cast<std::uint8_t>(value >> 8);
    };
    put(aram[kSongHeads] | aram[kSongHeads + 1] << 8, kHead);
    aram[kHead] = kTracks;
    for (int i = 0; i < kTracks; ++i) put(kHead + 1 + 2 * i, kTrack);
    std::fill_n(aram.begin() + kTrack, 32, std::uint8_t{0xDF});  // rests of 32 ticks
    aram[kTrack + 32] = 0xF0;                                    // end of the track
    std::vector<std::uint32_t> coverage(0x10000);
    test::CompareOptions opt;
    opt.coverage = &coverage;
    test::compare_driver("21 tracks", start, test::load_port_log(dir + "s1z_ports.txt"), 32040 * 5, opt);
    const std::uint32_t empty = coverage[0x1707] - coverage[0x1709];  // BMI reached, the instruction behind it not
    check(empty > 0, evermore::format("empty place skipped {} times", empty));
}

// Events $EB and $EC let a track slide in pitch ($173B waits for the end of a step). No song of the game uses them, so
// song 1 gets one track of its own here. Every kind of step is in it, and the two events that keep the voice sounding
// ($F4, $FC), because they take the same way through the driver.
EVERMORE_TEST_DATA(audio_pitch_slide_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1z_aram.bin", "Abzug mit gelöschtem RAM")) return;
    test::ApuDump start = test::load_apu_dump(dir + "s1z_");
    if (!start.ok) return check(false, "dump s1z_ read");
    constexpr std::uint8_t kTrack[] = {
        0xF2, 0x7F, 0xF5, 0x42,              // volume, instrument
        0xF4, 0x9C, 0x20,                    // $F4 without a voice to keep, then $EB slides the note while it sounds
        0xEB, 0xF4, 0xF4, 0x14, 0x90, 0x32,  // steps up and down, one without length, then the next
        0x01, 0x10,                          // wait 16 ticks
        0x05, 0x30, 0x05, 0xD0,              // wide steps, up and down
        0xC6, 0x00,                          // one more step, back to the events
        0x98, 0x10, 0xEC, 0xA4, 0x64,        // $EC releases the note first
        0x02, 0xA3, 0x00,                    // release within the slide
        0x9A, 0x10, 0xF4, 0x9E, 0x10,        // the next note without a new attack
        0xFC, 0xA0, 0x10,                    // the same after event $FC
        0xF0};
    // From here on as in audio_empty_track_place_matches_original: a head with this one track.
    std::vector<std::uint8_t>& aram = start.aram;
    constexpr std::uint16_t kSongHeads = 0x1EFA, kHead = 0xD300;
    const std::size_t heads = static_cast<std::size_t>(aram[kSongHeads] | aram[kSongHeads + 1] << 8);
    aram[heads] = kHead & 0xFF;
    aram[heads + 1] = kHead >> 8;
    const std::uint8_t head[] = {1, (kHead + 3) & 0xFF, kHead >> 8};
    std::copy(std::begin(kTrack), std::end(kTrack), std::copy(std::begin(head), std::end(head), aram.begin() + kHead));
    std::vector<std::uint32_t> coverage(0x10000);
    test::CompareOptions opt;
    opt.coverage = &coverage;
    std::vector<std::int16_t> samples;
    opt.reference = &samples;
    test::compare_driver("pitch slide", start, test::load_port_log(dir + "s1z_ports.txt"), 32040 * 8, opt);
    check(std::any_of(samples.begin(), samples.end(), [](std::int16_t v) { return v > 100; }), "the track is heard");
    // $1744 end of a step, $174F back to the events, $183A wait, $1849 release, $184E wide step, $190D voice kept,
    // $1911 no voice to keep
    for (const int pc :
         {0x173B, 0x1744, 0x174F, 0x1757, 0x175A, 0x183A, 0x1849, 0x184E, 0x18FC, 0x190D, 0x1911, 0x19BA})
        check(coverage[static_cast<std::size_t>(pc)] > 0, "the original comes past $" + hex(pc, 4));
}

EVERMORE_TEST_DATA(audio_volumes_at_100_change_nothing) {
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    Player plain(rom), full(rom);
    full.audio.set_music_volume(100);
    full.audio.set_effects_volume(100);
    const std::vector<std::int16_t> pcm = plain.song_with_effect();
    check(peak(pcm) > 0 && pcm == full.song_with_effect(), "both at 100: bit-equal to a run without the factors");
}

EVERMORE_TEST_DATA(audio_music_volume_0_is_mute_music) {
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    Player muted(rom), zero(rom);
    muted.audio.mute_music(true);
    zero.audio.set_music_volume(0);
    const std::vector<std::int16_t> pcm = muted.song_with_effect();
    check(peak(pcm) > 0 && pcm == zero.song_with_effect(), "music at 0: bit-equal to mute_music, the effect is heard");
}

EVERMORE_TEST_DATA(audio_effects_volume_0_is_silent) {
    // Until long after the end of the effect: a voice set free reads the music volume.
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    for (const int percent : {100, 0}) {
        Player p(rom);
        p.audio.set_effects_volume(percent);
        p.play(20);
        p.effect();
        const int top = peak(p.play(200));
        check((top > 0) == (percent > 0), evermore::format("only an effect, at {}: peak {}", percent, top));
    }
}

EVERMORE_TEST_DATA(audio_music_volume_50_is_softer) {
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    int peaks[2] = {};
    for (const bool half : {false, true}) {
        Player p(rom);
        if (half) p.audio.set_music_volume(50);
        p.audio.song(Player::kSong);
        peaks[half] = peak(p.play(Player::kStart + Player::kRest));
        check(p.audio.sound()->unsupported_pc() == 0, "no driver path without a rebuild");
    }
    check(peaks[1] > 0 && peaks[1] < peaks[0], evermore::format("peak {} at 100, {} at 50", peaks[0], peaks[1]));
}

EVERMORE_TEST_DATA(audio_volume_changes_while_a_song_plays) {
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    Player loud(rom), changed(rom);
    for (Player* p : {&loud, &changed}) {
        p->audio.song(Player::kSong);
        p->play(Player::kStart);
    }
    changed.audio.set_music_volume(0);
    check(loud.play(1) != changed.play(1), "100 to 0: heard in the next frame of sound");
    loud.play(10);  // the echo of the song fades out
    changed.play(10);
    const int with = peak(loud.play(10)), without = peak(changed.play(10));
    check(without < with / 10, evermore::format("then only a rest of the echo: peak {} of {}", without, with));
    // Up and down while the song plays: no note may run into a path of the driver that is not rebuilt.
    for (int i = 0; i < 400; ++i) {
        changed.audio.set_music_volume(i % 3 * 50);
        changed.play(5);
    }
    check(changed.audio.sound()->unsupported_pc() == 0, "no driver path without a rebuild");
    changed.audio.set_music_volume(100);
    changed.play(20);
    check(peak(changed.play(50)) > 0, "back at 100 the song is heard");
}

// Die Referenz-APU (LakeSnes-SPC700 am Bus der Engine-APU) muss den echten Treiber genauso weiterlaufen lassen wie
// Mesen2: Start im Abzug beim Einsprung nach dem Hochladen von Lied 1, Kommandos der SNES-CPU aus dem Protokoll,
// Vergleich mit späteren Abzügen (ARAM samt Echopuffer, DSP-Register und -Innenzustand, Timer, SPC700-Register).
EVERMORE_TEST_DATA(audio_oracle_matches_mesen) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1_aram.bin", "APU-Abzug (tools/mesen/apu_dump.lua)")) return;
    test::ApuOracle o;
    check(o.load(test::load_apu_dump(dir + "s1_")), "Abzug s1_ gelesen, alle Stimmen still (Hüllkurvenphase bekannt)");
    o.set_port_log(test::load_port_log(dir + "s1_ports.txt"));
    for (const char* f : {"520", "1000", "1600", "1640", "1720", "2000"}) {
        const test::ApuDump later = test::load_apu_dump(dir + "s1_f" + f + "_");
        if (!later.ok) return skip(std::string("Abzug f") + f + " fehlt in " + dir);
        o.run_until(static_cast<std::uint64_t>(later.num("spc.cycle")));
        const std::vector<std::string> d = o.diff(later);
        std::string msg = std::string("Referenz-APU gleich Mesen2 bei Bild ") + f;
        for (size_t i = 0; i < d.size() && i < 12; ++i) msg += "\n       " + d[i];
        check(d.empty(), msg);
    }
}

// Ton-RAM von Lied 1 aus den Ladeskripten der ROM (audio/song_data) gegen den Mesen-Abzug nach dem Hochladen, dann
// der Nachbau mit diesem Ton-RAM (statt des Abzugs) gegen den echten Treiber: 30 s bit-gleich. Damit ist der Weg
// ROM -> eigene Daten -> Ton ohne Emulator-Abzug belegt.
EVERMORE_TEST_DATA(audio_song_from_rom_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1_aram.bin", "APU-Abzug")) return;
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    std::string err;
    const std::vector<audio::UploadBlock> s0 = audio::upload_script(rom, 0, err),
                                          s1 = audio::upload_script(rom, 1, err);
    check(s0.size() == 407 && s1.size() == 34, "Ladeskripte: Lied 0 mit 407, Lied 1 mit 34 Blöcken (" +
                                                   std::to_string(s0.size()) + ", " + std::to_string(s1.size()) + ")");
    std::vector<std::uint8_t> aram(0x10000);
    std::vector<bool> written;
    check(audio::build_song_aram(rom, 1, aram.data(), err, &written), "Ton-RAM für Lied 1 gebaut " + err);
    const test::ApuDump start = test::load_apu_dump(dir + "s1_");
    if (!start.ok) return skip("Abzug s1_ unvollständig");
    int count = 0, diff = 0;
    for (int a = 0; a < 0x10000; ++a) {
        if (!written[static_cast<size_t>(a)]) continue;
        ++count;
        // $1087-$108E liegen im Treiber-Abbild, sind aber die Kommando-Warteschlange (Laufzeitdaten)
        if (a >= 0x1087 && a <= 0x108E) continue;
        if (aram[static_cast<size_t>(a)] != start.aram[static_cast<size_t>(a)]) ++diff;
    }
    check(diff == 0, "alle " + std::to_string(count) + " geladenen Bytes gleich dem Abzug (" + std::to_string(diff) +
                         " Unterschiede)");
    // Der Treiber liest beim Liedstart für stille Stimmen den Eintrag von Sample 0 ($1F00) und den Kopf davor
    // (Rauschflag, Rauschfrequenz). Kein Ladeskript schreibt diesen Eintrag: im Original steht dort, was beim
    // Einschalten im Ton-RAM lag (in Mesen2 zufällig, je Lauf anders). Für den Vergleich werden genau diese 7 Byte
    // aus dem Abzug übernommen; die Engine selbst beginnt mit Nullen (audio_song_from_rom_matches_zero_ram_original).
    for (std::uint16_t a = 0x1F00; a < 0x1F04; ++a) aram[a] = start.aram[a];
    const auto s0start = static_cast<std::uint16_t>(aram[0x1F00] | aram[0x1F01] << 8);
    for (int k = 3; k >= 1; --k) {
        const auto a = static_cast<std::uint16_t>(s0start - k);
        if (!written[a]) aram[a] = start.aram[a];
    }
    test::CompareOptions opt;
    opt.aram = aram.data();
    test::compare_driver("Lied 1 aus der ROM", start, test::load_port_log(dir + "s1_ports.txt"), 32040 * 30, opt);
}

// Wie audio_song_from_rom_matches_original, aber gegen einen Lauf des Originals mit gelöschtem RAM beim Einschalten
// (Mesen2 --snes.ramPowerOnState=AllZeros, Abzug s1z_): dann liegt auch im Original an $1F00 eine Null, und das
// Ton-RAM der Engine aus der ROM wird ohne jede Übernahme aus dem Abzug verglichen.
EVERMORE_TEST_DATA(audio_song_from_rom_matches_zero_ram_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!test::require_dump(dir + "s1z_aram.bin", "Abzug mit gelöschtem RAM")) return;
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    std::string err;
    std::vector<std::uint8_t> aram(0x10000);
    check(audio::build_song_aram(rom, 1, aram.data(), err), "Ton-RAM für Lied 1 gebaut " + err);
    const test::ApuDump start = test::load_apu_dump(dir + "s1z_");
    check(start.ok && start.num("spc.pc") == 0x0700, "Abzug beim Einsprung in den Treiber ($0700)");
    test::CompareOptions opt;
    opt.aram = aram.data();
    test::compare_driver("Lied 1 nur aus der ROM", start, test::load_port_log(dir + "s1z_ports.txt"), 32040 * 30, opt);
}

// Ton der Engine (audio/sound) ohne Abzug, nur mit den extrahierten Daten: wie evermore.exe vom Einschalten bis zum
// Titelbild (send_title_sound), 90 s erzeugen. Kein nicht
// nachgebauter Pfad, hörbarer Pegel. EVERMORE_AUDIO_WAV=<datei> schreibt das Ergebnis (zum Anhören, nicht im Repo).
EVERMORE_TEST_DATA(audio_sound_title_from_rom) {
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    audio::send_title_sound(snd);
    std::vector<std::int16_t> pcm(static_cast<size_t>(audio::kSampleRate) * 90 * 2);
    snd.render(pcm.data(), pcm.size() / 2);
    check(snd.unsupported_pc() == 0,
          "90 s ohne nicht nachgebauten Treiberpfad (erster: $" + hex(snd.unsupported_pc(), 4) + ")");
    double sum = 0;
    for (std::int16_t v : pcm) sum += static_cast<double>(v) * v;
    const double rms = std::sqrt(sum / static_cast<double>(pcm.size()));
    check(rms > 300, "Pegel: RMS " + std::to_string(static_cast<int>(rms)));
    wchar_t wav[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"EVERMORE_AUDIO_WAV", wav, MAX_PATH) > 0)
        check(save_stereo_wav(wav, pcm), "WAV geschrieben");
}

// Im Hintergrundmodus (alle Testläufe) öffnet die Tonausgabe kein Gerät.
EVERMORE_TEST(audio_output_silent_in_background) {
    const bool was = background_mode();
    set_background_mode(true);
    const re::AudioOutput out(
        audio::kSampleRate, [](std::int16_t* lr, std::size_t n) { std::fill(lr, lr + n * 2, std::int16_t{0}); },
        game::output_options());
    check(!out.has_output() && out.frames_written() == 0, "background mode: no sound output");
    set_background_mode(was);
}

// Mit Gerät: DirectSound holt Samples im Takt des Geräts (Stille, damit nichts zu hören ist). Ohne Audiogerät
// (CI-Runner) wird der Fall übersprungen.
EVERMORE_TEST(audio_output_directsound_pulls_samples_in_time) {
#ifdef __SANITIZE_ADDRESS__
    // Mit ASan stürzt der Mischthread der dsound.dll selbst ab, schon bei Play() (ein leerer Puffer genügt): kein
    // Fehler im Code hier, nur die Prüf-Fassung kann es nicht.
    return skip("DirectSound läuft nicht unter ASan");
#endif
    const bool was = background_mode();
    set_background_mode(false);
    std::atomic<std::size_t> frames{0};
    std::optional<re::AudioOutput> out;
    out.emplace(
        audio::kSampleRate,
        [&frames](std::int16_t* lr, std::size_t n) {
            std::fill(lr, lr + n * 2, std::int16_t{0});
            frames += n;
        },
        game::output_options());
    // The samples are pulled in a thread of its own. A busy machine needs longer than the half second measured below,
    // so wait for the first samples.
    for (int i = 0; i < 500 && out->has_output() && frames == 0; ++i) Sleep(10);
    Sleep(500);
    const bool alive = out->has_output();
    const std::uint32_t underruns = out->underruns();
    out.reset();
    set_background_mode(was);
    if (!alive) return skip("kein Audiogerät (DirectSound)");
    // Vorfüllung (80 ms) und etwa 0,5 s Abspielen: die Quelle muss im Takt gerufen worden sein, nicht zu selten und
    // nicht ohne Bremse.
    const double seconds = static_cast<double>(frames) / audio::kSampleRate;
    check(seconds > 0.35 && seconds < 0.75, "Samples im Takt des Geräts: " + std::to_string(seconds) + " s in 0,5 s");
    // A lead too short for the driver runs dry about 25 times a second; a busy machine may miss once or twice.
    check(underruns < 5, "the device does not run dry: " + std::to_string(underruns) + " underruns");
}

// The bytes of a 16 bit stereo WAV file as the own writer made them before anvil's re::encode_wav (EVE-7421).
EVERMORE_TEST(audio_wav_file_bytes_pinned) {
    const std::vector<std::int16_t> lr = {0, 0, 1, -1, 32767, -32768, 12345, -12345};
    const std::vector<std::uint8_t> want = {
        0x52, 0x49, 0x46, 0x46, 0x34, 0x00, 0x00, 0x00, 0x57, 0x41, 0x56, 0x45, 0x66, 0x6D, 0x74,
        0x20, 0x10, 0x00, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x28, 0x7D, 0x00, 0x00, 0xA0, 0xF4,
        0x01, 0x00, 0x04, 0x00, 0x10, 0x00, 0x64, 0x61, 0x74, 0x61, 0x10, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0x7F, 0x00, 0x80, 0x39, 0x30, 0xC7, 0xCF,
    };
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "evermore_wav_pin.wav";
    check(save_stereo_wav(file.wstring(), lr), "WAV geschrieben");
    std::ifstream in(file, std::ios::binary);
    const std::vector<std::uint8_t> got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::filesystem::remove(file);
    check(got == want, "Bytes wie vor EVE-7421 (" + std::to_string(got.size()) + " Bytes)");
}
