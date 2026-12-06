#include "audio_compare.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "audio/apu.h"
#include "audio/driver.h"
#include "check.h"
#include "rom/rom_check.h"

namespace evermore::test {
namespace {

struct DspWrite {
    std::uint64_t cycle;
    std::uint8_t reg, value;
    bool operator==(const DspWrite&) const = default;
};
using Mark = std::pair<std::uint16_t, std::uint64_t>;  // Originaladresse, Takt

struct Run {
    std::vector<Mark> marks;
    std::vector<DspWrite> writes;
    std::vector<std::int16_t> samples;
    std::uint64_t end = 0;
};

// Beide Läufe enden nicht auf demselben Takt (der Nachbau läuft ganze Schleifendurchgänge): nur bis zum früheren
// Ende vergleichen.
void cut(Run& r, std::uint64_t end) {
    while (!r.marks.empty() && r.marks.back().second >= end) r.marks.pop_back();
    while (!r.writes.empty() && r.writes.back().cycle >= end) r.writes.pop_back();
}

std::string mark_text(const std::vector<Mark>& v, size_t k) {
    return k < v.size() ? "$" + hex(v[k].first, 4) + " @" + std::to_string(v[k].second) : "-";
}

std::string write_text(const std::vector<DspWrite>& v, size_t k) {
    return k < v.size() ? "$" + hex(v[k].reg, 2) + "=" + hex(v[k].value, 2) + " @" + std::to_string(v[k].cycle) : "-";
}

// Erster Unterschied zweier Folgen mit Umgebung (before Einträge davor), leer bei Gleichheit.
template <typename T, typename Text>
std::string first_difference(const std::vector<T>& ours, const std::vector<T>& theirs, size_t before, Text text) {
    const size_t n = std::min(ours.size(), theirs.size());
    size_t i = 0;
    while (i < n && ours[i] == theirs[i]) ++i;
    if (i == n && ours.size() == theirs.size()) return {};
    std::string out = " erster Unterschied bei Nr. " + std::to_string(i);
    for (size_t k = i >= before ? i - before : 0; k < i + 3 && k < std::max(ours.size(), theirs.size()); ++k)
        out += "\n       Nachbau " + text(ours, k) + "   Original " + text(theirs, k);
    return out;
}

Run run_port(const std::string& label, const ApuDump& start, const std::vector<PortWrite>& writes, std::size_t n,
             const CompareOptions& opt, std::vector<bool>& marked, bool& supported) {
    Run r;
    audio::Apu apu;
    load_apu_state(start, apu);
    if (opt.aram) std::copy_n(opt.aram, 0x10000, apu.ram);
    post_port_log(apu, writes);
    apu.on_dsp_write = [&](std::uint64_t c, std::uint8_t reg, std::uint8_t v) { r.writes.push_back({c, reg, v}); };
    audio::Driver drv(apu);
    drv.on_mark = [&](std::uint16_t pc, std::uint64_t c) {
        r.marks.emplace_back(pc, c);
        marked[pc] = true;
    };
    drv.enter();
    drv.run_samples(n);
    supported = drv.unsupported_pc() == 0;
    check(supported, label + ": kein nicht nachgebauter Pfad (erster: $" + hex(drv.unsupported_pc(), 4) + ")");
    r.samples = std::move(apu.samples);
    r.end = apu.cycle;
    return r;
}

Run run_original(const ApuDump& start, const std::vector<PortWrite>& writes, std::size_t n, const CompareOptions& opt,
                 const std::vector<bool>& marked, bool& silent) {
    Run r;
    ApuOracle o;
    silent = o.load(start);
    o.set_port_log(writes);
    o.apu.on_dsp_write = [&](std::uint64_t c, std::uint8_t reg, std::uint8_t v) { r.writes.push_back({c, reg, v}); };
    o.on_exec = [&](std::uint16_t pc) {
        if (marked[pc]) r.marks.emplace_back(pc, o.apu.cycle);
        if (opt.coverage) ++(*opt.coverage)[pc];
    };
    char dbg[64] = {};  // EVERMORE_AUDIO_DEBUG=<takt>: Buszugriffe des Originals ab diesem Takt (400 halbe Takte)
    if (GetEnvironmentVariableA("EVERMORE_AUDIO_DEBUG", dbg, sizeof(dbg)) > 0) {
        const unsigned long long from = std::strtoull(dbg, nullptr, 10);
        o.on_access = [&o, from](char k, std::uint16_t a) {
            if (o.apu.cycle >= from && o.apu.cycle < from + 400)
                std::printf("DBG %llu pc=%04X %c %04X\n", static_cast<unsigned long long>(o.apu.cycle), o.pc(), k, a);
        };
    }
    o.run_samples(n);
    r.samples = std::move(o.apu.samples);
    r.end = o.apu.cycle;
    return r;
}

}  // namespace

std::string apu_dir(const std::string& rom_dir) {
    return rom_dir + "/../apu/";
}

bool have_file(const std::string& path) {
    const DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::string hex(unsigned value, int width) {
    char b[16];
    std::snprintf(b, sizeof(b), "%0*X", width, value);
    return b;
}

std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    const std::string p = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(p.begin(), p.end()), rom);
    return rom;
}

bool compare_driver(const std::string& label, const ApuDump& start, const std::vector<PortWrite>& writes, std::size_t n,
                    const CompareOptions& opt) {
    std::vector<bool> marked(0x10000, false);
    bool supported = false, silent = false;
    Run ours = run_port(label, start, writes, n, opt, marked, supported);
    Run theirs = run_original(start, writes, n, opt, marked, silent);
    if (opt.reference) *opt.reference = theirs.samples;
    const std::uint64_t end = std::min(ours.end, theirs.end);
    cut(ours, end);
    cut(theirs, end);
    const std::string marks = first_difference(ours.marks, theirs.marks, 12, mark_text);
    check(marks.empty(), label + ": Ablaufpunkte gleich (" + std::to_string(ours.marks.size()) + ")" + marks);
    const std::string dsp = first_difference(ours.writes, theirs.writes, 2, write_text);
    check(dsp.empty(), label + ": DSP-Schreibzugriffe gleich (" + std::to_string(ours.writes.size()) + ")" + dsp);
    const size_t len = std::min(ours.samples.size(), theirs.samples.size());
    const size_t first =
        static_cast<size_t>(std::mismatch(ours.samples.begin(), ours.samples.begin() + static_cast<std::ptrdiff_t>(len),
                                          theirs.samples.begin())
                                .first -
                            ours.samples.begin());
    const bool pcm = len >= n * 2 && first == len;
    check(pcm, label + ": PCM bit-gleich über " + std::to_string(len / 2) + " Samples (" +
                   std::to_string(len / 2 / 32040) + " s)" +
                   (first < len ? ", erster Unterschied bei Sample " + std::to_string(first / 2) : "") +
                   (silent ? "" : ", Abzug mit klingender Stimme (Hüllkurvenphase angenommen)"));
    return supported && marks.empty() && dsp.empty() && pcm;
}

}  // namespace evermore::test
