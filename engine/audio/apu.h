#pragma once
// Sound hardware without a processor: 64 KiB of sound RAM, S-DSP (third_party/snes_dsp), three timers, and four ports
//  to the SNES CPU, clocked in SPC700 ticks. The sound driver itself does not run as code, but is reimplemented
// (audio/driver), which operates this hardware tick by tick like the original driver.
//
// Timing matches Mesen2 (calibrated against the hardware): each SPC700 tick first runs one DSP step and one
//  timer tick, then the bus access. The cycle counter uses half ticks like Mesen (2 per SPC700 tick), so
// emulator captures match without conversion.
#include <cstdint>
#include <functional>
#include <vector>

#include "snes_dsp.h"

namespace evermore::audio {

// SPC half ticks per SNES master clock (Mesen2 spc.clockRatio, PAL: 32040 Hz * 64 / 21281370 Hz * 2).
constexpr double kClockRatio = 0.096354698969098;

// The cycle count at which a write from the SNES CPU to a port becomes visible to the SPC. target is the
//  master clock of the access multiplied by kClockRatio. As in Mesen2 Spc::Run, before the access the SPC catches up to
// (int64)target - 1 at (spc_pos, the cycle count it reaches afterward; initially the current cycle); if the value is
// still within the same half tick (target - spc_pos <= 1), it takes effect at the next bus access; otherwise one tick
// later.
std::uint64_t port_visible_at(std::uint64_t& spc_pos, double target);

//  Timers 0 and 1 count at 8 kHz (rate 128 in half ticks); timer 2 counts at 64 kHz (rate 16).
struct ApuTimer {
    std::uint8_t rate = 128;
    bool enabled = false;
    bool timers_enabled = true;
    std::uint8_t output = 0x0F;
    std::uint8_t stage0 = 0, stage1 = 0, prev_stage1 = 0, stage2 = 0, target = 0;

    void clock();
    // step half ticks; a large step passes every edge a run of small ones would.
    void run(int step);
    void set_enabled(bool on);
    std::uint8_t read_output();
};

class Apu {
public:
    Apu();
    // dsp points to its own ram: this object cannot be copied.
    Apu(const Apu&) = delete;
    Apu& operator=(const Apu&) = delete;

    // Copy the state of another sound chip (snapshot): everything except generated samples and on_dsp_write.
    void load_state(const Apu& from);

    // One SPC700 tick: accept port writes, run the DSP step, then the timers.
    void tick();
    // n ticks without a bus access between them: nothing reads the timers meanwhile, so they catch up once at the end.
    void ticks(int n);

    // Access $F0-$FF with the same effect as an SPC700 read or write instruction.
    std::uint8_t io_read(std::uint16_t a);
    void io_write(std::uint16_t a, std::uint8_t v);

    // SPC700 bus access: IPL ROM ($FFC0-$FFFF while mapped), registers $F0-$FF, otherwise sound RAM.
    std::uint8_t read(std::uint16_t a) { return a >= 0xFFC0 && rom_enabled ? ipl_rom(a) : io_read(a); }
    void write(std::uint16_t a, std::uint8_t v) { io_write(a, v); }
    // Byte from the IPL ROM (hardware loader, 64 bytes starting at $FFC0).
    static std::uint8_t ipl_rom(std::uint16_t a);

    // Write from the SNES CPU to port p, visible to the SPC starting at the bus access after cycle count at. Multiple
    //  writes to the same port at the same cycle: the last one takes effect, as in the hardware (the port holds only
    //  one
    // value). Commands therefore go through Sound, which sends each only after the previous one is accepted.
    void post_cpu_write(std::uint64_t at, int port, std::uint8_t value);
    void clear_cpu_writes() { pending_.clear(); }

    std::uint64_t cycle = 0;  // half SPC700 ticks (Mesen unit)
    std::uint8_t ram[0x10000] = {};
    snes_dsp::Dsp dsp;
    ApuTimer timer[3];
    std::uint8_t cpu_regs[4] = {};  // SNES -> SPC ($2140-$2143 or $F4-$F7 when read)
    std::uint8_t out_regs[4] = {};  // SPC -> SNES
    std::uint8_t ram_regs[2] = {};
    std::uint8_t dsp_addr = 0;
    bool rom_enabled = true;
    bool write_enabled = true;

    std::vector<std::int16_t> samples;  // L, R alternating, 32 kHz
    // Every write to a DSP register: (cycle count, register, value). Used to compare with the original.
    std::function<void(std::uint64_t, std::uint8_t, std::uint8_t)> on_dsp_write;

private:
    void step_sound();

    struct Pending {
        std::uint64_t at;
        int port;
        std::uint8_t value;
    };
    std::vector<Pending> pending_;
};

}  // namespace evermore::audio
