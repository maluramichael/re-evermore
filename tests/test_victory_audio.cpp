#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "autopilot/autopilot.h"
#include "check.h"
#include "game/game_audio.h"
#include "game/teleport.h"
#include "game_support.h"
#include "script/memory.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

struct VictoryCueProbe {
    explicit VictoryCueProbe(int rate) : hz(rate) {}

    void sample(evermore::span<const std::int16_t> samples) {
        peak = 0;
        for (const auto sample : samples) peak = std::max(peak, std::abs(int(sample)));
    }

    bool observe(int song, int frame) {
        if (song == 26) {
            ++cue_steps;
            if (cue_steps == 1) first_frame = frame;
            if (!first_field_step && frame != first_frame) first_field_step = cue_steps;
            // The old battle track can still be heard just after the request.
            if (cue_steps > hz && peak > 32) {
                if (!first_victory_note) first_victory_note = cue_steps;
                ++audible_steps;
            }
            if (audible_steps) {
                quiet_steps = peak > 32 ? 0 : quiet_steps + 1;
                longest_gap = std::max(longest_gap, quiet_steps);
            }
        }
        if (song == 46 && ++second_wave_steps >= hz * 3 / 2 && peak > 500) second_wave_audible = true;
        return !second_wave_audible;
    }

    int hz;
    int peak = 0;
    int cue_steps = 0;
    int first_frame = 0;
    int first_field_step = 0;
    int first_victory_note = 0;
    int audible_steps = 0;
    int quiet_steps = 0;
    int longest_gap = 0;
    int second_wave_steps = 0;
    bool second_wave_audible = false;
};

struct FieldCue {
    const char* name;
    int song, next_song;
    int original_lead, original_play;
};

struct CueTiming {
    int steps = 0;
    int lead = 0;
    int field_steps = 0;
    int audible_steps = 0;
    int first_frame = 0;

    void observe(int frame, bool audible) {
        if (steps++ == 0) first_frame = frame;
        if (frame == first_frame) ++lead;
        if (audible) ++audible_steps;
    }
};

bool audible(evermore::span<const std::int16_t> pcm) {
    return std::any_of(pcm.begin(), pcm.end(), [](int s) { return std::abs(s) > 32; });
}

int jaguar_input(const game::FieldStage& field, int step) {
    if (step < 160) return step >= 155 ? VK_UP : 0;
    if (step % 15 >= 2) return 0;
    const bool bought = field.wram()[script::kMoney] < 200;
    return field.script_map()->in_ring() && bought ? 'A' : 'S';
}

void play_jaguar_step(game::Game& game, int step) {
    const auto& field = static_cast<const game::FieldStage&>(game.flow().scene());
    const int vk = jaguar_input(field, step);
    game.update([=](int key) { return key == vk; }, 1);
}

CueTiming measure_jaguar(game::Game& game, game::GameAudio& audio, const FieldCue& cue) {
    CueTiming timing;
    for (int step = 0; step < 3000 && game.flow().report().halt.empty(); ++step) {
        play_jaguar_step(game, step);
        const auto& scene = game.flow().scene();
        std::vector<std::int16_t> pcm(audio.samples().size() * 2);
        audio.samples().pull(pcm.data(), pcm.size() / 2);
        if (scene.song() == cue.song) {
            timing.observe(scene.frame(), !audio.song_loading() && audible(pcm));
        } else if (timing.steps) {
            timing.field_steps = scene.frame() - timing.first_frame;
            return scene.song() == cue.next_song ? timing : CueTiming{};
        }
    }
    return {};
}

void check_cue_exit(game::Game& game, const game::Snapshot& entry, int cue_song) {
    const auto seek = [&] {
        game.load(entry);
        for (int step = 0; step < 3000 && game.flow().scene().song() != cue_song; ++step) play_jaguar_step(game, step);
        return game.flow().scene().song() == cue_song;
    };
    if (!seek()) return check(false, "reach the Jaguar Ring cue before fast-forward");
    const auto tick = game.flow().ticks();
    game.update([](int key) { return key == VK_TAB; }, 1);
    check(game.flow().ticks() > tick + 1, "Tab advances logic during the upload");
    const auto after_tab = game.flow().ticks();
    game.update([](int) { return false; }, 1);
    check(game.flow().ticks() == after_tab + 1, "releasing Tab leaves no hold");

    if (!seek()) return check(false, "reach the Jaguar Ring cue before reloading");
    const auto saved = game.snapshot();
    const auto saved_tick = game.flow().ticks();
    game.load(saved);
    game.update([](int) { return false; }, 1);
    check(game.flow().ticks() == saved_tick + 1, "loading a snapshot from within a cue leaves no hold");

    if (!seek()) return check(false, "reach the Jaguar Ring cue before jumping");
    if (!game.teleport(56, game::Kit::Carried)) return check(false, "jump to the jungle");
    const auto jumped = game.flow().ticks();
    game.update([](int) { return false; }, 1);
    check(game.flow().ticks() == jumped + 1, "jumping during a cue leaves no hold on the next map");
}

CueTiming jaguar_cue(const game::GameData& data, const game::FieldStage& start, const FieldCue& cue, int hz) {
    const auto wram = start.wram();
    std::vector<std::uint8_t> memory(wram.begin(), wram.end());
    memory[script::kMoney] = 200;
    // The quicksand exit $949B9E selects the Jaguar Ring merchant's room.
    memory[script::kVarsA + 0xF5] = 1;
    memory[script::kVarsA + 0xF6] = 1;
    memory[script::kVarsA + 0x93] |= 1 << 5;  // $95ABF0 keeps the entrance position when flag $49D is set.
    game::GameAudio audio(data.rom(), false, hz);
    game::GameSetup setup;
    setup.logic_hz = hz;
    setup.sound = &audio;
    auto stage = start.teleported(53, 168, 204, std::move(memory));
    if (!stage) return {};
    game::Game game(data, std::move(stage), setup);

    const auto entry = game.snapshot();
    const CueTiming timing = measure_jaguar(game, audio, cue);
    if (hz == 60) check_cue_exit(game, entry, cue.song);
    return timing;
}

CueTiming inn_cue(const game::GameData& data, const FieldCue& cue, int hz) {
    CueTiming timing;
    bool has_sound = false;
    autopilot::Options options;
    options.route = std::filesystem::path(__FILE__).parent_path() / "playthrough";
    options.last_section = 12;  // 10_dorf, after both branches of 08_dorf.
    options.logic_hz = hz;
    options.audio = [&](evermore::span<const std::int16_t> samples) { has_sound = audible(samples); };
    options.shown = [&](const game::Game& game, int) {
        const auto& scene = game.flow().scene();
        if (scene.song() == cue.song) {
            timing.observe(scene.frame(), timing.steps >= cue.original_lead * hz / 50 && has_sound);
        } else if (timing.steps && scene.song() == cue.next_song) {
            timing.field_steps = scene.frame() - timing.first_frame;
            return false;
        }
        return true;
    };
    const auto result = autopilot::play(data, options);
    check(result.failure.empty() && result.stopped,
          "autopilot reaches the next song after the inn cue: " + result.failure + " " + result.state);
    return timing;
}

void check_cue(const FieldCue& cue, CueTiming timing, int hz) {
    const std::string name = std::string(cue.name) + " at " + std::to_string(hz) + " Hz";
    const int expected = (cue.original_lead + cue.original_play) * hz / 50;
    check(std::abs(timing.steps - expected) <= hz / 8,
          name + ": " + std::to_string(timing.steps) + " steps from request to stop (" + std::to_string(timing.lead) +
              " held before " + std::to_string(timing.field_steps) + " field steps)");
    check(timing.audible_steps > hz, name + ": " + std::to_string(timing.audible_steps) + " audible steps");
    check(std::abs(timing.lead - cue.original_lead * hz / 50) <= hz / 8, name + ": upload holds the field");
}

}  // namespace

EVERMORE_TEST_DATA(audio_guardbot_victory_cue) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("European ROM missing from " + rom_dir);

    for (const int hz : {50, 60}) {
        VictoryCueProbe probe(hz);
        autopilot::Options o;
        o.route = std::filesystem::path(__FILE__).parent_path() / "playthrough";
        o.last_section = 6;
        o.logic_hz = hz;
        o.audio = [&](evermore::span<const std::int16_t> samples) { probe.sample(samples); };
        o.shown = [&](const game::Game& game, int) {
            const auto& scene = game.flow().scene();
            return probe.observe(scene.song(), scene.frame());
        };
        const auto result = autopilot::play(*data, o);
        const std::string rate = std::to_string(hz) + " Hz: ";
        check(result.failure.empty() && probe.second_wave_audible && probe.second_wave_steps <= hz * 2,
              rate + "song 46 becomes audible after its upload");
        check(probe.first_victory_note >= hz * 14 / 10 && probe.first_victory_note <= hz * 16 / 10,
              rate + std::to_string(probe.first_victory_note) + " steps until the first victory note");
        check(probe.first_field_step > 0 && std::abs(probe.first_field_step - probe.first_victory_note) <= hz / 8,
              rate + "field animation resumes at the start of the cue");
        check(probe.cue_steps >= hz * 635 / 100 && probe.cue_steps <= hz * 64 / 10,
              rate + std::to_string(probe.cue_steps) + " steps between the requests for songs 26 and 46");
        check(probe.audible_steps >= hz * 47 / 10 && probe.longest_gap <= hz / 8,
              rate + std::to_string(probe.audible_steps) + " audible steps of the victory cue before song 46");
    }
}

EVERMORE_TEST_DATA(audio_scripted_cue_timing) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("European ROM missing from " + rom_dir);
    const auto start = game::new_game_stage(*data);
    if (!start) return check(false, "new game reaches the field");

    // PAL port recordings: request to $06, then $06 to the first $1A.
    constexpr FieldCue kJaguar{"Jaguar Ring", 61, 46, 76, 134};
    constexpr FieldCue kInn{"Inn", 27, 6, 63, 453};
    for (const int hz : {50, 60}) {
        check_cue(kJaguar, jaguar_cue(*data, *start, kJaguar, hz), hz);
        check_cue(kInn, inn_cue(*data, kInn, hz), hz);
    }
}
