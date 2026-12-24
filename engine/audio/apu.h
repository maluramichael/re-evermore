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

namespace evermore {
namespace audio {

// SPC-Halbtakte je Master-Takt der SNES (Mesen2 spc.clockRatio, PAL: 32040 Hz * 64 / 21281370 Hz * 2).
constexpr double kClockRatio = 0.096354698969098;

// Ab welchem Taktzählerstand ein Schreibzugriff der SNES-CPU auf einen Port für die SPC sichtbar ist. target ist der
// Master-Takt des Zugriffs mal kClockRatio. Wie Mesen2 Spc::Run: die SPC holt vor dem Zugriff bis (int64)target - 1
// auf (spc_pos, Taktzählerstand, auf dem sie danach steht; Anfangswert der aktuelle Takt); liegt der Wert noch im
// selben Halbtakt (target - spc_pos <= 1), gilt er ab dem nächsten Buszugriff, sonst einen Takt später.
std::uint64_t port_visible_at(std::uint64_t& spc_pos, double target);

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
    // dsp zeigt auf das eigene ram: nicht kopierbar.
    Apu(const Apu&) = delete;
    Apu& operator=(const Apu&) = delete;

    // Den Stand eines anderen Tonchips übernehmen (Schnappschuss): alles außer den erzeugten Samples und on_dsp_write.
    void load_state(const Apu& from);

    // Ein SPC700-Takt: Port-Übernahme, DSP-Schritt, Timer.
    void tick();
    void ticks(int n) {
        for (int i = 0; i < n; ++i) tick();
    }

    // Zugriffe auf $F0-$FF mit derselben Wirkung wie ein Lese- bzw. Schreibbefehl des SPC700.
    std::uint8_t io_read(std::uint16_t a);
    void io_write(std::uint16_t a, std::uint8_t v);

    // Buszugriffe des SPC700: IPL-ROM ($FFC0-$FFFF, solange eingeblendet), Register $F0-$FF, sonst Ton-RAM.
    std::uint8_t read(std::uint16_t a) { return a >= 0xFFC0 && rom_enabled ? ipl_rom(a) : io_read(a); }
    void write(std::uint16_t a, std::uint8_t v) { io_write(a, v); }
    // Byte des IPL-ROMs (Lader der Hardware, 64 Byte ab $FFC0).
    static std::uint8_t ipl_rom(std::uint16_t a);

    // Schreibzugriff der SNES-CPU auf Port p, für die SPC sichtbar ab dem Buszugriff nach Taktzähler at. Mehrere
    // Zugriffe auf denselben Port bis zum selben Takt: der letzte gilt, wie an der Hardware (der Port hält nur einen
    // Wert). Kommandos gehen deshalb über Sound, das sie erst nach der Annahme des vorigen abschickt.
    void post_cpu_write(std::uint64_t at, int port, std::uint8_t value);
    void clear_cpu_writes() { pending_.clear(); }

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

}  // namespace audio
}  // namespace evermore
