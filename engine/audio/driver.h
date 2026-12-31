#pragma once
// Reimplementation of the Secret of Evermore sound driver (Square's SPC700 driver, "AKAO" family) as standalone C++
// code.
//
// The driver does not run as SPC700 code: each routine is implemented here as a C++ function with the same control flow
// structure that operates on the variables at their original addresses in the sound RAM (Apu::ram), consuming exactly
// as many SPC700 cycles as the original, cycle for cycle (Apu::ticks). DSP registers, timers, and ports are read or
// written in the same instruction cycle as by the real driver. Only in this way does the output become bit-identical:
// the S-DSP reads its registers at fixed steps within each sample; a volume or KON change one cycle later can yield a
// different sample. The cycle counts per instruction and the placement of accesses are measured against the original
// (reference APU in tests/audio_oracle, matching Mesen2).
//
// Data (song sequences, instruments, BRR samples, driver tables) is loaded at runtime from the sound RAM, which
// audio/song_data fills from the player's ROM, exactly as the game does via the IPL loader.
//
// What is covered includes what the songs and sounds of the slice need from power-on through the jungle, including
// intro song 37 (list in docs/audio.md of secret-of-evermore-re). A path not yet reimplemented is not guessed:
// unsupported() records the original address, the test fails, and the engine logs it.
//
// Length (docs/conventions.md, target lengths of 60 and 800 lines): one function per original routine, split only at
// subroutines and jump targets of the original. Split off so far are seq_loop_check, seq_instrument,
// seq_loop_start, seq_note_voice, voice_setup_echo, voice_setup_sound, and the dsp_voice_* steps. Still too long and
// not yet further split are seq_track (154 lines), seq_note_voice, voice_setup, dsp_tick, dsp_voice_envelope,
// lfo_setup and env_tail; this is open. That is why driver.cpp, driver_voice.cpp, and driver_seq.cpp also exceed 800
// lines.
#include <algorithm>
#include <cstdint>
#include <functional>

#include "audio/apu.h"

namespace evermore::audio {

// MUL YA and DIV YA,X as in hardware (DIV with the 9-step method, even on overflow).
inline void mul_ya(std::uint8_t& a, std::uint8_t& y) {
    const std::uint16_t r = static_cast<std::uint16_t>(a * y);
    a = static_cast<std::uint8_t>(r);
    y = static_cast<std::uint8_t>(r >> 8);
}

inline void div_ya(std::uint8_t& a, std::uint8_t& y, std::uint8_t xv) {
    std::uint32_t yva = static_cast<std::uint32_t>(y << 8 | a);
    const std::uint32_t xs = static_cast<std::uint32_t>(xv) << 9;
    for (int i = 0; i < 9; ++i) {
        yva <<= 1;
        yva |= (yva & 0x20000) ? 1 : 0;
        yva &= 0x1FFFF;
        if (yva >= xs) yva ^= 1;
        if (yva & 1) yva -= xs;
        yva &= 0x1FFFF;
    }
    y = static_cast<std::uint8_t>(yva >> 9);
    a = static_cast<std::uint8_t>(yva);
}

class Driver {
public:
    explicit Driver(Apu& apu) : apu_(apu) {}

    // Driver entry point ($0700) with the sound RAM as it is laid out after loading: timers, variables,
    // echo buffers and DSP are initialized as in the original, after which the driver sits in the main loop.
    void enter();

    // One pass through the main loop ($071E): fetch commands, 2-kHz volume ramp, sequencer tick (Timer 1,
    // Tempo), DSP tick (Timer 0, 50 Hz). Takes a few to several thousand cycles depending on the workload.
    void step();

    // Adopt the state of another driver (snapshot): SPC700 registers and loader; the variables reside
    // in the sound RAM (Apu::load_state).
    void load_state(const Driver& from) {
        A = from.A;
        X = from.X;
        Y = from.Y;
        unsupported_ = from.unsupported_;
        loader_ = from.loader_;
        effect_voices_ = from.effect_voices_;
    }

    // Runs until at least n stereo samples have been generated.
    void run_samples(std::size_t n);

    // The driver has jumped to the loader via command $0E ($0000) and is waiting for the load. step() lets
    // only the APU keep running (the loader writes neither DSP nor timers), until enter() restarts the driver.
    bool in_loader() const { return loader_; }

    // The player's volumes in percent, 0 to 100 (values outside are clamped): song voices read $61 times the one,
    // effects $62 times the other. A change is heard from the next DSP tick (50 Hz) on, also while a song plays. At 100
    // the port reads the original's values. Below that the volume ramp of a voice takes other cycles than the
    // original's, so never compare such a run with the oracle. Not part of a snapshot.
    void set_music_volume(int percent) { music_percent_ = std::clamp(percent, 0, 100); }
    void set_effects_volume(int percent) { effects_percent_ = std::clamp(percent, 0, 100); }
    // Music volume 0 or 100 (-showcase-nomusic).
    void mute_music(bool muted) { set_music_volume(muted ? 0 : 100); }

    // First original address of a not-yet-reimplemented path (0 = none).
    std::uint16_t unsupported_pc() const { return unsupported_; }

    // For comparison with the original: called at each marked original address with the cycle counter.
    std::function<void(std::uint16_t, std::uint64_t)> on_mark;

private:
    Apu& apu_;
    // SPC700 registers (accumulator, index X, index Y). Deliberately using the original names so that every routine
    // remains readable line by line alongside the disassembly (comments reference the instructions).
    std::uint8_t A = 0, X = 0, Y = 0;
    std::uint16_t unsupported_ = 0;
    int music_percent_ = 100;
    int effects_percent_ = 100;
    std::uint8_t effect_voices_ = 0;  // one bit per voice: it played an effect last
    bool loader_ = true;              // Before the first call, no driver code runs (IPL loader of the sound chip).

    // t(n): let n SPC700 cycles elapse (DSP and timers keep running). The numbers after the steps are the
    // cycle counts of the original instructions in program order, e.g. t(5 + 4) for MOV A,!abs; MOV dp,A.
    // m(a): byte a in the sound RAM (driver variables, names in audio/driver_ram.h).
    void t(int n) { apu_.ticks(n); }
    std::uint8_t& m(std::uint16_t a) { return apu_.ram[a]; }
    // Read over the SPC700 bus, where the pointer can point anywhere: when the IPL ROM is mapped, addresses
    // $FFC0-$FFFF return its bytes (header before sample 0, when its entry is 0), and $F0-$FF return the registers
    // (before song 0, the table pointer in $00/$01, overwritten by the echo, points to the zero page).
    std::uint8_t rd(std::uint16_t a) { return apu_.read(a); }
    std::uint8_t ior(int at, int len, std::uint16_t a) {
        t(at);
        const std::uint8_t v = apu_.io_read(a);
        t(len - at);
        return v;
    }
    void iow(int at, int len, std::uint16_t a, std::uint8_t v) {
        t(at);
        apu_.io_write(a, v);
        t(len - at);
    }
    // MOV A,[dp]+Y (6 cycles) with the bus accesses on their respective cycles: pointer on cycles 3 and 4, data on
    // cycle 6. Only needed where the DSP can overwrite the pointer during the instruction (echo when ESA = 0).
    std::uint8_t load_ind_y(std::uint8_t dp) {
        t(3);
        const std::uint8_t lo = m(dp);
        t(1);
        const std::uint8_t hi = m(static_cast<std::uint8_t>(dp + 1));
        t(2);
        return rd(static_cast<std::uint16_t>((hi << 8 | lo) + Y));
    }
    // Branch: costs nt cycles if not taken, tk otherwise.
    bool br(bool cond, int nt = 2, int tk = 4) {
        t(cond ? tk : nt);
        return cond;
    }
    void mark(std::uint16_t pc) {
        if (on_mark) on_mark(pc, apu_.cycle);
    }
    void unsupported(std::uint16_t pc) {
        if (!unsupported_) unsupported_ = pc;
    }
    std::uint16_t w16(std::uint16_t a) {
        return static_cast<std::uint16_t>(m(a) | (m(static_cast<std::uint16_t>(a + 1)) << 8));
    }
    void s16(std::uint16_t a, std::uint16_t v) {
        m(a) = static_cast<std::uint8_t>(v);
        m(static_cast<std::uint16_t>(a + 1)) = static_cast<std::uint8_t>(v >> 8);
    }
    std::uint16_t ya() const { return static_cast<std::uint16_t>(Y << 8 | A); }
    void set_ya(std::uint16_t v) {
        A = static_cast<std::uint8_t>(v);
        Y = static_cast<std::uint8_t>(v >> 8);
    }

    void entry();      // Skeleton of enter()
    void main_loop();  // Skeleton of step()

    // Routines, named after their original address
    void poll();                                               // $0BF3 Kommando-Port abfragen
    void cmd_dispatch();                                       // $0C38 Command by number
    void cmd_enqueue();                                        // $0C40 Enqueue command
    void cmd_enqueue_tail();                                   // $0C4B
    void cmd_02();                                             // $0C79
    void cmd_upload();                                         // $078C Kommando 0E
    void cmd_fade(std::uint16_t target);                       // $0CF5, $0DA4, $0DA9
    bool cmd_store(std::uint16_t target);                      // Commands that only store parameters
    void queue_run();                                          // $0B63 Warteschlange abarbeiten
    void queued(std::uint8_t cmd);                             // $0BA4 Sprungtabelle $1DFC
    std::uint8_t ramp();                                       // $074A Volume ramp (Timer 2)
    void dsp_tick();                                           // $0830 DSP-Tick (Timer 0)
    void volume_target();                                      // $08EC
    void dsp_voice_sample_switch();                            // $084A
    void dsp_voice_pitch();                                    // $0962
    std::uint8_t player_volume(std::uint8_t volume);           // $61 or $62 with the factor
    void dsp_voice_envelope();                                 // $09D0
    void dsp_voice_hold();                                     // $0ACB
    bool hold_expired();                                       // $0ADF
    void fade_step();                                          // $0B09
    bool fade_limit();                                         // $0B18
    void init();                                               // $109F
    void ramp_reset();                                         // $10ED
    void ramp_settle();                                        // $10F7
    void echo_clear();                                         // $1112
    void dsp_table(std::uint16_t table);                       // $113A
    void voice_keyoff_music();                                 // $0D50
    void voice_keyoff_all(std::uint8_t y);                     // $0D52
    void song_start();                                         // $0D1B
    void song_tracks();                                        // $1C91
    void track_init();                                         // $1CC5
    void track_slot_find(std::uint8_t a, std::uint8_t y);      // $1D7D
    void sfx_start(std::uint8_t a);                            // $0DAE
    void sfx_voice(std::uint16_t p);                           // $0DDA
    std::uint8_t voice_alloc_entry();                          // $0E89
    std::uint8_t voice_alloc();                                // $0E92
    bool voice_alloc_check();                                  // $0EB1
    void voice_alloc_next();                                   // $0ED0
    std::uint8_t voice_take();                                 // $0EF6
    std::uint8_t voice_none();                                 // $0EEF
    void voice_setup(std::uint8_t a);                          // $0F04
    void voice_setup_echo(bool carry);                         // $0F6E
    void voice_setup_envelopes();                              // $0FC1
    void voice_setup_sound();                                  // $0FFF
    void table_ptr(std::uint8_t a, std::uint8_t y);            // $1063
    void lfo_setup();                                          // $11AC
    void env_step();                                           // $127C
    void env_hold();                                           // $12CC
    void env_advance();                                        // $12B3
    void env_release();                                        // $12E4
    void env_loop();                                           // $1348
    void env_tail();                                           // $134E
    void env_finish();                                         // $13FF
    void div16(std::uint8_t x);                                // $140A
    void voice_sample(std::uint8_t x);                         // $143A
    void pitch_calc();                                         // $14BC
    void seq_tick();                                           // $16F0 Sequenzer (Timer 1)
    bool seq_next();                                           // $1713
    void seq_priority();                                       // $176A
    void seq_release(std::uint8_t x);                          // $17B0
    void seq_reduce(std::uint8_t a, std::uint8_t y);           // $171B
    std::uint8_t seq_idx5(std::uint8_t a);                     // $17D3
    bool seq_command(std::uint16_t target);                    // Sequencer commands without wait time
    void seq_track(std::uint8_t x);                            // $1856 and following: Track events
    bool seq_loop_check();                                     // $1858
    bool seq_instrument();                                     // $1AC6
    bool seq_loop_start();                                     // $1B01
    std::uint8_t seq_byte();                                   // $1A27
    std::uint8_t seq_byte_x();                                 // $1A2C
    void seq_note(std::uint8_t dur);                           // $18CB
    void seq_note_on(std::uint8_t a);                          // $18E9
    void seq_sound();                                          // $18EE
    bool seq_keep_voice();                                     // $18FF
    void seq_note_voice();                                     // $195B
    void seq_voice_pitch(std::uint8_t pitch_hi);               // $19BA, $1DB4
    void seq_sound_end();                                      // $1A22
    bool seq_slide_start();                                    // $1762
    bool seq_slide_wait();                                     // $173B
    bool seq_slide();                                          // $17E8
    void seq_slide_by(std::uint8_t step);                      // $1808
    void seq_slide_hold(std::uint8_t ticks);                   // $1825
    std::uint16_t seq_mul_ya(std::uint8_t a, std::uint8_t y);  // $1A7F
};

}  // namespace evermore::audio
