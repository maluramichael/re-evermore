#pragma once
// Referenz-APU nur für die Tests: SPC700 aus LakeSnes (third_party/lakesnes, MIT) führt den echten Soundtreiber
// des Spiels aus einem Mesen2-Abzug weiter aus, dazu der S-DSP der Engine (third_party/snes_dsp), Timer und Ports
// mit dem Zeitverhalten von Mesen2 aus der Engine (audio::Apu).
// Nie in evermore.exe: der Soundtreiber des Spiels läuft zur Laufzeit nicht (docs/plan.md).
//
// Abzüge erzeugt tools/mesen/apu_dump.lua in secret-of-evermore-re: <präfix>aram.bin, dsp.bin, state.txt
// (alle spc.*-Schlüssel aus emu.getState()) und ports.txt (Schreibzugriffe der SNES-CPU auf $2140-$2143).
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "re/optional.h"

#include "audio/apu.h"

struct Spc;

namespace evermore {
namespace test {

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
re::optional<PortWrite> parse_port_line(const std::string& line);
std::vector<PortWrite> load_port_log(const std::string& path);

// Zustand eines Abzugs (Ton-RAM, DSP-Register und -Innenzustand, Timer, Ports) in eine APU übernehmen. Die
// Hüllkurvenphase der Stimmen fehlt in Mesens Ausgabe: Stimmen mit Hüllkurve 0 und ohne KON-Vorlauf gelten als
// ausgeklungen (Release). false, wenn der Abzug unvollständig ist oder eine Stimme klingt (Phase nicht sicher).
bool load_apu_state(const ApuDump& d, audio::Apu& apu);

// Schreibzugriffe der SNES-CPU aus einem Protokoll in die APU einplanen (ab ihrem Takt, audio::port_visible_at).
void post_port_log(audio::Apu& apu, const std::vector<PortWrite>& writes);

// Unterschiede zwischen einer APU und einem Abzug (leer = gleich): Takt, Ton-RAM, DSP-Register und -Innenzustand,
// Timer.
std::vector<std::string> diff_apu(const audio::Apu& apu, const ApuDump& d);

// SPC700 aus LakeSnes am Bus der Engine-APU (audio::Apu: DSP, Timer, Ports, IPL-ROM): führt den echten Treiber aus.
class ApuOracle {
public:
    ApuOracle();
    ApuOracle(const ApuOracle&) = delete;
    ApuOracle& operator=(const ApuOracle&) = delete;

    // Abzug übernehmen (load_apu_state) samt SPC700-Registern.
    bool load(const ApuDump& d);

    // Schreibzugriffe der SNES-CPU, die ab dem Abzug ankommen (Zeitpunkte wie in Mesen2, audio::port_visible_at).
    void set_port_log(const std::vector<PortWrite>& writes);

    // Läuft befehlsweise, bis der Taktzähler (Mesen-Einheit, 2 je SPC700-Takt) mindestens cycle erreicht.
    void run_until(std::uint64_t cycle);
    // Läuft befehlsweise, bis n Ausgabe-Samples entstanden sind.
    void run_samples(std::size_t n);

    std::uint16_t pc() const;
    // diff_apu plus SPC700-Register.
    std::vector<std::string> diff(const ApuDump& d) const;

    audio::Apu apu;
    struct SpcFree {
        void operator()(Spc* s) const;  // spc_free
    };
    std::unique_ptr<Spc, SpcFree> spc;
    std::function<void(std::uint16_t)> on_exec;  // vor jedem Befehl mit dem PC (optional)
    // Jeder Buszugriff: Art ('R', 'W', 'I' für Leertakt), Adresse (bei 'I' 0), für die Zeitanalyse des Treibers.
    std::function<void(char, std::uint16_t)> on_access;
};

}  // namespace test
}  // namespace evermore
