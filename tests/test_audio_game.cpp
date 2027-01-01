// Audio and game flow share one time source (HANDBUCH.md section 28). The real flow (game::Game) drives real audio
// (game::GameAudio without a device), and a consumer pulls its samples from the buffer each logic step. After each
// pass, audio time and logic time since the last jump are within one step, and every requested song loads within its
// upload window: after skipping, loading from memory and disk, restarting, changing scenes, at 50 and 60 Hz and during
// fast-forward. Runs without a window, real-time pacing or speakers.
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
#include "game/checkpoint.h"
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
constexpr int kFieldSong = 23;  // Map 70 after the prologue.
// Steps after entry until $02 and $06 have started the song and it is audible.
constexpr int kAudibleAfterEntry = 90;
constexpr int kLoudRms = 100;

// Audio for the flow with a consumer. Measures audio time (samples delivered) since the last jump, when the driver
// enters again after a song request, and the volume afterward.
class AudioProbe final : public SoundSink {
public:
    AudioProbe(const std::vector<std::uint8_t>& rom, int hz) : ga_(rom, false, hz), hz_(hz) {
        // The last entry counts: at power-on and 60 Hz, the title song is requested while song 0 is still loading.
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
    void restart_song(int song) override {
        ga_.restart_song(song);
        ++restarts_;
    }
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
        // At normal speed the buffer keeps every sample it receives. During fast-forward it emits none.
        if (pcm.size() / 2 != (hushed ? 0 : ga_.delivered() - before)) ++lost;
        if (entry_step_ >= 0)
            for (const std::int16_t v : pcm) squares_ += static_cast<double>(v) * v, ++loud_samples_;
        ++steps_;
    }

    // Audio time minus logic time since the last jump, in logic steps.
    double drift() const {
        const double per_step = static_cast<double>(audio::steps_master(hz_, 1)) * audio::kClockRatio / 64;
        return static_cast<double>(ga_.delivered()) / per_step -
               static_cast<double>(game_->flow().ticks() - ticks_at_reset_);
    }
    std::uint64_t cycle() { return ga_.sound()->apu().cycle; }
    // Steps to upload song s (same estimate as audio).
    int upload_steps(int s) {
        return static_cast<int>(std::ceil(static_cast<double>(ga_.sound()->upload_master(s)) /
                                          static_cast<double>(audio::steps_master(hz_, 1))));
    }
    // Steps from song request to entry, -1 if it has not entered yet.
    int entry_after() const { return entry_step_ < 0 ? -1 : entry_step_ - song_step_; }
    int restarts() const { return restarts_; }
    double rms() const { return loud_samples_ ? std::sqrt(squares_ / static_cast<double>(loud_samples_)) : 0; }
    void listen() {  // Measure volume from here.
        squares_ = 0;
        loud_samples_ = 0;
    }

    int resets = 0;
    int wanted = 0;          // Last song requested since the last jump.
    std::size_t pulled = 0;  // Stereo samples pulled.
    int lost = 0;            // Steps where the samples received did not match those delivered exactly.

private:
    GameAudio ga_;
    const int hz_;
    const Game* game_ = nullptr;
    std::size_t ticks_at_reset_ = 0;
    int steps_ = 0, song_step_ = 0, entry_step_ = -1;
    int restarts_ = 0;
    double squares_ = 0;
    std::size_t loud_samples_ = 0;
};

// A flow with its audio. run() checks the difference between audio and logic after every pass.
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
    // Run up to passes passes until song s is requested.
    bool until_song(int s, int passes) {
        for (int i = 0; i < passes && probe.wanted != s; ++i) run(1);
        return probe.wanted == s;
    }
    // Song s has been requested: the driver enters after the upload and the song becomes audible.
    void expect_song(int s, const std::string& what) {
        const std::string head = what + " (" + std::to_string(hz) + " Hz): Lied " + std::to_string(s);
        if (!until_song(s, 600)) return check(false, head + " never requested");
        const int upload = probe.upload_steps(s);
        run(upload + 2);  // Allow the full upload window and count its last driver entry.
        const int after = probe.entry_after();
        check(after >= upload - 1 && after <= upload + 1,
              head + " loaded after " + std::to_string(after) + " steps, upload takes " + std::to_string(upload));
        run(kAudibleAfterEntry);
        check(probe.rms() > kLoudRms, head + " audible, RMS " + std::to_string(static_cast<int>(probe.rms())));
        check(worst <= 1.0 && probe.lost == 0,
              head + ": audio and logic within one step (" + std::to_string(worst) + ")");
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

EVERMORE_TEST_DATA(audio_restarts_jungle_song_on_map_change) {
    constexpr int kJungleSong = 9;
    auto data = test::game_data(rom_dir);
    const auto oracle = std::filesystem::path(rom_dir) / "../oracle";
    auto checkpoint = find_checkpoint(oracle / "s11", "128-dschungel-ausgang");
    if (checkpoint.empty()) checkpoint = find_checkpoint(oracle, "128-dschungel-ausgang");
    if (!data || !std::filesystem::exists(checkpoint / "wram.bin")) return test::skip("missing PAL jungle checkpoint");
    std::string error;
    auto scene = scene_from_checkpoint(*data, checkpoint, error);
    check(scene != nullptr, "start at the southern jungle exit: " + error);
    if (!scene) return;

    AudioProbe probe(data->rom(), kPalLogicHz);
    GameSetup setup;
    setup.sound = &probe;
    setup.logic_hz = kPalLogicHz;
    Game game(*data, std::move(scene), setup);
    probe.watch(game);
    FakeKeys keys;
    for (int i = 0; i < 250; ++i) game.update(keys.query(), 1);
    check(probe.wanted == kJungleSong && probe.rms() > 0, "jungle track plays before leaving map 56");

    keys.down[VK_UP] = true;
    for (int i = 0; i < 150 && game.flow().scene().info().map == 56; ++i) game.update(keys.query(), 1);
    keys.down[VK_UP] = false;
    check(game.flow().scene().info().map == 92, "walk through the exit onto map 92");
    const int first_upload = probe.entry_after();
    for (int i = 0; i < 100; ++i) game.update(keys.query(), 1);
    check(probe.restarts() == 1 && probe.entry_after() == first_upload, "restart the resident song without an upload");
    probe.listen();
    for (int i = 0; i < 150; ++i) game.update(keys.query(), 1);
    check(game.flow().scene().song() == kJungleSong && probe.rms() > kLoudRms,
          "jungle track plays on map 92 before the ambush, RMS " + std::to_string(probe.rms()));
}

EVERMORE_TEST(audio_sample_buffer_bounded) {
    audio::SampleBuffer b(4, 2);
    std::int16_t out[6] = {7, 7, 7, 7, 7, 7};
    b.push(std::vector<std::int16_t>{1, 2});
    b.pull(out, 3);
    check(out[0] == 0 && out[5] == 0 && b.size() == 1, "below the priming threshold: silence, nothing consumed");
    b.push(std::vector<std::int16_t>{3, 4});
    b.pull(out, 3);
    check(out[0] == 1 && out[3] == 4 && out[4] == 0 && out[5] == 0 && b.size() == 0,
          "underrun: fill the rest with silence");
    for (std::int16_t i = 0; i < 6; ++i) b.push(std::vector<std::int16_t>{i, i});
    check(b.size() == 4, "full: size stays within capacity");
    b.pull(out, 1);
    check(out[0] == 2 && out[1] == 2, "full: oldest samples discarded");
    b.clear();
    b.pull(out, 1);
    check(out[0] == 0 && b.size() == 0, "cleared: silence");
}

EVERMORE_TEST_DATA(audio_commands_of_one_step_all_arrive) {
    // Commands issued on time in the same logic step must not overwrite one another at the ports. Commands issued while
    // a song loads take effect after it starts (at 60 Hz the scene gets ahead of the upload).
    constexpr std::uint16_t kPanningAt = 0x03A2, kVolumeAt = 0x0061, kAcceptedAt = 0x00ED;
    GameAudio ga(evermore::test::load_europe_rom(rom_dir), false, kDefaultLogicHz);
    const std::uint8_t* ram = ga.sound()->apu().ram;
    ga.reset(false);  // Driver and song 0 already loaded, as after a jump.
    ga.command({0, kSoundPanning, 0x40, 0});
    ga.command({0, kSoundVolume, 0x55, 0});
    for (int i = 0; i < 3; ++i) ga.step(true);
    check(ram[kPanningAt] == 0x40 && ram[kVolumeAt] == 0x55, "both commands from one step arrived");
    ga.song(kTitleSong);
    ga.step(true);
    ga.command({0, kSoundVolume, 0x66, 0});
    for (int i = 0; i < 150; ++i) ga.step(true);
    check(ram[kVolumeAt] == 0x66 && ram[kAcceptedAt] == 4,
          "command issued during upload arrives after $02 and $06 (counter " + std::to_string(ram[kAcceptedAt]) + ")");
    check(ga.sound()->unsupported_pc() == 0, "all driver paths implemented");
}

namespace {

// Load the driver and song 0 as after a jump, then play song and send a harmless command offset master clocks after $06
// (0 sends none). Return RMS from 30 to 90 PAL frames after $06.
double rms_after_song_start(const audio::SongBank& songs, int song, std::uint64_t offset) {
    audio::Sound s(songs);
    audio::send_title_frames(s, 0, 379);
    const std::uint64_t mc = audio::frame_master(390);
    s.play_song(mc, song);
    // The clock position of $06 as calculated by play_song.
    const std::uint64_t entry = audio::apu_cycle(mc + s.upload_master(song));
    const std::uint64_t start06 =
        static_cast<std::uint64_t>(static_cast<double>(entry + audio::kCommand02Delay) / audio::kClockRatio) +
        audio::kCommand06Delay;
    if (offset) s.command(start06 + offset, kSoundNoop);
    std::vector<std::int16_t> pcm;
    s.run_until(audio::apu_cycle(start06 + 30 * audio::kMasterPerFrame));
    s.take_samples(pcm, s.apu().cycle);  // Ignore the start.
    s.run_until(audio::apu_cycle(start06 + 90 * audio::kMasterPerFrame));
    s.take_samples(pcm, s.apu().cycle);
    double squares = 0;
    for (const std::int16_t v : pcm) squares += static_cast<double>(v) * v;
    return pcm.empty() ? 0 : std::sqrt(squares / static_cast<double>(pcm.size()));
}

}  // namespace

EVERMORE_TEST_DATA(audio_command_after_song_start_keeps_song) {
    // A scene command soon after $06 must wait until the driver accepts $06 before overwriting it at the ports.
    // The driver may still be busy with the echo buffer, and losing $06 leaves the song silent. Delays range from
    // immediately after the writes to several frames.
    const audio::SongBank songs = audio::extract_songs(evermore::test::load_europe_rom(rom_dir));
    for (const int song : {kTitleSong, kNameSong, kPrologueSong, kFieldSong}) {
        const double alone = rms_after_song_start(songs, song, 0);
        int silent = 0;
        std::uint64_t first_silent = 0;
        for (const std::uint64_t offset : {200u, 1000u, 5000u, 20000u, 100000u, 425568u})
            if (rms_after_song_start(songs, song, offset) < alone / 2 && !silent++) first_silent = offset;
        check(alone > kLoudRms && !silent,
              "song " + std::to_string(song) + " plays with a command after start (silent at " +
                  std::to_string(silent) + " offsets, first at " + std::to_string(first_silent) + " master clocks)");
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
    if (!data) return check(false, "Europe ROM loaded");
    const audio::SongBank songs = audio::extract_songs(data->rom());
    constexpr int kFrames = 7600;
    evermore::test::SoundLog log;
    int wrong = 0, own = 0;
    GameSetup setup;
    setup.sound = &log;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    std::string error;
    const auto script = KeyScript::parse("2152:Enter:2,2300:Up,2310:S,2320:Enter", error);
    if (!script) return check(false, "-keys read: " + error);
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
    // Audio halts on an unimplemented driver path, and further commands must not accumulate.
    GameAudio ga(evermore::test::load_europe_rom(rom_dir), false, kPalLogicHz);
    // First command whose driver path is unimplemented (accepted command numbers go up to $4C).
    int open = -1;
    for (int cmd = 0x08; cmd < 0x4D && open < 0; cmd += 2) {
        ga.reset(false);
        ga.command({0, static_cast<std::uint8_t>(cmd), 0, 0});
        for (int i = 0; i < 5; ++i) ga.step(false);
        if (ga.sound()->unsupported_pc()) open = cmd;
    }
    // Once every command is implemented, this state is unreachable and the test skips.
    if (open < 0) return evermore::test::skip("kein nicht nachgebautes Kommando mehr");
    const std::size_t before = ga.sound()->queued_commands();
    for (int i = 0; i < 100; ++i) {
        ga.command({0, kSoundNoop, 0, 0});
        ga.step(false);
    }
    check(ga.sound()->queued_commands() == before,
          "queue does not grow (" + std::to_string(ga.sound()->queued_commands()) + ")");
}

EVERMORE_TEST_DATA(audio_power_on_keeps_original_timing) {
    // At 50 Hz from power-on without skipping, the driver, song 0 and the title song load at the same time as
    // the original (measured from the title script, using the estimated upload time for the title song).
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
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
    if (entries.size() < 3 || measured.size() < 3) return check(false, "three driver entries by frame 600");
    const double frame = static_cast<double>(audio::kMasterPerFrame) * audio::kClockRatio;
    for (std::size_t i = 0; i < 3; ++i) {
        const double off = (static_cast<double>(entries[i]) - static_cast<double>(measured[i])) / frame;
        check(std::abs(off) <= 0.34, "driver entry " + std::to_string(i + 2) +
                                         " matches the original, difference in frames " + std::to_string(off));
    }
}

EVERMORE_TEST_DATA(audio_follows_skip_and_scene_change) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    for (const int hz : {kPalLogicHz, kDefaultLogicHz}) {
        Rig rig(*data, hz, skipping());
        check(rig.probe.resets == 1 && rig.probe.wanted == kTitleSong,
              "start with intro skipped: title song immediately");
        rig.expect_song(kTitleSong, "Intro übersprungen");
        rig.press(VK_RETURN);  // START: fade out, then name entry with its own song.
        rig.expect_song(kNameSong, "Szenenwechsel zur Namenseingabe");
        check(rig.probe.resets == 1, "a scene change does not reset audio");
        rig.press(VK_UP);
        rig.press('S');
        rig.press(VK_RETURN);  // Confirm the name to enter the prologue, which the setting skips immediately.
        rig.expect_song(kFieldSong, "Vorspann übersprungen");
        check(rig.probe.resets == 2, "skipping the prologue resets audio");
    }
    // From power-on without skipping at 60 Hz, the scene gets ahead of the driver upload.
    Rig cold(*data, kDefaultLogicHz, GameSetup{});
    cold.expect_song(kTitleSong, "Einschalten");
    Rig rig(*data, kPalLogicHz, GameSetup{});
    rig.run(30);
    tap(*rig.game, rig.keys, VK_ESCAPE);
    check(rig.probe.resets == 2, "Esc during the logo resets audio");
    rig.expect_song(kTitleSong, "Esc im Logo");
}

EVERMORE_TEST_DATA(audio_follows_goto_and_load_at_start) {
    // As in game::Session, -goto fast-forwards headlessly and -load replays input, both muted until unmute().
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    std::string error;
    const auto script = KeyScript::parse("2152:Enter:2,2300:Up,2310:S,2320:Enter", error);
    if (!script) return check(false, "-keys read: " + error);
    GameSetup muted;
    muted.muted = true;
    for (const int hz : {kPalLogicHz, kDefaultLogicHz}) {
        Rig jump(*data, hz, muted);
        check(HeadlessRun(*jump.game, script).play_to(4000), "-goto: reached frame 4000 in the middle of the prologue");
        check(jump.probe.resets == 0, "-goto: no audio commands before then");
        jump.game->unmute();
        jump.expect_song(jump.game->flow().scene().song(), "-goto");
        Rig load(*data, hz, muted);
        load.game->restore(jump.game->flow().inputs(), 0);
        load.game->unmute();
        check(load.probe.resets == 1, "-load resets audio");
        load.expect_song(load.game->flow().scene().song(), "-load");
    }
}

EVERMORE_TEST_DATA(audio_follows_load_restart_and_fast_forward) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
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
        check(rig.probe.resets == 2, "loading from memory resets audio");
        rig.expect_song(kTitleSong, "Laden aus dem Speicher");
        tap(*rig.game, rig.keys, VK_F8);
        check(rig.probe.resets == 3, "restarting the scene resets audio");
        rig.expect_song(kTitleSong, "Neustart der Szene");  // The logo restarts, then the song returns with the title.
        // During fast-forward the audio keeps pace silently, then becomes audible again.
        rig.game->set_speed(16);
        const std::size_t before = rig.probe.pulled;
        rig.run(20);
        check(rig.probe.pulled == before && rig.worst <= 1.0, "fast-forward: silent and in sync");
        rig.game->set_speed(1);
        rig.probe.listen();
        rig.run(60);
        check(rig.probe.rms() > kLoudRms && rig.worst <= 1.0,
              "then the song is audible and in sync, RMS " + std::to_string(static_cast<int>(rig.probe.rms())));
        tap(*rig.game, rig.keys, 'P');
        const std::uint64_t paused_at = rig.probe.cycle();
        rig.run(20);
        check(rig.probe.cycle() == paused_at, "paused: the audio chip stops");
    }
    // A second run loads the same slot from disk over several passes.
    setup.replay_budget_ms = 0;  // Replay one logic frame per pass so the replay does not finish at once.
    Rig rig(*data, kDefaultLogicHz, setup);
    rig.run(10);
    tap(*rig.game, rig.keys, VK_F9);
    check(rig.game->loading(), "loading from file is in progress");
    const std::uint64_t loading_at = rig.probe.cycle();
    bool quiet = true;
    for (int i = 0; i < 60000 && rig.game->loading(); ++i) {
        rig.game->update(rig.keys.query(), 1);
        if (rig.game->loading()) quiet = quiet && rig.probe.cycle() == loading_at;
    }
    check(quiet && !rig.game->loading() && rig.probe.resets == 2, "silent during loading, then audio restarts");
    rig.expect_song(kTitleSong, "Laden aus der Datei");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}
