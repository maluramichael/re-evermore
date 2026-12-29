// Ton und Ablauf an einer Zeitquelle (HANDBUCH.md Abschnitt 28): der echte Ablauf (game::Game) treibt den echten Ton
// (game::GameAudio ohne Gerät), ein Abholer nimmt je Logikschritt dessen Samples aus dem Puffer. Nach jedem Durchlauf
// liegen Tonzeit und Logikzeit seit dem letzten Sprung höchstens einen Schritt auseinander, und jedes verlangte Lied
// ist innerhalb seiner Hochladezeit geladen: nach dem Überspringen, nach dem Laden aus Speicher und Datei, nach dem
// Neustart, beim Szenenwechsel, mit 50 und 60 Hz und im Zeitraffer. Alles ohne Fenster, ohne Echtzeit, ohne
// Lautsprecher.
#include "os_compat.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "audio/sample_buffer.h"
#include "audio/sound.h"
#include "audio/title_sound.h"
#include "check.h"
#include "core/format.h"
#include "core/sha1.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/game_audio.h"
#include "game/headless.h"
#include "game/input.h"
#include "game/menu_stages.h"
#include "game_support.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;
using evermore::test::tap;

namespace {

constexpr int kTitleSong = 1;
constexpr int kFieldSong = 23;  // Karte 70 nach dem Vorspann
// Nach dem Einsprung noch so viele Schritte, bis $02 und $06 das Lied gestartet haben und es zu hören ist.
constexpr int kAudibleAfterEntry = 90;
constexpr int kLoudRms = 100;

// Der Ton des Ablaufs samt Abholer. Misst die Tonzeit (gelieferte Samples) seit dem letzten Sprung, wann nach einem
// Liedwunsch der Treiber neu einspringt und wie laut es danach ist.
class AudioProbe final : public SoundSink {
public:
    AudioProbe(const std::vector<std::uint8_t>& rom, int hz) : ga_(rom, false, hz), hz_(hz) {
        // Der letzte Einsprung zählt: beim Einschalten lädt Lied 0 noch, wenn bei 60 Hz das Titellied verlangt wird.
        ga_.sound()->on_enter = [this] {
            entry_step_ = steps_;
            squares_ = 0;
            loud_samples_ = 0;
        };
    }

    void watch(const Game& game) {
        game_ = &game;
        ticks_at_reset_ = game.flow().ticks();
    }
    void reset(bool power_on) override {
        ga_.reset(power_on);
        ++resets;
        if (game_) ticks_at_reset_ = game_->flow().ticks();
        steps_ = 0;
        entry_step_ = -1;
        wanted = 0;
    }
    void command(const SoundCommand& c) override { ga_.command(c); }
    void song(int s) override {
        ga_.song(s);
        if (s <= 0) return;
        wanted = s;
        song_step_ = steps_;
        entry_step_ = -1;
        squares_ = 0;
        loud_samples_ = 0;
    }
    void step(bool hushed) override {
        const std::uint64_t before = ga_.delivered();
        ga_.step(hushed);
        std::vector<std::int16_t> pcm(ga_.samples().size() * 2);
        ga_.samples().pull(pcm.data(), pcm.size() / 2);
        pulled += pcm.size() / 2;
        // Hörbar kommt alles Gelieferte an (der Puffer verwirft nichts), im Zeitraffer nichts.
        if (pcm.size() / 2 != (hushed ? 0 : ga_.delivered() - before)) ++lost;
        if (entry_step_ >= 0)
            for (const std::int16_t v : pcm) squares_ += static_cast<double>(v) * v, ++loud_samples_;
        ++steps_;
    }

    // Tonzeit minus Logikzeit seit dem letzten Sprung, in Logikschritten.
    double drift() const {
        const double per_step = static_cast<double>(audio::steps_master(hz_, 1)) * audio::kClockRatio / 64;
        return static_cast<double>(ga_.delivered()) / per_step -
               static_cast<double>(game_->flow().ticks() - ticks_at_reset_);
    }
    std::uint64_t cycle() { return ga_.sound()->apu().cycle; }
    // Schritte, die das Hochladen von Lied s dauert (geschätzt wie im Ton).
    int upload_steps(int s) {
        return static_cast<int>(std::ceil(static_cast<double>(ga_.sound()->upload_master(s)) /
                                          static_cast<double>(audio::steps_master(hz_, 1))));
    }
    // Schritte vom Liedwunsch bis zum Einsprung, -1: noch keiner.
    int entry_after() const { return entry_step_ < 0 ? -1 : entry_step_ - song_step_; }
    double rms() const { return loud_samples_ ? std::sqrt(squares_ / static_cast<double>(loud_samples_)) : 0; }
    void listen() {  // die Lautstärke ab hier messen
        squares_ = 0;
        loud_samples_ = 0;
    }

    int resets = 0;
    int wanted = 0;          // zuletzt verlangtes Lied seit dem letzten Sprung
    std::size_t pulled = 0;  // abgeholte Stereo-Samples
    int lost = 0;            // Schritte, in denen nicht genau das Gelieferte ankam

private:
    GameAudio ga_;
    const int hz_;
    const Game* game_ = nullptr;
    std::size_t ticks_at_reset_ = 0;
    int steps_ = 0, song_step_ = 0, entry_step_ = -1;
    double squares_ = 0;
    std::size_t loud_samples_ = 0;
};

// Ein Ablauf mit seinem Ton. run() prüft nach jedem Durchlauf den Abstand zwischen Ton und Logik.
struct Rig {
    Rig(const GameData& data, int hz_in, GameSetup setup) : hz(hz_in), probe(data.rom(), hz_in) {
        setup.logic_hz = hz_in;
        setup.sound = &probe;
        game = std::make_unique<Game>(data, std::make_unique<BootStage>(data), std::move(setup));
        probe.watch(*game);
    }

    void run(int passes) {
        for (int i = 0; i < passes; ++i) {
            game->update(keys.query(), 1);
            worst = std::max(worst, std::abs(probe.drift()));
        }
    }
    void press(int vk, int passes = 2) {
        keys.down[static_cast<std::size_t>(vk)] = true;
        run(passes);
        keys.down[static_cast<std::size_t>(vk)] = false;
        run(2);
    }
    // Läuft bis zu passes Durchläufe, bis das Lied s verlangt ist.
    bool until_song(int s, int passes) {
        for (int i = 0; i < passes && probe.wanted != s; ++i) run(1);
        return probe.wanted == s;
    }
    // Lied s ist verlangt: der Einsprung kommt nach der Hochladezeit, danach ist es zu hören.
    void expect_song(int s, const std::string& what) {
        const std::string head = what + " (" + std::to_string(hz) + " Hz): Lied " + std::to_string(s);
        if (!until_song(s, 600)) return check(false, head + " nie verlangt");
        const int upload = probe.upload_steps(s);
        run(upload + 2);  // das ganze Hochladefenster, dann zählt der letzte Einsprung darin
        const int after = probe.entry_after();
        check(after >= upload - 1 && after <= upload + 1,
              head + " geladen nach " + std::to_string(after) + " Schritten, Hochladen " + std::to_string(upload));
        run(kAudibleAfterEntry);
        check(probe.rms() > kLoudRms, head + " zu hören, RMS " + std::to_string(static_cast<int>(probe.rms())));
        check(worst <= 1.0 && probe.lost == 0,
              head + ": Ton und Logik höchstens einen Schritt auseinander (" + std::to_string(worst) + ")");
    }

    const int hz;
    AudioProbe probe;
    FakeKeys keys;
    std::unique_ptr<Game> game;
    double worst = 0;
};

GameSetup skipping() {
    GameSetup s;
    s.skip_intro = true;
    return s;
}

}  // namespace

EVERMORE_TEST(audio_sample_buffer_bounded) {
    audio::SampleBuffer b(4, 2);
    std::int16_t out[6] = {7, 7, 7, 7, 7, 7};
    b.push(std::vector<std::int16_t>{1, 2});
    b.pull(out, 3);
    check(out[0] == 0 && out[5] == 0 && b.size() == 1, "unter dem Anlaufstand: Stille, nichts verbraucht");
    b.push(std::vector<std::int16_t>{3, 4});
    b.pull(out, 3);
    check(out[0] == 1 && out[3] == 4 && out[4] == 0 && out[5] == 0 && b.size() == 0, "leer gelaufen: Rest ist Stille");
    for (std::int16_t i = 0; i < 6; ++i) b.push(std::vector<std::int16_t>{i, i});
    check(b.size() == 4, "voll: höchstens die Kapazität");
    b.pull(out, 1);
    check(out[0] == 2 && out[1] == 2, "voll: die ältesten sind verworfen");
    b.clear();
    b.pull(out, 1);
    check(out[0] == 0 && b.size() == 0, "geleert: Stille");
}

EVERMORE_TEST_DATA(audio_commands_of_one_step_all_arrive) {
    // Pünktliche Kommandos desselben Logikschritts dürfen sich an den Ports nicht überschreiben, und was während des
    // Ladens eines Liedes kommt, gilt nach dessen Start (bei 60 Hz läuft die Szene dem Hochladen davon).
    constexpr std::uint16_t kPanningAt = 0x03A2, kVolumeAt = 0x0061, kAcceptedAt = 0x00ED;
    GameAudio ga(evermore::test::load_europe_rom(rom_dir), false, kDefaultLogicHz);
    const std::uint8_t* ram = ga.sound()->apu().ram;
    ga.reset(false);  // wie nach einem Sprung: Treiber und Lied 0 geladen
    ga.command({0, kSoundPanning, 0x40, 0});
    ga.command({0, kSoundVolume, 0x55, 0});
    for (int i = 0; i < 3; ++i) ga.step(true);
    check(ram[kPanningAt] == 0x40 && ram[kVolumeAt] == 0x55, "beide Kommandos eines Schritts angekommen");
    ga.song(kTitleSong);
    ga.step(true);
    ga.command({0, kSoundVolume, 0x66, 0});
    for (int i = 0; i < 150; ++i) ga.step(true);
    check(ram[kVolumeAt] == 0x66 && ram[kAcceptedAt] == 4,
          "Kommando während des Ladens kommt nach $02 und $06 an (Zähler " + std::to_string(ram[kAcceptedAt]) + ")");
    check(ga.sound()->unsupported_pc() == 0, "kein nicht nachgebauter Pfad");
}

namespace {

// Treiber und Lied 0 geladen wie nach einem Sprung, dann Lied song und offset Master-Takte nach $06 ein folgenloses
// Kommando (0: keins). Ergebnis: RMS von 30 bis 90 PAL-Bilder nach $06.
double rms_after_song_start(const audio::SongBank& songs, int song, std::uint64_t offset) {
    audio::Sound s(songs);
    audio::send_title_frames(s, 0, 379);
    const std::uint64_t mc = audio::frame_master(390);
    s.play_song(mc, song);
    // Der Takt von $06, wie play_song ihn rechnet.
    const std::uint64_t entry = audio::apu_cycle(mc + s.upload_master(song));
    const std::uint64_t start06 =
        static_cast<std::uint64_t>(static_cast<double>(entry + audio::kCommand02Delay) / audio::kClockRatio) +
        audio::kCommand06Delay;
    if (offset) s.command(start06 + offset, kSoundNoop);
    std::vector<std::int16_t> pcm;
    s.run_until(audio::apu_cycle(start06 + 30 * audio::kMasterPerFrame));
    s.take_samples(pcm, s.apu().cycle);  // der Anfang zählt nicht
    s.run_until(audio::apu_cycle(start06 + 90 * audio::kMasterPerFrame));
    s.take_samples(pcm, s.apu().cycle);
    double squares = 0;
    for (const std::int16_t v : pcm) squares += static_cast<double>(v) * v;
    return pcm.empty() ? 0 : std::sqrt(squares / static_cast<double>(pcm.size()));
}

}  // namespace

EVERMORE_TEST_DATA(audio_command_after_song_start_keeps_song) {
    // Ein Kommando der Szene kurz nach $06 darf dieses an den Ports nicht überschreiben, bevor der Treiber es
    // angenommen hat (er ist womöglich noch mit dem Echopuffer beschäftigt): sonst bleibt das Lied stumm. Abstände von
    // gleich nach den Zugriffen bis zu mehreren Bildern.
    const audio::SongBank songs = audio::extract_songs(evermore::test::load_europe_rom(rom_dir));
    for (const int song : {kTitleSong, kNameSong, kPrologueSong, kFieldSong}) {
        const double alone = rms_after_song_start(songs, song, 0);
        int silent = 0;
        std::uint64_t first_silent = 0;
        for (const std::uint64_t offset : {200u, 1000u, 5000u, 20000u, 100000u, 425568u})
            if (rms_after_song_start(songs, song, offset) < alone / 2 && !silent++) first_silent = offset;
        check(alone > kLoudRms && !silent,
              "Lied " + std::to_string(song) + " spielt trotz Kommando nach dem Start (stumm bei " +
                  std::to_string(silent) + " Abständen, zuerst " + std::to_string(first_silent) + " Master-Takte)");
    }
}

EVERMORE_TEST_DATA(audio_nomusic_keeps_effects) {
    // -showcase-nomusic: the song is exactly silent, a sound effect over it is heard.
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    const auto loudness = [](GameAudio& ga, int steps) {
        std::vector<std::int16_t> pcm;
        double squares = 0;
        std::size_t samples = 0;
        for (int i = 0; i < steps; ++i) {
            ga.step(false);
            pcm.resize(ga.samples().size() * 2);
            ga.samples().pull(pcm.data(), pcm.size() / 2);
            for (const std::int16_t v : pcm) squares += static_cast<double>(v) * v;
            samples += pcm.size();
        }
        return samples ? std::sqrt(squares / static_cast<double>(samples)) : 0;
    };
    for (const bool muted : {false, true}) {
        constexpr bool kDevice = false;
        GameAudio ga(rom, kDevice, kPalLogicHz);
        ga.mute_music(muted);
        ga.reset(false);
        ga.song(kFieldSong);
        loudness(ga, 120);  // upload and start
        const double song = loudness(ga, 120);
        if (!muted) {
            check(song > kLoudRms, "with music the song is heard, RMS " + std::to_string(song));
            continue;
        }
        check(song == 0, "muted: the song is silent, RMS " + std::to_string(song));
        ga.command({0, kSoundSfx, 0x02, 0});
        const double effect = loudness(ga, 30);
        check(effect > 0, "muted: the effect is heard, RMS " + std::to_string(effect));
        check(ga.sound()->unsupported_pc() == 0, "no driver path without a rebuild");
    }
}

EVERMORE_TEST_DATA(audio_effect_without_data_keeps_the_sound) {
    // Every song brings effects of its own ($3E and up). One that the loaded song does not have made the driver read
    // page 0 as the sound, jump to $1713, $01CE, $173B and others, and the game stayed silent until the next start.
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    constexpr bool kDevice = false;
    GameAudio ga(rom, kDevice, kPalLogicHz);
    constexpr std::uint8_t kFirstOwn = 0x3E, kLastOwn = 0x59;
    constexpr int kVillageSong = 43;
    for (const int song : {kPrologueSong, kVillageSong}) {
        ga.reset(false);
        ga.song(song);
        for (int i = 0; i < 120; ++i) ga.step(true);
        for (int e = kFirstOwn; e <= kLastOwn; ++e) {
            ga.command({0, kSoundSfx, static_cast<std::uint8_t>(e), 0});
            for (int i = 0; i < 20; ++i) ga.step(true);
        }
        check(ga.sound()->unsupported_pc() == 0 && ga.sound()->queued_commands() == 0,
              evermore::format("song {}: the driver runs on (first open path ${:04X})", song,
                               ga.sound()->unsupported_pc()));
        std::vector<std::int16_t> pcm(ga.samples().size() * 2);
        ga.samples().pull(pcm.data(), pcm.size() / 2);
        ga.command({0, kSoundSfx, 0x02, 0});
        double squares = 0;
        for (int i = 0; i < 30; ++i) {
            ga.step(false);
            pcm.resize(ga.samples().size() * 2);
            ga.samples().pull(pcm.data(), pcm.size() / 2);
            for (const std::int16_t v : pcm) squares += static_cast<double>(v) * v;
        }
        check(squares > 0, evermore::format("song {}: still to be heard", song));
    }
}

EVERMORE_TEST_DATA(audio_effect_after_song_change_waits_for_the_song) {
    // The prologue changes to song 40 and plays effect $42 of that song in the same frame. In the original the script
    // waits until the song is loaded (effect in frame 7368, entry of the driver in frame 7360).
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const audio::SongBank songs = audio::extract_songs(data->rom());
    constexpr int kFrames = 7600;
    evermore::test::SoundLog log;
    int wrong = 0, own = 0;
    GameSetup setup;
    setup.sound = &log;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    std::string error;
    const auto script = KeyScript::parse("2152:Enter:2,2300:Up,2310:S,2320:Enter", error);
    if (!script) return check(false, "-keys gelesen: " + error);
    log.on_command = [&](const SoundCommand& c) {
        if (c.cmd != kSoundSfx || log.songs.empty()) return;
        const auto entry = static_cast<std::uint16_t>(audio::kEffectTable + 2 * c.p0);
        if (songs.writes(0, entry)) return;
        ++own;
        if (!songs.writes(log.songs.back(), entry)) ++wrong;
    };
    check(HeadlessRun(game, script).play_to(kFrames), "prologue played");
    check(own > 0 && wrong == 0,
          evermore::format("{} effects that belong to a song, {} before their song", own, wrong));
}

EVERMORE_TEST_DATA(audio_unsupported_path_does_not_pile_up_commands) {
    // Nach einem nicht nachgebauten Treiberpfad steht der Ton: weitere Kommandos dürfen sich nicht ansammeln.
    GameAudio ga(evermore::test::load_europe_rom(rom_dir), false, kPalLogicHz);
    // Die erste Kommandonummer, deren Weg im Treiber nicht nachgebaut ist (angenommen werden Nummern bis $4C).
    int open = -1;
    for (int cmd = 0x08; cmd < 0x4D && open < 0; cmd += 2) {
        ga.reset(false);
        ga.command({0, static_cast<std::uint8_t>(cmd), 0, 0});
        for (int i = 0; i < 5; ++i) ga.step(false);
        if (ga.sound()->unsupported_pc()) open = cmd;
    }
    // Wird je jede Nummer nachgebaut, kann dieser Zustand nicht mehr entstehen: dann ist der Fall übersprungen.
    if (open < 0) return evermore::test::skip("kein nicht nachgebautes Kommando mehr");
    const std::size_t before = ga.sound()->queued_commands();
    for (int i = 0; i < 100; ++i) {
        ga.command({0, kSoundNoop, 0, 0});
        ga.step(false);
    }
    check(ga.sound()->queued_commands() == before,
          "Warteschlange wächst nicht (" + std::to_string(ga.sound()->queued_commands()) + ")");
}

EVERMORE_TEST_DATA(audio_power_on_keeps_original_timing) {
    // Der echte Ablauf vom Einschalten ohne Überspringen, mit 50 Hz: Treiber, Lied 0 und das Titellied werden zur Zeit
    // des Originals geladen (Titelskript, am Original gemessen; beim Titellied zählt die geschätzte Hochladezeit).
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    GameAudio ga(data->rom(), false, kPalLogicHz);
    std::vector<std::uint64_t> entries, measured;
    ga.sound()->on_enter = [&] { entries.push_back(ga.sound()->apu().cycle); };
    GameSetup setup;
    setup.sound = &ga;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    const FakeKeys keys;
    for (int i = 0; i < 600; ++i) game.update(keys.query(), 1);
    audio::Sound title(audio::extract_songs(data->rom()));
    title.on_enter = [&] { measured.push_back(title.apu().cycle); };
    audio::send_title_sound(title);
    title.run_until(audio::apu_cycle(audio::frame_master(600)));
    if (entries.size() < 3 || measured.size() < 3) return check(false, "drei Einsprünge bis Bild 600");
    const double frame = static_cast<double>(audio::kMasterPerFrame) * audio::kClockRatio;
    for (std::size_t i = 0; i < 3; ++i) {
        const double off = (static_cast<double>(entries[i]) - static_cast<double>(measured[i])) / frame;
        check(std::abs(off) <= 0.34,
              "Einsprung " + std::to_string(i + 2) + " wie im Original, Abstand in Bildern " + std::to_string(off));
    }
}

EVERMORE_TEST_DATA(audio_follows_skip_and_scene_change) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    for (const int hz : {kPalLogicHz, kDefaultLogicHz}) {
        Rig rig(*data, hz, skipping());
        check(rig.probe.resets == 1 && rig.probe.wanted == kTitleSong,
              "Start mit übersprungenem Intro: Titellied sofort");
        rig.expect_song(kTitleSong, "Intro übersprungen");
        rig.press(VK_RETURN);  // START: Ausblenden, Namenseingabe mit ihrem Lied
        rig.expect_song(kNameSong, "Szenenwechsel zur Namenseingabe");
        check(rig.probe.resets == 1, "Szenenwechsel ist kein Sprung");
        rig.press(VK_UP);
        rig.press('S');
        rig.press(VK_RETURN);  // Name fertig: Vorspann, mit der Einstellung gleich übersprungen
        rig.expect_song(kFieldSong, "Vorspann übersprungen");
        check(rig.probe.resets == 2, "übersprungener Vorspann: ein Neubeginn");
    }
    // Vom Einschalten an ohne Überspringen, bei 60 Hz kommt die Szene dem Hochladen des Treibers zuvor.
    Rig cold(*data, kDefaultLogicHz, GameSetup{});
    cold.expect_song(kTitleSong, "Einschalten");
    // Esc im laufenden Film.
    Rig rig(*data, kPalLogicHz, GameSetup{});
    rig.run(30);
    tap(*rig.game, rig.keys, VK_ESCAPE);
    check(rig.probe.resets == 2, "Esc im Logo: Neubeginn");
    rig.expect_song(kTitleSong, "Esc im Logo");
}

EVERMORE_TEST_DATA(audio_follows_goto_and_load_at_start) {
    // -goto und -load wie in game::Session: stumm kopflos vorspielen bzw. Eingaben nachspielen, dann unmute().
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    std::string error;
    const auto script = KeyScript::parse("2152:Enter:2,2300:Up,2310:S,2320:Enter", error);
    if (!script) return check(false, "-keys gelesen: " + error);
    GameSetup muted;
    muted.muted = true;
    for (const int hz : {kPalLogicHz, kDefaultLogicHz}) {
        Rig jump(*data, hz, muted);
        check(HeadlessRun(*jump.game, script).play_to(4000), "-goto: Bild 4000 mitten im Vorspann erreicht");
        check(jump.probe.resets == 0, "-goto: bis dahin nichts an den Ton");
        jump.game->unmute();
        jump.expect_song(jump.game->flow().scene().song(), "-goto");
        Rig load(*data, hz, muted);
        load.game->restore(jump.game->flow().inputs(), 0);
        load.game->unmute();
        check(load.probe.resets == 1, "-load: ein Neubeginn");
        load.expect_song(load.game->flow().scene().song(), "-load");
    }
}

EVERMORE_TEST_DATA(audio_follows_load_restart_and_fast_forward) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const auto dir =
        std::filesystem::path(evermore::test::exe_dir()) / ("test-audio-" + std::to_string(GetCurrentProcessId()));
    GameSetup setup = skipping();
    setup.devstate_dir = dir;
    setup.start = "boot";
    setup.rom = sha1_hex(data->rom().data(), data->rom().size());
    for (const int hz : {kPalLogicHz, kDefaultLogicHz}) {
        Rig rig(*data, hz, setup);
        rig.expect_song(kTitleSong, "Start");
        tap(*rig.game, rig.keys, VK_F5);
        rig.run(100);
        tap(*rig.game, rig.keys, VK_F9);
        check(rig.probe.resets == 2, "Laden aus dem Speicher: Neubeginn");
        rig.expect_song(kTitleSong, "Laden aus dem Speicher");
        tap(*rig.game, rig.keys, VK_F8);
        check(rig.probe.resets == 3, "Neustart der Szene: Neubeginn");
        rig.expect_song(kTitleSong, "Neustart der Szene");  // das Logo von vorn, das Lied kommt wieder mit dem Titel
        // Zeitraffer, während das Lied spielt: der Ton läuft mit, ist aber still; danach wieder zu hören.
        rig.game->set_speed(16);
        const std::size_t before = rig.probe.pulled;
        rig.run(20);
        check(rig.probe.pulled == before && rig.worst <= 1.0, "Zeitraffer: stumm und ausgerichtet");
        rig.game->set_speed(1);
        rig.probe.listen();
        rig.run(60);
        check(rig.probe.rms() > kLoudRms && rig.worst <= 1.0,
              "danach wieder das Lied, ausgerichtet, RMS " + std::to_string(static_cast<int>(rig.probe.rms())));
        // Pause: kein Schritt, kein Ton.
        tap(*rig.game, rig.keys, 'P');
        const std::uint64_t paused_at = rig.probe.cycle();
        rig.run(20);
        check(rig.probe.cycle() == paused_at, "Pause: der Tonchip steht");
    }
    // Ein zweiter Ablauf lädt denselben Platz aus der Datei, über mehrere Durchläufe.
    setup.replay_budget_ms = 0;  // ein Logikbild je Durchlauf, sonst ist das Nachspielen gleich fertig
    Rig rig(*data, kDefaultLogicHz, setup);
    rig.run(10);
    tap(*rig.game, rig.keys, VK_F9);
    check(rig.game->loading(), "Laden aus der Datei läuft");
    const std::uint64_t loading_at = rig.probe.cycle();
    bool quiet = true;
    for (int i = 0; i < 60000 && rig.game->loading(); ++i) {
        rig.game->update(rig.keys.query(), 1);
        if (rig.game->loading()) quiet = quiet && rig.probe.cycle() == loading_at;
    }
    check(quiet && !rig.game->loading() && rig.probe.resets == 2, "währenddessen still, danach Neubeginn");
    rig.expect_song(kTitleSong, "Laden aus der Datei");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}
