#pragma once
// Script VM for event scripts (maps, opening, title), recreated from game code in bank $8C.
//
// Derivation with addresses: secret-of-evermore-re/docs/scripts.md, section "Interpreter".
//
// State: the VM works on a memory image (banks $7E/$7F, 128 KiB), because scripts address their variables by
// address: flags and words from $2258 and $2834, slots from $28FC, actor fields through pointers such as $0F40.
// The image is game state, not PPU state: the VM never reads or writes VRAM, OAM, or registers. Commands that affect
// things outside the VM (actors, sound, brightness) use a handler registered by the scene with set_op(); it also
// works only on state.
//
// Execution follows the game: tick() is one pass of the main loop ($8EE417 increments $0B19, $8CD3E2 lets each slot
// in list $2F28 run until it yields).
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

// Random $80859B on the WRAM image mem ($0133-$013A): four words, each rotated (with the incoming carry) and
// incremented by the next one. carry: carry in and out. Used by the script VM and actor update (scene/player).
std::uint16_t random_step(evermore::span<std::uint8_t> mem, bool& carry);

class Vm {
public:
    // Command handler (opcode already read): reads operands with fetch*/expr and returns true if the slot continues
    // in the same pass (SEC in the original), false if it yields (CLC).
    using Op = std::function<bool(Vm&)>;

    explicit Vm(Bytes rom);

    std::vector<std::uint8_t> mem;  // working memory $7E:0000-$7F:FFFF, zeroed at cold start as in the oracle
    std::uint16_t r16(std::uint32_t addr) const;
    std::uint32_t r32(std::uint32_t addr) const;
    void w16(std::uint32_t addr, std::uint16_t value);
    void w32(std::uint32_t addr, std::uint32_t value);

    // Copies another VM's state (memory, runner, error), not its commands: used for scene copies.
    void copy_state(const Vm& from);
    // Map start script ($8CD27E): slot with the pointer from $93:801B + 5 * map, actor = $0F44.
    void start_map(int map);
    // Trigger or conversation script ($8CD241): script entry from the table at $93:8000 for actor, held by the slot
    // (+$3E). Starts on the next pass. 0 if no slot is free.
    std::uint16_t start(std::uint16_t script, std::uint16_t actor);
    // New slot with packed script pointer ($8CD2FD), appended to the list ($8CD26B).
    std::uint16_t spawn(std::uint32_t packed);
    // One main loop pass: increment $0B19, then run all slots.
    void tick();
    // Only the runner $8CD3EB, without the counter.
    void run_slots();
    // Only the counter: passes while the runner is blocked ($1438, see suspend).
    void count_tick();

    // Set during gameplay, empty for the oracle: a slot error does not stop the VM. The slot and its callers are
    // freed, abandoned receives its actor (0: none) and the error, and the other slots keep running.
    using Abandoned = std::function<void(Vm&, std::uint16_t, const std::string&)>;
    void set_abandoned(Abandoned fn) { abandoned_ = std::move(fn); }
    bool recovers() const { return static_cast<bool>(abandoned_); }
    // First gap: the aborted slot or the VM stop; empty if neither occurred.
    const std::string& gap() const { return first_gap_.empty() ? error : first_gap_; }

    // A command that runs main loop passes in the original (SHOW_TEXT sets text and calls $8EE3EF for each pause and
    // slow glyph) suspends the runner: the handler calls suspend() and returns false. No slots run until resume()
    // (in the original, $1438 blocks the runner in the inner passes); resume() continues the slot after the command,
    // then runs the rest of the list, as on return with SEC.
    void suspend();
    void resume();
    // Expression $2C ($8CF040, selection in text window): choose gets the preceding value as the first row. With true,
    // the VM waits for answer() and evaluates the same command again; with false, there is no selection.
    std::function<bool(std::uint16_t first)> choose;
    // Expressions $5A ($8CF3A3) and $5B ($8CF3E7): open the buy or sell ring around the figure given; answered like
    // choose. With false the value is 0, or what answer() gave at once.
    void set_shop_ring(std::function<bool(std::uint16_t keeper, bool sell)> open) { shop_ring_ = std::move(open); }
    void answer(std::uint16_t value) { answer_ = value; }
    bool suspended() const { return suspended_; }

    // For commands: subscript that replaces its caller in the list and runs immediately ($8CD7C3, packed pointer).
    void call_packed(std::uint32_t packed);
    // $8CD2CE: free all slots, clear the list, clear flag $4B0, set the boy's and dog's holder counts to $4000.
    void clear_slots();
    // Clear the list while slots keep their state (new game start: the title slot remains occupied).
    void reset_list();
    // After mem was filled from another run: the end of its list ($86 is not in the memory of a map). Without this the
    // next script takes the place of the first one in the list, which then never runs again.
    void find_list_end();
    // End of a map change ($8CDF99): the running slot does not save its pointer; the runner starts the (new) list
    // from the beginning in the same pass ($80 = $FFFE).
    void restart_list();

    void set_op(std::uint8_t op, Op fn) { ops_[op] = std::move(fn); }
    bool handles(std::uint8_t op) const { return static_cast<bool>(ops_[op]); }
    // A call with arguments in front ($AF, $B0, $B4): reads the list for the new slot, then does what the plain call
    // does.
    static Op with_args(Op plain);

    // Map objects (section 3) belong to the map scene; WAIT_DEST queries them here ($0FB0, $1080/$10D0).
    std::function<int()> object_count = [] { return 0; };
    std::function<bool(int)> object_at_target = [](int) { return true; };
    // Actors belong to the scene: WAIT_DEST on an actor ($8CD636) queries which event bits the running slot should
    // wait for (0 = it only yields). Empty: command not implemented.
    std::function<std::uint16_t(Vm&, std::uint16_t)> wait_figure;

    // For handlers: operands of the running command.
    std::uint8_t fetch8();
    std::uint16_t fetch16();
    std::uint32_t fetch24();
    // Word from a text command -> text ID; the location is remembered for other languages (text/language.h).
    int fetch_text();
    std::vector<std::uint8_t> text(int id) const;  // bytes in the selected language
    std::uint16_t expr();                          // expression ($8CEE44), result as in the original: the low word
    std::uint16_t slot() const { return slot_; }
    std::uint32_t pc() const { return pc_; }
    void set_state(std::uint16_t state, std::uint16_t arg);  // slot is waiting (+3 state, +5 value)
    std::uint16_t rand(bool carry = false);                  // random $80859B through $0133-$013A
    std::uint8_t rom8(std::uint32_t snes) const;
    std::uint16_t rom16(std::uint32_t snes) const;  // word (low byte first), 0 outside the ROM

    // Unimplemented command or expression byte: the VM stops and error says where. No exception is thrown during a
    // tick.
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

    Bytes rom_;  // non-owning view: the ROM must outlive the VM
    std::array<Op, 256> ops_{};
    Abandoned abandoned_;
    std::string first_gap_;
    std::uint16_t slot_ = 0;                // $7E
    std::uint16_t index_ = 0;               // $80: position in the list
    std::map<int, std::uint32_t> text_at_;  // Text-ID -> SNES-Adresse ihres Textbefehlsworts
    std::uint32_t pc_ = 0;                  // $82-$84
    std::uint16_t list_end_ = 0;            // $86
    bool save_pc_ = true;                   // $83 != 0
    std::optional<std::uint16_t> answer_;
    std::function<bool(std::uint16_t, bool)> shop_ring_;
    bool redo_ = false;                 // the running command waits for answer() and runs again
    bool suspended_ = false;            // runner is paused in a command that runs passes
    bool continue_slot_ = true;         // resume() continues the slot (not after restart_list)
    std::uint16_t lo_ = 0, hi_ = 0;     // $02/$04: expression value, hi determines the sign
    std::vector<std::uint16_t> stack_;  // PHA/PLA for expressions
};

}  // namespace evermore::script
