#pragma once
// Ton-Hardware ohne Prozessor: 64 KiB Ton-RAM, S-DSP (third_party/snes_dsp), die drei Timer und die vier Ports zur
// SNES-CPU, getaktet in SPC700-Takten. Der Soundtreiber selbst läuft nicht als Code, sondern als Nachbau
// (audio/driver), der diese Hardware Takt für Takt so bedient wie der Originaltreiber.
//
// Zeitverhalten wie Mesen2 (dort gegen die Hardware abgestimmt): je SPC700-Takt erst ein DSP-Schritt und ein
// Timer-Takt, dann der Buszugriff. Der Taktzähler zählt wie Mesen in halben Takten (2 je SPC700-Takt), damit
// Abzüge aus dem Emulator ohne Umrechnung passen.
#include <cstdint>
#include <functional>
#include <vector>

#include "snes_dsp.h"

namespace evermore::audio {

// Timer 0 und 1 zählen mit 8 kHz (Rate 128 in halben Takten), Timer 2 mit 64 kHz (Rate 16).
struct ApuTimer {
    std::uint8_t rate = 128;
    bool enabled = false;
    bool timers_enabled = true;
    std::uint8_t output = 0x0F;
    std::uint8_t stage0 = 0, stage1 = 0, prev_stage1 = 0, stage2 = 0, target = 0;

    void clock();
    void run(std::uint8_t step);
    void set_enabled(bool on);
    std::uint8_t read_output();
};

class Apu {
public:
    Apu();

    // Ein SPC700-Takt: Port-Übernahme, DSP-Schritt, Timer.
    void tick();
    void ticks(int n) {
        for (int i = 0; i < n; ++i) tick();
    }

    // Zugriffe auf $F0-$FF mit derselben Wirkung wie ein Lese- bzw. Schreibbefehl des SPC700.
    std::uint8_t io_read(std::uint16_t a);
    void io_write(std::uint16_t a, std::uint8_t v);

    // Schreibzugriff der SNES-CPU auf Port p, für die SPC sichtbar ab dem Buszugriff nach Taktzähler at.
    void post_cpu_write(std::uint64_t at, int port, std::uint8_t value);

    std::uint64_t cycle = 0;  // halbe SPC700-Takte (Mesen-Einheit)
    std::uint8_t ram[0x10000] = {};
    snes_dsp::Dsp dsp;
    ApuTimer timer[3];
    std::uint8_t cpu_regs[4] = {};  // SNES -> SPC ($2140-$2143 bzw. $F4-$F7 lesend)
    std::uint8_t out_regs[4] = {};  // SPC -> SNES
    std::uint8_t ram_regs[2] = {};
    std::uint8_t dsp_addr = 0;
    bool rom_enabled = true;
    bool write_enabled = true;

    std::vector<std::int16_t> samples;  // L, R abwechselnd, 32 kHz
    // Jeder Schreibzugriff auf ein DSP-Register: (Taktzähler, Register, Wert). Für den Vergleich mit dem Original.
    std::function<void(std::uint64_t, std::uint8_t, std::uint8_t)> on_dsp_write;

private:
    struct Pending {
        std::uint64_t at;
        int port;
        std::uint8_t value;
    };
    std::vector<Pending> pending_;
};

}  // namespace evermore::audio
