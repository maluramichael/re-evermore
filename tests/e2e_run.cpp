#include "e2e_run.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>
#include "core/format.h"

#include "check.h"
#include "game/field_stage.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "sprite/actor.h"

namespace evermore::test {

using namespace evermore::game;

namespace {

TitleLag read_title_lag(const std::filesystem::path& path) {
    return {PassClock::from_nmi(load_nmi(path))};
}

// Tastenzustand für Game::update aus den Pad-Bits über die Vorgabebelegung (wie gedrückte Tasten im Fenster).
debug::KeyDown keys_for(const KeyMap& map, const std::uint16_t& pad) {
    return [&map, &pad](int vk) {
        for (const Pad p : kOracleButtons)
            if (pressed(pad, p)) {
                const auto& ks = map.keys(p);
                if (std::find(ks.begin(), ks.end(), vk) != ks.end()) return true;
            }
        return false;
    };
}

// Mitschnitt der Durchläufe ab Prüfpunkt 72: bis auf Karte 92 (field/trace-s11), sonst bis in den Dschungel
// (field/trace-slice), sonst der von Karte 70 bis Prüfpunkt 101 (field/trace-map70).
std::filesystem::path field_passes(const std::string& rom_dir) {
    std::filesystem::path path;
    for (const char* folder : {"trace-s11", "trace-slice", "trace-map70"}) {
        path = dump_dir(rom_dir, "EVERMORE_FIELD_TRACE", std::filesystem::path("field") / folder) / "passes.txt";
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) break;
    }
    return path;
}

// Zufall und Wegsuche im Dschungel (combat_probe.py ab Prüfpunkt 105): bis auf Karte 92, sonst bis in den Dschungel.
std::filesystem::path jungle_probe(const std::string& rom_dir) {
    auto s11 = dump_dir(rom_dir, "EVERMORE_JUNGLE", std::filesystem::path("fight") / "jungle-s11");
    std::error_code ec;
    if (std::filesystem::exists(s11 / "frames.bin", ec)) return s11;
    return dump_dir(rom_dir, "EVERMORE_JUNGLE", std::filesystem::path("fight") / "jungle-s10");
}

// Prüfpunkte ab 124 aus einem Lauf, der ab Prüfpunkt 123 weitergeht (soe.slice --from): <orakel>/s11 mit eigener
// trace.csv. Ein ganzer Lauf ab dem Einschalten hat sie schon im Orakel selbst.
void add_continuation(const std::filesystem::path& oracle, E2eData& d) {
    const auto more = oracle / "s11";
    const int last = d.cps.back().number;
    std::vector<Checkpoint> added = list_checkpoints(more);
    added.erase(std::remove_if(added.begin(), added.end(), [last](const Checkpoint& c) { return c.number <= last; }),
                added.end());
    // Nur dann die Zeilen anhängen: sonst überschriebe ein alter Rest die Eingaben eines neueren ganzen Laufs.
    if (added.empty() || !read_trace(more / "trace.csv", d.trace)) return;
    std::move(added.begin(), added.end(), std::back_inserter(d.cps));
}

}  // namespace

evermore::span<const std::uint8_t> scene_memory(const Scene& s) {
    if (s.kind() == SceneKind::Intro) return static_cast<const IntroStage&>(s).scene().script().mem;
    if (s.kind() == SceneKind::Field) return static_cast<const FieldStage&>(s).wram();
    return {};
}

void Takt::check(const Scene& s, const Trace& t) {
    const int f = s.frame();
    const Trace::Row* row = t.row(f);
    if (!row) return;
    const int want = row->inidisp, got = s.ppu().regs.inidisp;
    if (!scenes.count(s.name()) != 0) order.push_back(s.name());
    Entry& e = scenes[s.name()];
    if (got == want) return;
    if (e.first < 0) e = {f, got, want, 0};
    ++e.count;
}
void Takt::report() const {
    for (const std::string& n : order) {
        const Entry& e = scenes.at(n);
        if (e.first < 0)
            std::printf("     Takt %s: INIDISP in jedem Bild wie trace.csv\n", n.c_str());
        else
            std::printf("     Takt %s: INIDISP in %d Bildern anders, zuerst Bild %d: %02X statt %02X\n", n.c_str(),
                        e.count, e.first, e.got, e.want);
    }
}

E2eRun::E2eRun(const GameData& data, const Trace& trace, const FightFrames& fight, FirstFightCheck& first_fight,
               IntroSeam seam)
    : trace_(trace),
      fight_(fight),
      first_fight_(first_fight),
      game_(data, std::make_unique<BootStage>(data), own_setup(std::move(seam))),
      keys_(keys_for(map_, pad_)) {}

E2eRun::E2eRun(const GameData& data, const Trace& trace, const FightFrames& fight, FirstFightCheck& first_fight,
               std::unique_ptr<FieldStage> first)
    : trace_(trace),
      fight_(fight),
      first_fight_(first_fight),
      game_(data, seamed(std::move(first)), own_setup({})),
      keys_(keys_for(map_, pad_)) {
    pass_frame_ = scene().frame();
    intro_end_ = IntroEnd::HandedOver;  // diesen Einstieg gibt es hinter dem Vorspann
}

GameSetup E2eRun::own_setup(IntroSeam seam) {
    return setup(
        std::move(seam), [this](script::Vm& vm) { feed_rng(vm); },
        [this](evermore::span<const std::uint8_t> wram, int done) { return search(wram, done); });
}

std::unique_ptr<Scene> E2eRun::seamed(std::unique_ptr<FieldStage> stage) {
    stage->set_pass_seam([this](script::Vm& vm) { feed_rng(vm); },
                         [this](evermore::span<const std::uint8_t> wram, int done) { return search(wram, done); });
    return stage;
}

void E2eRun::run_to(int target) {
    for (int guard = 0; guard < target + 100 && game_.flow().scene().frame() < target; ++guard) step();
}

bool E2eRun::run_to_intro(const PassClock::At& at, std::uint32_t first_tick, int limit) {
    const std::uint32_t want = at.tick - first_tick;
    while (scene().frame() < limit) {
        const Scene& s = scene();
        if (s.kind() == SceneKind::Intro) {
            const IntroScene& intro = static_cast<const IntroStage&>(s).scene();
            intro_seen_ = true;
            // Takte ab dem ersten Durchlauf des Vorspanns; vor ihm (Lader) ist tick - first_pass_tick negativ.
            const auto rel = static_cast<std::int64_t>(intro.script().r32(script::kTick)) -
                             static_cast<std::int64_t>(intro.first_pass_tick());
            if (rel > static_cast<std::int64_t>(want)) return true;
            if (rel == static_cast<std::int64_t>(want)) {
                if (begun_tick_ != want) begun_frame_ = s.frame();
                begun_tick_ = want;
                if (s.frame() >= begun_frame_ + at.frames_after) return true;
            }
        } else if (intro_seen_) {
            if (begun_tick_ != want) return false;  // Vorspann vor dem Takt verlassen
            if (s.frame() >= begun_frame_ + at.frames_after) return true;
        }
        step();
    }
    return false;
}

void E2eRun::align_to(int oracle_frame, const PassClock* clock, std::uint32_t base_tick) {
    oracle_ahead_ = oracle_frame - scene().frame();
    // Ohne Mitschnitt (oder ohne Zähler des Prüfpunkts) bleibt es beim Versatz in Bildern.
    field_clock_ = clock && !clock->empty() && base_tick != 0 ? clock : nullptr;
    field_base_tick_ = base_tick;
    field_base_frame_ = scene().frame();
    field_own_tick_ = peek_u32(scene_memory(scene()), script::kTick);
    begun_tick_ = ~0u;
}

bool E2eRun::field_clock_covers(int oracle_frame) const {
    return field_clock_ && oracle_frame <= field_clock_->last_frame();
}

bool E2eRun::run_to_field(int oracle_frame, int limit) {
    PassClock::At at;
    held_.reset();
    if (!field_clock_->at(oracle_frame, at)) return false;
    const std::uint32_t want = at.tick - field_base_tick_;
    // Dauert ein Durchlauf des Originals viel länger als der eigene (Kartenlader), zählt kurz vor seinem Ende der
    // Abstand zum Beginn des nächsten: dort baut die Engine wie das Original die HUD-Kästen Bild für Bild ($8F87D4).
    const int before_next = oracle_frame_of_tick(want + 1) - oracle_frame;
    std::deque<PpuState> last;
    while (scene().frame() < limit) {
        if (field_ticks_run() > want) {
            if (before_next <= kE2eNearNextPass && last.size() >= static_cast<std::size_t>(before_next))
                held_ = last[last.size() - static_cast<std::size_t>(before_next)];
            return true;
        }
        if (field_ticks_run() == want) {
            if (begun_tick_ != want) begun_frame_ = scene().frame();
            begun_tick_ = want;
            if (scene().frame() >= begun_frame_ + at.frames_after) return true;
            last.push_back(scene().ppu());
            if (last.size() > kE2eNearNextPass) last.pop_front();
        }
        step();
    }
    return false;
}

bool E2eRun::run_to_flight(int oracle_frame, int limit) {
    while (flight_start_ < 0 && scene().frame() < limit) {
        step();
        if (scene().kind() != SceneKind::Field) continue;
        if (const ScriptMap* map = static_cast<const FieldStage&>(scene()).script_map(); map && map->flying())
            flight_start_ = scene().frame();
    }
    if (flight_start_ < 0) return false;
    run_to(flight_start_ + oracle_frame - kE2eFlightFirstPass + 1);
    return true;
}

int E2eRun::engine_frame_at(int oracle_frame) const {
    PassClock::At at;
    if (!field_clock_ || !field_clock_->at(oracle_frame, at)) return oracle_frame - oracle_ahead_;
    // Hinter dem Mitschnitt gilt: jedes Bild ein Durchlauf (nichts bekannt über verlorene Takte).
    const int beyond = std::max(0, oracle_frame - field_clock_->last_frame());
    return field_base_frame_ + static_cast<int>(at.tick - field_base_tick_) + beyond;
}

int E2eRun::oracle_frame_of(int engine_frame) const {
    if (field_clock_)
        if (const auto f =
                field_clock_->frame_of(field_base_tick_ + static_cast<std::uint32_t>(engine_frame - field_base_frame_)))
            return *f;
    return engine_frame + oracle_ahead_;
}

std::optional<std::array<int, 4>> E2eRun::field_state() const {
    if (!field_clock_ || scene().kind() != SceneKind::Field) return std::nullopt;
    const Bytes w = static_cast<const FieldStage&>(scene()).wram();
    if (w.empty()) return std::nullopt;
    return std::array<int, 4>{peek_u16(w, kWramBoyX), peek_u16(w, kWramBoyY), peek_u16(w, kWramCamX),
                              peek_u16(w, kWramCamY)};
}

void E2eRun::step() {
    const auto it = trace_.held.find(input_frame(game_.flow().scene()));
    pad_ = it == trace_.held.end() ? std::uint16_t{0} : it->second;
    advance();
}

void E2eRun::step_with(std::uint16_t pad) {
    pad_ = pad;
    advance();
}

void E2eRun::advance() {
    const Scene& s = game_.flow().scene();
    const bool in_intro = s.kind() == SceneKind::Intro;
    if (s.kind() == SceneKind::NameEntry) name_carry_ = s.carry();
    const std::optional<std::array<int, 4>> before = field_state();
    const std::vector<std::uint32_t> watched =
        before ? FirstFightCheck::watch(scene_memory(scene())) : std::vector<std::uint32_t>{};
    const std::uint32_t pass = field_clock_ ? field_ticks_run() : 0;
    std::vector<std::uint8_t> jungle_before;
    const bool timer_before = timer_set_;  // the seam sets it inside update, jungle_before is older
    if (jungle && field_clock_) {
        const evermore::span<const std::uint8_t> memory = scene_memory(scene());
        if (memory.size() >= script::kWramSize && e2e_jungle_map(peek_u16(memory, script::kMap)))
            jungle_before.assign(memory.begin(), memory.end());
    }
    game_.update(keys_, 1);
    // Den Übergang sieht erst der Schritt, der ihn macht (Flow::step wechselt die Szene im selben Schritt).
    const Scene& now = game_.flow().scene();
    if (in_intro && now.kind() == SceneKind::Field) {
        intro_end_ = static_cast<const FieldStage&>(now).handed_over() ? IntroEnd::HandedOver : IntroEnd::Fallback;
        intro_end_frame_ = now.frame();
    }
    takt_.check(now, trace_);
    note_trigger(now);
    note_halt(now);
    const bool new_pass = field_clock_ && field_ticks_run() != pass;
    if (new_pass) pass_frame_ = now.frame();
    // Tonbefehle der Karte mit dem Bild des Originals, in dem der laufende Durchlauf begann.
    if (field_clock_ && now.kind() == SceneKind::Field)
        first_fight_.sounds(static_cast<const FieldStage&>(now).sounds(), oracle_frame_of_tick(field_ticks_run()),
                            pass_frame_);
    if (!new_pass || !before) return;
    // Beginnt mit diesem Schritt ein neuer Durchlauf, stand davor der Stand nach dem alten.
    check_field_tick(*before, pass);
    if (!jungle_before.empty()) {
        jungle->pass(field_base_tick_ + pass, jungle_before);
        // Gegen den Abzug am Bildende: nur Durchläufe, die ein eigenes Bild haben (beim Auffahren eines Fensters
        // laufen zwei in einem).
        const int next = oracle_frame_of_tick(pass + 1);
        if (next > oracle_frame_of_tick(pass)) {
            jungle->refs(next - 1, jungle_before);
            jungle->shots(next - 1, jungle_before);
            jungle->blocks(next - 1, jungle_before, timer_before);
        }
    }
    first_fight_.pass(oracle_frame_of_tick(pass + 1) - 1, watched);
}

int E2eRun::input_frame(const Scene& s) const {
    if (!field_clock_) return oracle_frame_of(s.frame() + kTraceInputLead);
    // Bilder ohne neuen Durchlauf (Warten im Text, Fenster, HUD-Kästen) baut die Engine eins zu eins nach: ein Schritt
    // liest die Tasten so viele Bilder nach dem Beginn des letzten Durchlaufs, wie die Engine dort schon steht.
    const std::uint32_t pass = field_ticks_run();
    const int frame = oracle_frame_of_tick(pass) + s.frame() - pass_frame_ + kTraceInputLead;
    if (s.kind() == SceneKind::Field)
        if (const ScriptMap* map = static_cast<const FieldStage&>(s).script_map();
            map && (map->in_ring() || map->name_input()))
            return frame;  // im Ringmenü und in der Namenseingabe ($7F) gibt es keine Durchläufe
    // Höchstens bis zum Beginn des nächsten. Wo das Original dazwischen Takte verliert (Lader, Lied), sieht die Engine
    // ein früheres Bild; im Slice liegt dort keine Eingabe.
    return std::min(frame, oracle_frame_of_tick(pass + 1));
}

void E2eRun::note_trigger(const Scene& now) {
    if (!field_clock_ || now.kind() != SceneKind::Field || trigger_frame_ >= 0) return;
    const auto& stage = static_cast<const FieldStage&>(now);
    if (!stage.actors()) return;
    for (const FieldEvent& e : stage.actors()->events())
        if (e.kind == FieldEvent::Kind::Button) {
            trigger_frame_ = oracle_frame_of_tick(field_ticks_run());
            trigger_script_ = e.script;
        }
}

void E2eRun::check_field_tick(const std::array<int, 4>& got, std::uint32_t pass) {
    const int frame = oracle_frame_of_tick(pass + 1) - 1;
    const Trace::Row* row = trace_.row(frame);
    if (!row || frame > kE2eFieldTaktUntil) return;
    const std::array<int, 4> want = {row->boy_x, row->boy_y, row->cam_x, row->cam_y};
    ++field_ticks_;
    if (got == want) return;
    if (!field_bad_++)
        field_first_ = evermore::format("Bild {}: Figur {}/{} Kamera {}/{} statt {}/{} {}/{}", frame, got[0], got[1],
                                        got[2], got[3], want[0], want[1], want[2], want[3]);
}

void E2eRun::feed_rng(script::Vm& vm) {
    if (!field_clock_) return;
    // Beim Start des Flugs ($0E72 = 4) läuft die Naht einmal: der Weg des Flugs hängt am Bildzähler.
    if (vm.r16(0x0E72) == 4) return vm.w16(script::kNmiCount, kE2eFlightNmiCount);
    const std::uint32_t pass = vm.r32(script::kTick) - field_own_tick_;
    const int begun = oracle_frame_of_tick(pass), next = oracle_frame_of_tick(pass + 1);
    const bool in_jungle = e2e_jungle_map(vm.r16(script::kMap));
    if (in_jungle) vm.w16(script::kNmiCount, static_cast<std::uint16_t>(begun - kE2eJungleNmiLag));
    // Die Leerlaufschleife dieses Durchlaufs beginnt auf dem Block und in der Phase des Originals (Dschungel und Dorf).
    if (const auto s = jungle ? jungle->search(next - 1) : std::nullopt; s && s->rounds > 0) {
        vm.w16(kWramSearchBlock, s->block);
        vm.w16(kWramSearchPhase, s->phase);
    }
    if (in_jungle && jungle) {
        // Beim Laden der Karte zählt das Original den Zeitgeber nicht: erst ab dessen erstem Durchlauf.
        if (!timer_set_ && next - 1 >= kE2eJungleFirstPass)
            if (const auto t = jungle->timer(next - 2)) {
                vm.w16(0x0E9A, *t);
                timer_set_ = true;
            }
        if (const auto rng = jungle->rng_before(begun, next)) return test::set_trace_rng(vm, *rng);
    }
    const Trace::Row* row = trace_.row(next - 2);
    if (!row || row->rng == 0) return;
    test::set_trace_rng(vm, row->rng);
}

bool E2eRun::search(evermore::span<const std::uint8_t> wram, int done) const {
    if (field_clock_) {
        const std::uint32_t pass = peek_u32(wram, script::kTick) - field_own_tick_;
        const int frame = oracle_frame_of_tick(pass + 1) - 1;
        if (const auto* want = fight_.at(frame)) return search_on(*want, wram, done);
        if (jungle)
            if (const auto s = jungle->search(frame)) return done < s->rounds;
    }
    return done < kSearchRound;
}

GameSetup E2eRun::setup(IntroSeam seam, PassSeam map_seam, SearchSeam search_seam) {
    GameSetup s;
    s.logic_hz = 50;
    s.intro_seam = std::move(seam);
    s.map_seam = std::move(map_seam);
    s.search_seam = std::move(search_seam);
    return s;
}

void E2eRun::note_halt(const Scene& now) {
    if (!halt_.empty()) return;
    const script::Vm* vm = nullptr;
    if (now.kind() == SceneKind::Intro) vm = &static_cast<const IntroStage&>(now).scene().script();
    if (now.kind() == SceneKind::Field)
        if (const ScriptMap* map = static_cast<const FieldStage&>(now).script_map()) vm = &map->script();
    if (vm && !vm->error.empty()) halt_ = evermore::format("Bild {} in {}: {}", now.frame(), now.name(), vm->error);
}

void E2eRun::report() const {
    takt_.report();
    if (field_ticks_ > 0)
        std::printf("     Takt Karte 70: Figur und Kamera in %d von %d Durchläufen wie trace.csv%s\n",
                    field_ticks_ - field_bad_, field_ticks_, field_bad_ ? ("; zuerst " + field_first_).c_str() : "");
    if (intro_end_ == IntroEnd::Running)
        std::printf("     Vorspann bis zum letzten Prüfpunkt nicht verlassen\n");
    else
        std::printf("     Vorspann endet in Bild %d: %s\n", intro_end_frame_,
                    intro_handed_over() ? "Übergabe an Karte 70" : "Rückfall des Ablaufs auf Karte 70");
}

IntroSeam title_phase_seam(evermore::span<const std::uint8_t> original) {
    const std::uint8_t phase = original[kWramFigurePhase];
    const std::uint32_t tick = peek_u32(original, script::kTick);
    return [phase, tick](SceneCarry& c) {
        if (c.memory.size() < script::kWramSize) return;
        c.memory[kWramFigurePhase] = phase;
        write_u32(c.memory, script::kTick, tick);
    };
}

bool load_e2e_data(const std::string& rom_dir, E2eData& d) {
    const auto missing = [](const std::string& what) {
        skip(what);
        return false;
    };
    const auto oracle = dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    if (!read_trace(oracle / "trace.csv", d.trace)) return missing("trace.csv fehlt unter " + oracle.string());
    d.cps = list_checkpoints(oracle);
    if (d.cps.empty()) return missing("keine Orakel-Prüfpunkte unter " + oracle.string());
    add_continuation(oracle, d);
    d.intro_clock = PassClock::from_passes(intro_trace_dir(rom_dir) / "passes.txt");
    const auto passes = field_passes(rom_dir);
    d.field_clock = PassClock::from_passes(passes);
    d.lag = read_title_lag(std::filesystem::path(rom_dir).parent_path() / "title" / "oracle" / "nmi.txt");
    if (d.lag.clock.empty()) return missing("title/oracle/nmi.txt fehlt (verlorene Takte des Titels)");
    d.rom = load_europe_rom(rom_dir);
    if (d.rom.empty()) return missing("keine Europa-ROM unter " + rom_dir);
    if (!read_file(oracle / "20-name-junge-eingegeben" / "wram.bin", d.name_wram) ||
        d.name_wram.size() < script::kWramSize)
        return missing("WRAM von Prüfpunkt 20 fehlt unter " + oracle.string());
    const auto fight = dump_dir(rom_dir, "EVERMORE_FIGHT", std::filesystem::path("fight") / "s7") / "frames.bin";
    if (!d.jungle.load(passes)) skip("Dschungel nicht je Durchlauf geprüft, field/trace-s11 fehlt");
    // combat_probe.py und search_count.py ab Prüfpunkt 105 bis raptor-schritte, Bilder 24939 bis 28982.
    const auto jungle = jungle_probe(rom_dir);
    d.jungle.load_rng(jungle / "rng.txt");
    d.jungle.load_search(jungle / "search.txt");
    if (!d.jungle.search(kE2eJungleFirstPass))
        skip("Dschungel nicht Pflicht, " + (jungle / "search.txt").string() + " fehlt");
    if (!d.jungle.load_frames(jungle / "frames.bin"))
        skip("Halter des Jungen und geworfenes Geschoss nicht verglichen, " + (jungle / "frames.bin").string() +
             " fehlt");
    if (!d.fight.load(fight)) skip("Prüfpunkte 93 bis 97 nicht Pflicht, " + fight.string() + " fehlt");
    const auto first = dump_dir(rom_dir, "EVERMORE_FIRST_FIGHT", std::filesystem::path("fight") / "p5");
    if (!d.first_fight.load(first)) skip("erster Kampf nicht je Durchlauf geprüft, " + first.string() + " fehlt");
    return true;
}

bool run_to_checkpoint(E2eRun& run, const E2eData& d, const Checkpoint& c, int& target) {
    target = c.frame - d.lag.lost(c.frame);
    PassClock::At at;
    if (!d.intro_clock.empty() && c.frame <= d.intro_clock.last_frame() && d.intro_clock.at(c.frame, at)) {
        const bool reached = run.run_to_intro(at, d.intro_clock.first_tick(), target);
        target = run.scene().frame();
        if (reached) run.align_to(c.frame, &d.field_clock, checkpoint_tick(c));
        return reached;
    }
    if (run.has_field_clock() && c.frame >= kE2eFlightFirstPass && c.frame <= kE2eFlightUntil) {
        const bool reached = run.run_to_flight(c.frame, c.frame);
        target = run.scene().frame();
        return reached;
    }
    if (run.field_clock_covers(c.frame)) {
        const bool reached = run.run_to_field(c.frame, c.frame);
        target = run.scene().frame();
        return reached;
    }
    target = run.engine_frame_at(target);
    run.run_to(target);
    return run.scene().frame() == target;
}

}  // namespace evermore::test
