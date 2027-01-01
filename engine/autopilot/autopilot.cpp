#include "autopilot/autopilot.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include "core/format.h"

#include "autopilot/pilot.h"
#include "autopilot/report.h"
#include "autopilot/route.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/game_audio.h"
#include "game/input.h"
#include "game/menu_stages.h"
#include "scene/pad.h"

namespace evermore::autopilot {
namespace {

constexpr std::array kPadButtons = {Pad::B,    Pad::Y,     Pad::Select, Pad::Start, Pad::Up, Pad::Down,
                                    Pad::Left, Pad::Right, Pad::A,      Pad::X,     Pad::L,  Pad::R};

// One run: game, silent sound, buttons and what stands out on the way.
class Run {
public:
    Run(const game::GameData& data, const Options& options)
        : options_(options),
          audio_(data.rom(), options.sound_device, options.logic_hz, options.sound_device),
          pilot_(data),
          medic_(data),
          game_(data, std::make_unique<game::BootStage>(data), setup(options, audio_)) {
        audio_.mute_music(!options.music);
        if (!options.music) log("music off (-showcase-nomusic)");
    }

    Result play(const std::vector<Section>& route) {
        const auto begin = std::chrono::steady_clock::now();
        const std::size_t end = options_.last_section
                                    ? std::min(route.size(), static_cast<std::size_t>(options_.last_section))
                                    : route.size();
        if (options_.shift_section)
            play_shifts(route, end);
        else
            play_sections(route, 0, end);
        if (result_.failure.empty() && !result_.stopped)
            for (const std::string& gap : expected_)
                if (std::find(seen_.begin(), seen_.end(), gap) == seen_.end()) result_.stale.push_back(gap);
        if (!result_.failure.empty()) {
            result_.state = describe(game_.flow());
            picture("abbruch");
        }
        result_.frames = static_cast<long long>(game_.flow().ticks());
        result_.spared = game_.flow().report().spared;
        result_.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        if (options_.finished) options_.finished(game_, result_);
        return result_;
    }

private:
    static game::GameSetup setup(const Options& options, game::GameAudio& audio) {
        game::GameSetup s;
        s.logic_hz = options.logic_hz;
        s.sound = &audio;
        s.god_mode = options.god_mode;
        return s;
    }

    bool play_sections(const std::vector<Section>& route, std::size_t first, std::size_t end) {
        for (std::size_t i = first; i < end; ++i) {
            const Section& section = route[i];
            const int spared = game_.flow().report().spared;
            if (!play_section(section)) return false;
            const int helps = game_.flow().report().spared - spared;
            if (helps != 0) result_.helped.emplace_back(section.name, helps);
            log(evermore::format("{}: erreicht bei Bild {} ({} gespielt){}{}", section.name,
                                 game_.flow().scene().frame(), game_.flow().ticks(), party_hp(game_.flow()),
                                 helps != 0 ? evermore::format(", Hilfen {}", helps) : std::string()));
        }
        return true;
    }

    void play_shifts(const std::vector<Section>& route, std::size_t end) {
        const std::size_t first = std::min(end, static_cast<std::size_t>(options_.shift_section - 1));
        if (!play_sections(route, 0, first)) return;
        const game::Snapshot entry = game_.snapshot();
        const std::vector<std::string> expected = expected_;
        std::string red;
        for (int shift = options_.shift_first; shift <= options_.shift_last && !result_.stopped; ++shift) {
            game_.load(entry);
            expected_ = expected;
            result_.failure.clear();
            const std::size_t gaps = result_.gaps.size();
            for (int i = 0; i < shift; ++i) step(0);
            const bool ok = play_sections(route, first, end) && result_.gaps.size() == gaps;
            if (ok) continue;
            const std::string why = result_.failure.empty() ? result_.gaps.back() : result_.failure;
            log(evermore::format("+{} rot: {}", shift, why));
            red += evermore::format(" +{}", shift);
        }
        result_.failure = red.empty() ? std::string() : "rote Verschiebungen:" + red;
    }

    bool play_section(const Section& section) {
        expected_.insert(expected_.end(), section.known_gaps.begin(), section.known_gaps.end());
        // "02_vorspann" -> "02-", the pictures of a run then sort in game order.
        prefix_ = section.name.substr(0, section.name.find('_')) + "-";
        healing_.reset();
        pilot_.avoid_triggers(false);
        for (const Goal& goal : section.goals) {
            if (goal.verb == Verb::Only && !pilot_.holds(goal.condition, game_.flow())) break;
            if (!play_goal(goal)) return false;
        }
        return true;
    }

    bool fail(const Goal& goal, const std::string& why) {
        result_.failure = evermore::format("{} bei Bild {}: {}", goal.line, game_.flow().scene().frame(), why);
        return false;
    }

    bool play_goal(const Goal& goal) {
        pilot_.begin(goal);
        if (goal.verb == Verb::Avoid) return pilot_.avoid_triggers(true), true;
        if (goal.verb == Verb::Heal) return healing_ = goal, true;
        if (goal.verb == Verb::Step) return slice_step_ = goal.value, true;
        if (goal.verb == Verb::Only) return true;
        if (goal.verb == Verb::Shot) return picture(goal.name), true;
        if (goal.verb == Verb::MapShot) {
            const std::optional<Image> img = pilot_.map_image(game_.flow());
            if (!img) return fail(goal, "mapshot ohne Karte mit Spielerfigur");
            if (options_.picture) options_.picture(prefix_ + goal.name, *img);
            log(goal.name + ": " + describe(game_.flow()) + pilot_.triggers(game_.flow()));
            return true;
        }
        if (goal.verb == Verb::Expect)
            return pilot_.holds(goal.condition, game_.flow()) || fail(goal, "Erwartung nicht erfüllt");
        return drive(pilot_, goal);
    }

    // The healing in between: a pilot of its own, so that the goal on the way goes on where it was.
    bool heal_first(const Goal& goal) {
        const bool on_the_way =
            goal.verb == Verb::Walk || goal.verb == Verb::Goto || goal.verb == Verb::Cross || goal.verb == Verb::Fight;
        if (!healing_ || !on_the_way || !medic_.needs(*healing_, game_.flow(), goal.stand)) return true;
        medic_.begin(*healing_);
        return drive(medic_, *healing_);
    }

    bool drive(Pilot& pilot, const Goal& goal) {
        for (int frame = 0;; ++frame) {
            if (!heal_first(goal)) return false;
            const std::optional<std::uint16_t> pad = pilot.drive(game_.flow());
            if (const std::string name = pilot.take_picture(); !name.empty()) picture(name);
            if (!pilot.failure().empty()) return fail(goal, pilot.failure());
            if (!pad) return true;
            if (frame >= goal.limit)
                return fail(goal, evermore::format("nach {} Spielbildern nicht erreicht", goal.limit));
            if (!advance(*pad)) return false;
            if (const std::string halt = game_.flow().report().halt; !halt.empty())
                return fail(goal, "Skript hält an: " + halt);
        }
    }

    bool advance(std::uint16_t pad) {
        const auto tick = game_.flow().ticks();
        // Audio can advance while a cue holds the field. Keep the same input until the field consumes it.
        do {
            step(pad);
            if (options_.shown && !options_.shown(game_, slice_step_)) {
                result_.stopped = true;
                return false;
            }
        } while (game_.flow().ticks() == tick);
        return true;
    }

    void step(std::uint16_t pad) {
        pad_ = pad;
        game_.update(keys_, 1);
        hand_over_sound();
        const game::SceneReport report = game_.flow().report();
        for (const std::string& gap : report.gaps) note(gap);
        if (const std::uint16_t path = audio_.sound() ? audio_.sound()->unsupported_pc() : 0)
            note(evermore::format("Tontreiber: Pfad ${:04X} ohne Nachbau", path));
    }

    void hand_over_sound() {
        if (!options_.audio) return;
        std::vector<std::int16_t> lr(audio_.samples().size() * 2);
        audio_.samples().pull(lr.data(), lr.size() / 2);
        options_.audio(lr);
    }

    void note(const std::string& gap) {
        if (std::find(seen_.begin(), seen_.end(), gap) != seen_.end()) return;
        seen_.push_back(gap);
        const bool expected = std::find(expected_.begin(), expected_.end(), gap) != expected_.end();
        (expected ? result_.known : result_.gaps)
            .push_back(evermore::format("{} (zuerst bei Bild {})", gap, game_.flow().scene().frame()));
    }

    void picture(const std::string& name) {
        if (options_.picture) options_.picture(prefix_ + name, game_.picture());
    }

    void log(const std::string& line) const {
        if (options_.log) options_.log(line);
    }

    const Options& options_;
    game::GameAudio audio_;  // before game_: the game calls the sound
    Pilot pilot_, medic_;
    std::optional<Goal> healing_;  // heal of this section
    std::uint16_t pad_ = 0;
    const game::KeyMap map_ = game::KeyMap::defaults();
    // The held controller buttons as a keyboard state: the same way into the game as from the keyboard.
    const debug::KeyDown keys_ = [this](int vk) {
        for (const Pad p : kPadButtons)
            if (pressed(pad_, p) && std::find(map_.keys(p).begin(), map_.keys(p).end(), vk) != map_.keys(p).end())
                return true;
        return false;
    };
    game::Game game_;
    Result result_;
    std::vector<std::string> seen_;
    std::vector<std::string> expected_;
    std::string prefix_;
    int slice_step_ = 0;
};

}  // namespace

std::filesystem::path default_route(const std::filesystem::path& exe_folder) {
    std::error_code ec;
    for (const auto& folder : {exe_folder / L"playthrough", exe_folder / L".." / L".." / L"tests" / L"playthrough"})
        if (std::filesystem::is_directory(folder, ec)) return folder;
    return {};
}

Result play(const game::GameData& data, const Options& options) {
    std::string error;
    const auto route = load_route(options.route, error);
    if (!route) {
        Result r;
        r.failure = error;
        return r;
    }
    return Run(data, options).play(*route);
}

}  // namespace evermore::autopilot
