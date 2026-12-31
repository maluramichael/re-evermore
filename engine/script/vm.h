#pragma once
// Skript-VM der Ereignisskripte (Karten, Vorspann, Titel), nachgebaut aus dem Spielcode in Bank $8C.
//
// Herleitung mit Adressen: secret-of-evermore-re/docs/scripts.md, Abschnitt "Interpreter".
//
// Zustand: die VM arbeitet auf einem Abbild des Arbeitsspeichers (Bank $7E/$7F, 128 KiB), weil die Skripte ihre
// Variablen über Adressen ansprechen: Flags und Wörter ab $2258 und $2834, Slots ab $28FC, Figurenfelder über
// Zeiger wie $0F40. Das Abbild ist Spielzustand, kein PPU-Zustand: die VM liest und schreibt nie VRAM, OAM oder
// Register. Was ein Befehl außerhalb der VM bewirkt (Figuren, Ton, Helligkeit), erledigt ein Handler, den die
// Szene mit set_op() einträgt; er arbeitet ebenfalls nur auf Zustand.
//
// Ablauf wie im Spiel: tick() ist ein Durchlauf der Hauptschleife ($8EE417 zählt $0B19 hoch, $8CD3E2 lässt jeden
// Slot der Liste $2F28 laufen, bis er abgibt).
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "script/memory.h"

namespace evermore::script {

// Zufall $80859B auf dem WRAM-Abbild mem ($0133-$013A): vier Wörter, jedes rotiert (mit dem Übertrag davor) und um das
// nächste erhöht. carry: Übertrag hinein und heraus. Für die Skript-VM und den Figurendurchlauf (scene/player).
std::uint16_t random_step(evermore::span<std::uint8_t> mem, bool& carry);

class Vm {
public:
    // Handler eines Befehls (Opcode schon gelesen): liest seine Operanden mit fetch*/expr und gibt true zurück, wenn
    // der Slot im selben Durchlauf weiterläuft (SEC im Original), false, wenn er abgibt (CLC).
    using Op = std::function<bool(Vm&)>;

    explicit Vm(Bytes rom);

    std::vector<std::uint8_t> mem;  // Arbeitsspeicher $7E:0000-$7F:FFFF, beim Kaltstart null wie im Orakel
    std::uint16_t r16(std::uint32_t addr) const;
    std::uint32_t r32(std::uint32_t addr) const;
    void w16(std::uint32_t addr, std::uint16_t value);
    void w32(std::uint32_t addr, std::uint32_t value);

    // Übernimmt den Stand einer anderen VM (Speicher, Läufer, Fehler), nicht ihre Befehle: für Kopien einer Szene.
    void copy_state(const Vm& from);
    // Startskript einer Karte ($8CD27E): Slot mit dem Zeiger aus $93:801B + 5 * Karte, Figur = $0F44.
    void start_map(int map);
    // Skript eines Auslösers oder Gesprächs ($8CD241): Eintrag script der Tabelle ab $93:8000 für die Figur actor, die
    // der Slot hält (+$3E). Läuft ab dem nächsten Durchlauf. 0, wenn kein Slot frei ist.
    std::uint16_t start(std::uint16_t script, std::uint16_t actor);
    // Neuer Slot mit gepacktem Skriptzeiger ($8CD2FD), hinten an die Liste gehängt ($8CD26B).
    std::uint16_t spawn(std::uint32_t packed);
    // Ein Durchlauf der Hauptschleife: $0B19 hochzählen, dann alle Slots.
    void tick();
    // Nur der Läufer $8CD3EB, ohne den Zähler.
    void run_slots();
    // Nur der Zähler: Durchläufe, in denen der Läufer gesperrt ist ($1438, siehe suspend).
    void count_tick();

    // Im Spiel gesetzt, gegen das Orakel leer: ein Slot mit Fehler hält die VM dann nicht an. Er wird samt seinen
    // Rufern frei, abandoned bekommt seine Figur (0: keine) und den Fehler, die übrigen Slots laufen weiter.
    using Abandoned = std::function<void(Vm&, std::uint16_t, const std::string&)>;
    void set_abandoned(Abandoned fn) { abandoned_ = std::move(fn); }
    bool recovers() const { return static_cast<bool>(abandoned_); }
    // Erste Lücke: der abgebrochene Slot oder der Halt der VM, leer ohne.
    const std::string& gap() const { return first_gap_.empty() ? error : first_gap_; }

    // Ein Befehl, der im Original selbst Durchläufe der Hauptschleife ausführt (SHOW_TEXT setzt den Text und ruft
    // je Pause und langsamer Glyphe $8EE3EF), unterbricht den Läufer: der Handler ruft suspend() und gibt false
    // zurück. Bis resume() laufen keine Slots (im Original sperrt $1438 den Läufer in den inneren Durchläufen);
    // resume() setzt den Slot nach dem Befehl fort und danach den Rest der Liste, wie die Rückkehr mit SEC.
    void suspend();
    void resume();
    // Ausdruck $2C ($8CF040, Auswahl im Textfenster): choose bekommt den Wert davor als erste Zeile. Mit true wartet
    // die VM, bis answer() kommt, und wertet dann denselben Befehl neu aus; mit false gibt es keine Auswahl.
    std::function<bool(std::uint16_t first)> choose;
    // Expressions $5A ($8CF3A3) and $5B ($8CF3E7): open the buy or sell ring around the figure given; answered like
    // choose. With false the value is 0, or what answer() gave at once.
    void set_shop_ring(std::function<bool(std::uint16_t keeper, bool sell)> open) { shop_ring_ = std::move(open); }
    void answer(std::uint16_t value) { answer_ = value; }
    bool suspended() const { return suspended_; }

    // Für Befehle: Unterskript, das den Rufer in der Liste ersetzt und sofort läuft ($8CD7C3, gepackter Zeiger).
    void call_packed(std::uint32_t packed);
    // $8CD2CE: alle Slots frei, Liste leer, Flag $4B0 aus, Halter von Junge und Hund auf $4000.
    void clear_slots();
    // Liste leeren, Slots behalten ihren Zustand (Start eines neuen Spiels: der Titel-Slot bleibt belegt).
    void reset_list();
    // After mem was filled from another run: the end of its list ($86 is not in the memory of a map). Without this the
    // next script takes the place of the first one in the list, which then never runs again.
    void find_list_end();
    // Ende eines Kartenwechsels ($8CDF99): der laufende Slot speichert seinen Zeiger nicht, der Läufer fängt die
    // (neue) Liste im selben Durchlauf vorne an ($80 = $FFFE).
    void restart_list();

    void set_op(std::uint8_t op, Op fn) { ops_[op] = std::move(fn); }
    bool handles(std::uint8_t op) const { return static_cast<bool>(ops_[op]); }
    // A call with arguments in front ($AF, $B0, $B4): reads the list for the new slot, then does what the plain call
    // does.
    static Op with_args(Op plain);

    // Kartenobjekte (Abschnitt 3) gehören zur Kartenszene; WAIT_DEST fragt sie hierüber ab ($0FB0, $1080/$10D0).
    std::function<int()> object_count = [] { return 0; };
    std::function<bool(int)> object_at_target = [](int) { return true; };
    // Figuren gehören zur Szene: WAIT_DEST auf eine Figur ($8CD636) fragt hier, auf welche Ereignisbits der laufende
    // Slot warten soll (0 = er gibt nur ab). Leer: Befehl ohne Nachbau.
    std::function<std::uint16_t(Vm&, std::uint16_t)> wait_figure;

    // Für Handler: Operanden des laufenden Befehls.
    std::uint8_t fetch8();
    std::uint16_t fetch16();
    std::uint32_t fetch24();
    // Wort eines Textbefehls -> Text-ID; die Stelle bleibt für andere Sprachen gemerkt (text/language.h).
    int fetch_text();
    std::vector<std::uint8_t> text(int id) const;  // Bytes in der gewählten Sprache
    std::uint16_t expr();                          // Ausdruck ($8CEE44), Ergebnis wie das Original: das untere Wort
    std::uint16_t slot() const { return slot_; }
    std::uint32_t pc() const { return pc_; }
    void set_state(std::uint16_t state, std::uint16_t arg);  // Slot wartet (+3 Zustand, +5 Wert)
    std::uint16_t rand(bool carry = false);                  // Zufall $80859B über $0133-$013A
    std::uint8_t rom8(std::uint32_t snes) const;
    std::uint16_t rom16(std::uint32_t snes) const;  // Wort (unteres Byte zuerst), außerhalb der ROM 0

    // Befehl oder Ausdrucksbyte ohne Nachbau: die VM hält an, error sagt wo. Im Takt wird nicht geworfen.
    std::string error;
    void fail(const std::string& what);

    static std::uint32_t unpack(std::uint32_t packed);  // gepackter Skriptzeiger -> SNES-Adresse ($8CD2FD)

private:
    void install_control_ops();
    void install_variable_ops();
    void install_call_ops();
    bool step();
    void run_slot(std::uint16_t y);
    void run_list_from(std::uint16_t index);
    void step_slot();
    void abandon();
    bool slot_ready(std::uint16_t y);
    void jump_rel(std::int16_t offset);
    bool sleep(std::uint16_t ticks);
    bool wait(std::uint16_t what);
    bool end_slot();
    std::uint16_t alloc(std::uint32_t packed);
    void append(std::uint16_t slot);
    void call(std::uint32_t packed);
    bool call_relative(std::uint32_t op_addr, std::uint16_t offset);
    void read_args();

    // Ausdrucksteile (expr.cpp)
    bool expr_constant(std::uint8_t index);
    bool expr_variable(std::uint8_t index);
    bool expr_arith(std::uint8_t index);
    bool expr_compare(std::uint8_t index);
    bool expr_special(std::uint8_t index);
    bool expr_answered(const std::function<bool(std::uint16_t)>& ask, std::uint16_t argument);
    void expr_mul();
    void expr_div();
    void expr_shift(bool left);
    std::uint16_t pop();

    Bytes rom_;  // nicht besitzende Sicht: die ROM muss länger leben als die VM
    std::array<Op, 256> ops_{};
    Abandoned abandoned_;
    std::string first_gap_;
    std::uint16_t slot_ = 0;                // $7E
    std::uint16_t index_ = 0;               // $80: Stelle in der Liste
    std::map<int, std::uint32_t> text_at_;  // Text-ID -> SNES-Adresse ihres Textbefehlsworts
    std::uint32_t pc_ = 0;                  // $82-$84
    std::uint16_t list_end_ = 0;            // $86
    bool save_pc_ = true;                   // $83 != 0
    std::optional<std::uint16_t> answer_;
    std::function<bool(std::uint16_t, bool)> shop_ring_;
    bool redo_ = false;                 // the running command waits for answer() and runs again
    bool suspended_ = false;            // Läufer steht in einem Befehl, der Durchläufe ausführt
    bool continue_slot_ = true;         // resume() setzt den Slot fort (nicht nach restart_list)
    std::uint16_t lo_ = 0, hi_ = 0;     // $02/$04: Wert des Ausdrucks, hi entscheidet über das Vorzeichen
    std::vector<std::uint16_t> stack_;  // PHA/PLA der Ausdrücke
};

}  // namespace evermore::script
