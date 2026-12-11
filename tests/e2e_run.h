#pragma once
// Der Ablauf der Engine mit den Eingaben des Slice-Orakels (engine/game, ohne Fenster und Ton) samt den Daten, die er
// braucht: für die Abnahme je Prüfpunkt (tests/test_e2e.cpp) und das Durchspielen ab dem Sieg
// (tests/test_playthrough.cpp). Eingaben und Takt: Kopf von tests/test_e2e.cpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "e2e_fight.h"
#include "e2e_jungle.h"
#include "e2e_trace.h"
#include "fight_frames.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/scene_carry.h"
#include "script/memory.h"
#include "support.h"

namespace evermore::test {

// Karte 70 Takt für Takt: Figur (boy_x, boy_y) und Kamera nach jedem Durchlauf gegen trace.csv, Pflicht bis zu diesem
// Bild des Orakels (Prüfpunkt 78; ab 20157 das Ringmenü). Darin der Lauf des Jungen über die gesuchte Spur ($6C).
inline constexpr int kE2eFieldTaktUntil = 20155;
inline constexpr int kE2eFightStart = 21239;  // erstes Bild des Mitschnitts mit Durchlauf nach dem Ringmenü

inline constexpr std::size_t kWramFigurePhase = 0x0F38;  // Bildtakt der Figurenschleife ($8FAF7B)
// Flug der Fluchtkapsel (Mesen-Mitschnitt ab Prüfpunkt 101): erster Durchlauf der Flugschleife $80C284 in Bild 24328,
// der Bildzähler $0100 stand beim Aufbau auf $5B51 (das Original zählt ihn beim Lied laden nicht). Bis Prüfpunkt 105
// (Bild 24846) zählt Bild für Bild ab dem Start des Flugs.
inline constexpr int kE2eFlightFirstPass = 24328, kE2eFlightUntil = 24846;
inline constexpr std::uint16_t kE2eFlightNmiCount = 0x5B51;
// Im Dschungel steht der Bildzähler $0100 des Originals um so viel hinter dem Bild (Prüfpunkte 106 bis 133): er zählt
// beim Laden von Liedern nicht, beim Wechsel auf Karte 92 läuft er weiter. Das Blinken der Weiter-Marke in den Texten
// hängt daran ($8CA60F).
inline constexpr int kE2eJungleNmiLag = 1066;
// So kurz vor dem nächsten Durchlauf zählt ein Prüfpunkt von dessen Beginn aus (E2eRun::run_to_field).
inline constexpr int kE2eNearNextPass = 4;
inline constexpr int kE2eJungleFirstPass = 25083;  // erster Durchlauf nach dem Laden der Karte
// Figur des Jungen ($4EA3, $4EA5 = Block $4E89 + $1A, + $1C; Spalten boy_x, boy_y in trace.csv) und Kamera ($59, $5B).
inline constexpr std::size_t kWramBoyX = 0x4EA3, kWramBoyY = 0x4EA5, kWramCamX = 0x0059, kWramCamY = 0x005B;

// Verlorene Bilder des Titels bis Bild F aus title/oracle/nmi.txt (je Bild: Bild, fertig, Takt): F - Takt wächst um
// jeden verlorenen Takt. Bis Prüfpunkt 16 hat der Slice-Lauf dieselben Takte (WRAM $0B19 der Prüfpunkte 11 bis 16 =
// Takt in nmi.txt + 1); nach START zählt der Tastendruck (0).
struct TitleLag {
    PassClock clock;
    int lost(int frame) const { return frame >= kSliceStartStep ? 0 : clock.lost(frame); }
};

// Spielzustand der Szene als WRAM-Abbild, soweit sie einen führt (Vorspann: Speicher der VM, Karte mit Spielerfigur).
evermore::span<const std::uint8_t> scene_memory(const evermore::game::Scene& s);

// Takt zwischen den Prüfpunkten: INIDISP jedes Bilds gegen trace.csv (Helligkeit und Austastung zeigen Blenden und
// Szenenwechsel), je Szene das erste abweichende Bild und die Zahl der Bilder. Nur Bericht.
struct Takt {
    struct Entry {
        int first = -1, got = 0, want = 0, count = 0;
    };
    std::map<std::string, Entry> scenes;
    std::vector<std::string> order;

    void check(const evermore::game::Scene& s, const Trace& t);
    void report() const;
};

// Der Ablauf mit den Eingaben des Orakels, Bild für Bild bis zu einem Ziel.
class E2eRun {
public:
    E2eRun(const evermore::game::GameData& data, const Trace& trace, const FightFrames& fight,
           FirstFightCheck& first_fight, evermore::game::IntroSeam seam);
    // Einstieg mitten im Ablauf: die erste Szene ist die Karte aus dem Abzug eines Prüfpunkts, mit denselben Nähten.
    // Danach align_to mit dessen Bild und Takt.
    E2eRun(const evermore::game::GameData& data, const Trace& trace, const FightFrames& fight,
           FirstFightCheck& first_fight, std::unique_ptr<evermore::game::FieldStage> first);
    // Ein Bild mit eigenen Tasten statt denen des Orakels (hinter dem Mitschnitt, tests/test_playthrough.cpp).
    void step_with(std::uint16_t pad);

    // Prüfung je Durchlauf samt Zufall und Wegsuche im Dschungel, nullptr ohne.
    JungleCheck* jungle = nullptr;

    // Erster Halt einer Skript-VM (Vorspann oder Karte) mit Bild, leer ohne Halt: ab da läuft kein Skript mehr.
    const std::string& halt() const { return halt_; }

    // Bis die Szene bei Bild target steht; Bildgrenze gegen stehende Szenen (Ende von BootScene ohne START).
    void run_to(int target);
    // Im Vorspann Takt für Takt (die Engine verliert dort keine Takte, docs/plan.md): bis der Takt, der im Mitschnitt
    // at.tick ist (gezählt ab dessen erstem Durchlauf first_tick), begonnen hat, und at.frames_after Bilder danach,
    // höchstens bis der nächste Durchlauf beginnt (dessen NMI zeigt den Stand nach at.tick). Endet der Vorspann nach
    // at.tick, bevor at.frames_after Bilder um sind (sein letzter Takt), zählen die Bilder in der Karte weiter. false,
    // wenn der Ablauf den Vorspann vor at.tick verlässt oder bis Bild limit nicht hinkommt.
    bool run_to_intro(const PassClock::At& at, std::uint32_t first_tick, int limit);
    const evermore::game::Scene& scene() const { return game_.flow().scene(); }
    // Bild des zuletzt angelaufenen Prüfpunkts: das der Szene, oder ein früheres (run_to_field).
    const evermore::PpuState& picture() const { return held_ ? *held_ : scene().ppu(); }
    // Karte 70 hat die Übergabe des regulär beendeten Vorspanns bekommen (FieldStage::handed_over), nicht den
    // Rückfall des Ablaufs.
    bool intro_handed_over() const { return intro_end_ == IntroEnd::HandedOver; }
    // Übergabe der Namenseingabe an den Vorspann (Spielzustand), nullptr, solange es keine gab.
    const evermore::game::SceneCarry* name_carry() const { return name_carry_.get(); }
    void report() const;
    // Nach dem Vorspann: das Original ist um die Takte, die es dort verloren hat, später dran. Die Uhr richtet sich am
    // letzten Prüfpunkt des Vorspanns aus (oracle_frame = Bild des Orakels, das die Szene jetzt zeigt, base_tick = sein
    // Zähler $0B19); danach läuft die Karte Takt für Takt: Schritt n der Engine ist der Durchlauf base_tick + n des
    // Originals, und ein Prüfpunkt oder eine Taste im Bild F des Orakels gehört zu dem Durchlauf, der bis F begonnen
    // hat (clock, Mitschnitt der Durchläufe ab dem Spielstand von Prüfpunkt 72, tools/field/intro_trace.py).
    void align_to(int oracle_frame, const PassClock* clock, std::uint32_t base_tick);
    bool has_field_clock() const { return field_clock_ != nullptr; }
    bool has_fight() const { return fight_.at(kE2eFightStart) != nullptr; }
    // Der Mitschnitt des Dschungels (Zufall und Wegsuche) liegt vor.
    bool has_jungle() const { return jungle && jungle->search(kE2eJungleFirstPass).has_value(); }
    // Hat die Uhr der Karte das Bild? Dann zählt run_to_field Takte: Skripte warten Bilder ohne Durchlauf.
    bool field_clock_covers(int oracle_frame) const;
    bool run_to_field(int oracle_frame, int limit);
    // Bild des Orakels im Flug: läuft bis zu dessen Start und dann Bild für Bild; false, wenn bis limit keiner beginnt.
    bool run_to_flight(int oracle_frame, int limit);
    int oracle_ahead() const { return oracle_ahead_; }
    // Bild des Orakels und Skript des ersten Knopfauslösers, den die Karte erkannt hat (-1 bis dahin).
    int trigger_frame() const { return trigger_frame_; }
    std::uint16_t trigger_script() const { return trigger_script_; }
    int field_ticks() const { return field_ticks_; }
    int field_bad() const { return field_bad_; }
    const std::string& field_first() const { return field_first_; }
    // Bild der Engine, das den Stand zeigt, den das Original in Bild oracle_frame zeigt.
    int engine_frame_at(int oracle_frame) const;
    // Bild des Orakels, dessen Tasten der Schritt zum Bild engine_frame der Engine liest (Durchlauf base_tick + n).
    int oracle_frame_of(int engine_frame) const;
    // Im Ringmenü und seinen Seiten gibt es keine Durchläufe: Bild der Engine zum Bild des Orakels, Bild für Bild ab
    // dem letzten Durchlauf gezählt, wie die Tasten (input_frame).
    int menu_frame_at(int oracle_frame) const {
        return pass_frame_ + oracle_frame - oracle_frame_of_tick(field_ticks_run());
    }

private:
    // Durchläufe der Szene seit der Ausrichtung ($0B19) und das Bild, in dem das Original den n-ten davon begann.
    std::uint32_t field_ticks_run() const { return peek_u32(scene_memory(scene()), script::kTick) - field_own_tick_; }
    int oracle_frame_of_tick(std::uint32_t n) const { return field_clock_->frame_of(field_base_tick_ + n).value_or(0); }
    // Figur und Kamera im Abbild der Karte, leer ohne sie.
    std::optional<std::array<int, 4>> field_state() const;
    void step();
    void advance();  // ein Bild mit den Tasten in pad_
    void note_halt(const evermore::game::Scene& now);

    // Bild des Orakels, dessen Tasten der nächste Schritt liest. Im Ringmenü gibt es keine Durchläufe: ein Schritt
    // ist ein Videobild, gezählt ab dem letzten Durchlauf.
    int input_frame(const evermore::game::Scene& s) const;
    void note_trigger(const evermore::game::Scene& now);
    // Figur und Kamera nach Durchlauf pass gegen trace.csv: im Original steht das am Ende des Bilds vor dem Beginn des
    // nächsten Durchlaufs.
    void check_field_tick(const std::array<int, 4>& got, std::uint32_t pass);
    // Zufall des Originals vor den Figuren eines Durchlaufs (er dreht ihn in der Leerlaufschleife weiter, davon hängen
    // die Wege der Figuren ab): aus trace.csv der Stand, mit dem sie liefen. Wartet der Durchlauf Bilder, laufen sie im
    // letzten Bild vor dem nächsten.
    // Im Dschungel kommt dazu einmal der Stand des Zeitgebers $0E9A: sein Ablauf zieht zweimal ($8FDBE3, $8FDBF0)
    // vor den Figuren. Offen: bis zum Dschungel zählt die Engine ihn anders als das Original (docs/architecture.md).
    void feed_rng(script::Vm& vm);
    // Wegsuche der Leerlaufschleife: so weit wie im Original, wo der Mitschnitt des Kampfs das Bild hat, im Dschungel
    // so oft wie dort gezählt, sonst wie im Spiel eine Runde.
    bool search(evermore::span<const std::uint8_t> wram, int done) const;
    static evermore::game::GameSetup setup(evermore::game::IntroSeam seam, PassSeam map_seam, SearchSeam search_seam);
    evermore::game::GameSetup own_setup(evermore::game::IntroSeam seam);
    std::unique_ptr<evermore::game::Scene> seamed(std::unique_ptr<evermore::game::FieldStage> stage);
    const Trace& trace_;
    const FightFrames& fight_;
    FirstFightCheck& first_fight_;
    const evermore::game::KeyMap map_ = evermore::game::KeyMap::defaults();
    std::uint16_t pad_ = 0;
    evermore::game::Game game_;
    evermore::debug::KeyDown keys_;
    Takt takt_;
    enum class IntroEnd : std::uint8_t { Running, HandedOver, Fallback } intro_end_ = IntroEnd::Running;
    int intro_end_frame_ = 0;
    int oracle_ahead_ = 0;
    const PassClock* field_clock_ = nullptr;
    std::uint32_t field_base_tick_ = 0;
    int field_base_frame_ = 0;
    int pass_frame_ = 0;  // eigenes Bild, in dem der letzte Durchlauf begann
    int field_ticks_ = 0, field_bad_ = 0;
    std::uint32_t field_own_tick_ = 0;  // $0B19 der Szene an der Ausrichtung
    int trigger_frame_ = -1;
    std::uint16_t trigger_script_ = 0;
    std::string field_first_;
    std::shared_ptr<const evermore::game::SceneCarry> name_carry_;
    std::string halt_;
    bool timer_set_ = false;
    bool intro_seen_ = false;
    std::uint32_t begun_tick_ = ~0u;
    int flight_start_ = -1;
    std::optional<evermore::PpuState> held_;
    int begun_frame_ = 0;
};

// Alles, was der Ablauftest liest.
struct E2eData {
    Trace trace;
    std::vector<Checkpoint> cps;
    PassClock intro_clock;  // Durchläufe des Vorspanns (wie tests/test_intro.cpp), ohne sie nach Bildern
    PassClock field_clock;  // Durchläufe von Karte 70 ab Prüfpunkt 72 (docs/slice.md)
    TitleLag lag;
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> name_wram;  // Prüfpunkt 20: Name eingegeben, gleich danach beginnt der Vorspann
    FightFrames fight;                    // Mitschnitt des ersten Kampfs (fight/s7), darf fehlen
    FirstFightCheck first_fight;          // Mitschnitt ab Prüfpunkt 73 (fight/p5), darf fehlen
    JungleCheck jungle;                   // Dschungel (field/trace-s11, fight/jungle-s11), darf fehlen
};

// false mit skip(), wenn etwas Nötiges fehlt.
bool load_e2e_data(const std::string& rom_dir, E2eData& d);
// Prüfnaht (game/flow.h, IntroSeam): der Vorspann bekommt Bildtakt $0F38 und Durchlaufzähler $0B19 des Originals an
// Prüfpunkt 20, sonst alles aus der eigenen Übergabe. Den Zähler liest auf Karte 70 das Blinken beim Laden ($8F953F).
evermore::game::IntroSeam title_phase_seam(evermore::span<const std::uint8_t> original);
// Läuft bis zum Prüfpunkt c; target ist das eigene Bild, das ihn zeigt. false, wenn der Ablauf nicht hinkommt.
bool run_to_checkpoint(E2eRun& run, const E2eData& d, const Checkpoint& c, int& target);

}  // namespace evermore::test
