#pragma once
// Reference APU for the tests only: the SPC700 of LakeSnes (third_party/lakesnes, MIT) keeps running the real sound
// driver of the game from a Mesen2 dump, with the engine's S-DSP (third_party/snes_dsp) and timers and ports
// timed like Mesen2, from the engine (audio::Apu).
// Never in evermore.exe: the game's sound driver does not run at run time (docs/plan.md).
//
// tools/mesen/apu_dump.lua in secret-of-evermore-re creates the dumps: <prefix>aram.bin, dsp.bin, state.txt
// (all spc.* keys of emu.getState()) and ports.txt (writes of the SNES CPU to $2140-$2143).
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/apu.h"

struct Spc;

namespace evermore::test {

struct ApuDump {
    std::vector<std::uint8_t> aram;  // 64 KiB
    std::vector<std::uint8_t> dsp;   // 128 registers
    std::map<std::string, std::string> state;
    bool ok = false;

    long long num(const std::string& key, long long fallback = -1) const;
};

ApuDump load_apu_dump(const std::string& prefix);

struct PortWrite {
    double target = 0;  // master cycle * clock ratio of Mesen (SPC cycles times 2)
    int port = 0;
    std::uint8_t value = 0;
};
// One line of the port log ("... port=P value=V mc=M target=T spccycle=S"), nothing else.
std::optional<PortWrite> parse_port_line(const std::string& line);
std::vector<PortWrite> load_port_log(const std::string& path);

// Load the state of a dump (sound RAM, DSP registers and internal state, timers, ports) into an APU. The
// envelope phase of the voices is missing in Mesen's output: voices with envelope 0 and no KON lead count as
// faded out (release). false when the dump is incomplete or a voice is sounding (phase not certain).
bool load_apu_state(const ApuDump& d, audio::Apu& apu);

// Schedule the writes of the SNES CPU from a log into the APU (from their cycle on, audio::port_visible_at).
void post_port_log(audio::Apu& apu, const std::vector<PortWrite>& writes);

// Differences between an APU and a dump (empty = equal): cycle, sound RAM, DSP registers and internal state,
// timers.
std::vector<std::string> diff_apu(const audio::Apu& apu, const ApuDump& d);

// SPC700 of LakeSnes on the bus of the engine APU (audio::Apu: DSP, timers, ports, IPL ROM): runs the real driver.
class ApuOracle {
public:
    ApuOracle();
    ApuOracle(const ApuOracle&) = delete;
    ApuOracle& operator=(const ApuOracle&) = delete;

    // Take over a dump (load_apu_state) including the SPC700 registers.
    bool load(const ApuDump& d);

    // Writes of the SNES CPU that arrive after the dump (times as in Mesen2, audio::port_visible_at).
    void set_port_log(const std::vector<PortWrite>& writes);

    // Runs instruction by instruction until the cycle counter (Mesen unit, 2 per SPC700 cycle) reaches cycle.
    void run_until(std::uint64_t cycle);
    // Runs instruction by instruction until n output samples exist.
    void run_samples(std::size_t n);

    std::uint16_t pc() const;
    // diff_apu plus the SPC700 registers.
    std::vector<std::string> diff(const ApuDump& d) const;

    audio::Apu apu;
    struct SpcFree {
        void operator()(Spc* s) const;  // spc_free
    };
    std::unique_ptr<Spc, SpcFree> spc;
    std::function<void(std::uint16_t)> on_exec;  // before every instruction, with the PC (optional)
    // Every bus access: kind ('R', 'W', 'I' for an idle cycle), address (0 for 'I'), for the timing analysis.
    std::function<void(char, std::uint16_t)> on_access;
};

}  // namespace evermore::test
