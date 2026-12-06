#pragma once
// S-DSP (SNES-Tonchip), taktgenau: ein Schritt je SPC700-Takt, 32 Schritte je Ausgabe-Sample (32 kHz).
//
// Herkunft: Ablauf und Rechenwege nach ares, ares/sfc/dsp (ISC-Lizenz, Copyright ares team, Near et al;
// github.com/ares-emulator/ares, Stand 99a40a4), das seinerseits dem Ablaufplan aus anomies S-DSP-Dokument folgt.
// Neu geschrieben ohne nall-Typen, als Schrittmaschine (switch über den Schritt 0..31) statt Koroutine, mit
// expliziten Breiten. Gauß-Tabelle aus LakeSnes, snes/dsp.c (MIT, Copyright angelo_wf), Werte der Hardware.
// Lizenztexte: LICENSE in diesem Ordner, Übersicht: THIRD_PARTY.md.
//
// Der Zustand ist so gegliedert wie der, den Mesen2 über emu.getState() ausgibt (spc.dsp.*), damit ein Abzug
// aus dem Emulator verlustfrei übernommen werden kann (import in engine/audio und im Testorakel).
#include <cstdint>

namespace snes_dsp {

enum class EnvMode : std::uint8_t { release = 0, attack = 1, decay = 2, sustain = 3 };

struct Voice {
    std::int16_t buffer[12] = {};  // dekodierte BRR-Samples (Ringpuffer)
    std::uint8_t buffer_pos = 0;   // 0, 4 oder 8: hier landen die nächsten vier Samples
    std::int32_t interp_pos = 0;   // Position zwischen den Samples, 0x1000 = 1.0
    std::uint16_t brr_address = 0; // aktueller BRR-Block
    std::uint16_t brr_offset = 1;  // Byte im Block, 1..8
    std::uint8_t key_on_delay = 0; // KON-Vorlauf 5..0
    EnvMode env_mode = EnvMode::release;
    std::int32_t env = 0;          // Hüllkurve 0..0x7FF
    std::int32_t prev_env = 0;     // Hüllkurve vor dem Begrenzen (für GAIN "bent increase")
    std::uint8_t env_out = 0;      // env >> 4 für ENVX
};

struct State {
    std::uint8_t regs[128] = {};
    Voice voice[8];
    std::int32_t noise_lfsr = 0x4000;
    std::uint16_t counter = 0;
    std::uint8_t step = 0;  // nächster auszuführender Schritt 0..31
    std::uint8_t out_reg_buffer = 0;
    std::uint8_t env_reg_buffer = 0;
    std::uint8_t voice_end_buffer = 0;
    std::int32_t voice_output = 0;
    std::int32_t out_samples[2] = {};
    // Zwischenspeicher (Latches) der Schrittfolge
    std::int32_t pitch = 0;
    std::uint16_t sample_address = 0;
    std::uint16_t brr_next_address = 0;
    std::uint8_t dir = 0;
    std::uint8_t noise_on = 0;
    std::uint8_t pmon = 0;
    std::uint8_t key_on = 0;
    std::uint8_t new_key_on = 0;
    std::uint8_t key_off = 0;
    std::uint8_t every_other_sample = 1;
    std::uint8_t source = 0;
    std::uint8_t brr_header = 0;
    std::uint8_t brr_data = 0;
    std::uint8_t looped = 0;
    std::uint8_t adsr1 = 0;
    // Echo
    std::int32_t echo_in[2] = {};
    std::int32_t echo_out[2] = {};
    std::int16_t echo_history[8][2] = {};
    std::uint16_t echo_pointer = 0;
    std::uint16_t echo_length = 0;
    std::uint16_t echo_offset = 0;
    std::uint8_t echo_history_pos = 0;
    std::uint8_t esa = 0;
    std::uint8_t echo_on = 0;
    bool echo_enabled = false;
};

class Dsp {
public:
    // ram: die 64 KiB Ton-RAM, gehört dem Aufrufer (der DSP liest BRR-Daten und schreibt den Echopuffer).
    explicit Dsp(std::uint8_t* ram) : ram_(ram) {}

    // Zustand nach dem Einschalten (Register bleiben, wie sie sind).
    void reset();

    // Ein Schritt (ein SPC700-Takt). Nach Schritt 27 liegt ein neues Stereo-Sample vor (sample_ready()).
    void step();

    std::uint8_t read(std::uint8_t address) const { return s.regs[address & 0x7F]; }
    void write(std::uint8_t address, std::uint8_t value);

    bool sample_ready() const { return sample_ready_; }
    std::int16_t sample_left() const { return out_l_; }
    std::int16_t sample_right() const { return out_r_; }
    void clear_sample() { sample_ready_ = false; }

    State s;

private:
    std::uint8_t* ram_;
    bool sample_ready_ = false;
    std::int16_t out_l_ = 0;
    std::int16_t out_r_ = 0;

    std::uint8_t ram(std::uint32_t a) const { return ram_[a & 0xFFFF]; }
    bool counter_poll(std::uint32_t rate) const;
    std::int32_t fir(int index, int ch) const;
    void voice_output(int v, int ch);
    void envelope_run(int v);
    void brr_decode(int v);

    void v1(int v);
    void v2(int v);
    void v3a(int v);
    void v3b(int v);
    void v3c(int v);
    void v3(int v) { v3a(v); v3b(v); v3c(v); }
    void v4(int v);
    void v5(int v);
    void v6(int v);
    void v7(int v);
    void v8(int v);
    void v9(int v);
    void echo22();
    void echo23();
    void echo24();
    void echo25();
    void echo26();
    void echo27();
    void echo28();
    void echo29();
    void echo30();
};

}  // namespace snes_dsp
