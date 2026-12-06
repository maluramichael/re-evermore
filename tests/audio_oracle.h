#pragma once
// Referenz-APU nur für die Tests: SPC700 aus LakeSnes (third_party/lakesnes, MIT) führt den echten Soundtreiber
// des Spiels aus einem Mesen2-Abzug weiter aus, dazu der S-DSP der Engine (third_party/snes_dsp), Timer und Ports
// mit dem Zeitverhalten von Mesen2 (ein DSP-Schritt und ein Timer-Takt je SPC700-Takt, vor dem Buszugriff).
// Nie in evermore.exe: der Soundtreiber des Spiels läuft zur Laufzeit nicht (docs/plan.md).
//
// Abzüge erzeugt tools/mesen/apu_dump.lua in secret-of-evermore-re: <präfix>aram.bin, dsp.bin, state.txt
// (alle spc.*-Schlüssel aus emu.getState()) und ports.txt (Schreibzugriffe der SNES-CPU auf $2140-$2143).
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "snes_dsp.h"

struct Spc;

namespace evermore::test {

struct ApuDump {
    std::vector<std::uint8_t> aram;  // 64 KiB
    std::vector<std::uint8_t> dsp;   // 128 Register
    std::map<std::string, std::string> state;
    bool ok = false;

    long long num(const std::string& key, long long fallback = -1) const;
};

ApuDump load_apu_dump(const std::string& prefix);

struct PortWrite {
    double target = 0;  // Master-Takt * Takt-Verhältnis von Mesen (SPC-Takte mal 2)
    int port = 0;
    std::uint8_t value = 0;
};
// Eine Zeile des Port-Protokolls ("... port=P value=V mc=M target=T spccycle=S"), sonst nichts.
std::optional<PortWrite> parse_port_line(const std::string& line);
std::vector<PortWrite> load_port_log(const std::string& path);

// Timer wie in Mesen2 SpcTimer (rate 128 für Timer 0 und 1, 16 für Timer 2, Schrittweite 2 je SPC700-Takt).
struct OracleTimer {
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

class ApuOracle {
public:
    ApuOracle();
    ~ApuOracle();
    ApuOracle(const ApuOracle&) = delete;
    ApuOracle& operator=(const ApuOracle&) = delete;

    // Übernimmt ARAM, DSP-Register und den ganzen inneren Zustand aus dem Abzug. Die Hüllkurvenphase der Stimmen
    // fehlt in Mesens Ausgabe: Stimmen mit Hüllkurve 0 und ohne KON-Vorlauf gelten als ausgeklungen (Release).
    // Gibt false zurück, wenn eine Stimme klingt (dann ist die Phase nicht sicher bekannt).
    bool load(const ApuDump& d);

    // Schreibzugriffe der SNES-CPU, die ab dem Abzug ankommen (Zeitpunkte wie in Mesen2 Spc::CpuWriteRegister).
    void set_port_log(std::vector<PortWrite> writes);

    // Läuft befehlsweise, bis der Taktzähler (Mesen-Einheit, 2 je SPC700-Takt) mindestens cycle erreicht.
    void run_until(std::uint64_t cycle);
    // Läuft befehlsweise, bis n Ausgabe-Samples entstanden sind.
    void run_samples(std::size_t n);

    std::uint64_t cycle = 0;
    std::uint8_t ram[0x10000] = {};
    snes_dsp::Dsp dsp;
    OracleTimer timer[3];
    std::uint8_t cpu_regs[4] = {};
    std::uint8_t out_regs[4] = {};
    std::uint8_t ram_regs[2] = {};
    std::uint8_t dsp_addr = 0;
    bool rom_enabled = true;
    bool write_enabled = true;
    std::uint8_t ipl[64] = {};
    Spc* spc = nullptr;

    std::vector<std::int16_t> samples;  // L, R abwechselnd
    // Jeder Schreibzugriff auf ein DSP-Register: (Taktzähler, Register, Wert).
    std::function<void(std::uint64_t, std::uint8_t, std::uint8_t)> on_dsp_write;
    std::function<void(std::uint16_t)> on_exec;  // vor jedem Befehl mit dem PC (optional)
    // Jeder Buszugriff: Art ('R', 'W', 'I' für Leertakt), Adresse (bei 'I' 0) - für die Zeitanalyse des Treibers.
    std::function<void(char, std::uint16_t)> on_access;

    std::uint16_t pc() const;

    // Unterschiede zu einem späteren Abzug (leere Liste = gleich). Vergleicht ARAM, DSP-Register, DSP-Innenzustand,
    // SPC700-Register und Timer.
    std::vector<std::string> diff(const ApuDump& d) const;

    // intern, für die Busrückrufe
    void tick();
    std::uint8_t bus_read(std::uint16_t a);
    void bus_write(std::uint16_t a, std::uint8_t v);

    struct Pending {
        std::uint64_t apply_at;  // sichtbar für Buszugriffe nach diesem Taktzählerstand
        int port;
        std::uint8_t value;
    };
    const std::vector<Pending>& schedule() const { return pending_; }

private:
    std::vector<Pending> pending_;
    std::size_t next_pending_ = 0;
};

}  // namespace evermore::test
