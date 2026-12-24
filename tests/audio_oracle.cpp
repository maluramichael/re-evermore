// Referenz-APU für die Tests, siehe audio_oracle.h.
#include "audio_oracle.h"

#include "audio/apu.h"
#include "support.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

extern "C" {
#include "re/optional.h"
#include "spc.h"
}

namespace evermore {
namespace test {
namespace {

std::uint8_t oracle_read(void* mem, std::uint16_t adr) {
    auto* o = static_cast<ApuOracle*>(mem);
    o->apu.tick();
    if (o->on_access) o->on_access('R', adr);
    return o->apu.read(adr);
}

void oracle_write(void* mem, std::uint16_t adr, std::uint8_t val) {
    auto* o = static_cast<ApuOracle*>(mem);
    o->apu.tick();
    if (o->on_access) o->on_access('W', adr);
    o->apu.write(adr, val);
}

void oracle_idle(void* mem, bool) {
    auto* o = static_cast<ApuOracle*>(mem);
    o->apu.tick();
    if (o->on_access) o->on_access('I', 0);
}

}  // namespace

long long ApuDump::num(const std::string& key, long long fallback) const {
    auto it = state.find(key);
    if (it == state.end()) return fallback;
    if (it->second == "true") return 1;
    if (it->second == "false") return 0;
    return std::strtoll(it->second.c_str(), nullptr, 10);
}

ApuDump load_apu_dump(const std::string& prefix) {
    ApuDump d;
    read_file(prefix + "aram.bin", d.aram);  // fehlt sie, bleibt sie leer und d.ok falsch
    read_file(prefix + "dsp.bin", d.dsp);
    std::ifstream f(prefix + "state.txt");
    std::string line;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (eq != std::string::npos) d.state[line.substr(0, eq)] = line.substr(eq + 1);
    }
    d.ok = d.aram.size() == 0x10000 && d.dsp.size() == 128 && d.state.count("spc.pc");
    return d;
}

re::optional<PortWrite> parse_port_line(const std::string& line) {
    const size_t p = line.find("port="), v = line.find("value="), t = line.find("target=");
    if (p == std::string::npos || v == std::string::npos || t == std::string::npos) return re::nullopt;
    PortWrite w;
    w.port = std::atoi(line.c_str() + p + 5) & 3;
    w.value = static_cast<std::uint8_t>(std::atoi(line.c_str() + v + 6));
    w.target = std::strtod(line.c_str() + t + 7, nullptr);
    // Mesen2 gibt den Master-Takt in emu.getState() nur mit 32 Bit aus (nach etwa 10000 PAL-Bildern läuft er
    // über). Dann den Überlauf über den mitgeschriebenen SPC-Takt zurückrechnen; das Taktverhältnis steht in
    // jedem Abzug als spc.clockRatio (PAL).
    const size_t m = line.find("mc="), c = line.find("spccycle=");
    if (m != std::string::npos && c != std::string::npos) {
        constexpr double kWrap = 4294967296.0;
        const double mc = std::strtod(line.c_str() + m + 3, nullptr);
        const double spc = std::strtod(line.c_str() + c + 9, nullptr);
        if (std::fabs(w.target - spc) > 1e5) {
            const double k = std::round((spc / audio::kClockRatio - mc) / kWrap);
            w.target = (mc + k * kWrap) * audio::kClockRatio;
        }
    }
    return w;
}

std::vector<PortWrite> load_port_log(const std::string& path) {
    std::vector<PortWrite> out;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line))
        if (const auto w = parse_port_line(line)) out.push_back(*w);
    return out;
}

void ApuOracle::SpcFree::operator()(Spc* s) const {
    spc_free(s);
}

ApuOracle::ApuOracle() : spc(spc_init(this, oracle_read, oracle_write, oracle_idle)) {}

std::uint16_t ApuOracle::pc() const {
    return spc->pc;
}

bool load_apu_state(const ApuDump& d, audio::Apu& apu) {
    if (!d.ok) return false;
    std::copy(d.aram.begin(), d.aram.end(), apu.ram);
    for (int i = 0; i < 128; ++i) apu.dsp.s.regs[i] = d.dsp[static_cast<size_t>(i)];
    apu.cycle = static_cast<std::uint64_t>(d.num("spc.cycle"));
    for (int i = 0; i < 4; ++i) {
        apu.cpu_regs[i] = static_cast<std::uint8_t>(d.num("spc.cpuRegs[" + std::to_string(i) + "]"));
        apu.out_regs[i] = static_cast<std::uint8_t>(d.num("spc.outputReg[" + std::to_string(i) + "]"));
    }
    apu.ram_regs[0] = static_cast<std::uint8_t>(d.num("spc.ramReg[0]"));
    apu.ram_regs[1] = static_cast<std::uint8_t>(d.num("spc.ramReg[1]"));
    apu.dsp_addr = static_cast<std::uint8_t>(d.num("spc.dspReg"));
    apu.rom_enabled = d.num("spc.romEnabled") != 0;
    apu.write_enabled = d.num("spc.writeEnabled") != 0;
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        audio::ApuTimer& tm = apu.timer[t];
        tm.enabled = d.num(k + "enabled") != 0;
        tm.timers_enabled = d.num(k + "timersEnabled") != 0;
        tm.output = static_cast<std::uint8_t>(d.num(k + "output"));
        tm.stage0 = static_cast<std::uint8_t>(d.num(k + "stage0"));
        tm.stage1 = static_cast<std::uint8_t>(d.num(k + "stage1"));
        tm.prev_stage1 = static_cast<std::uint8_t>(d.num(k + "prevStage1"));
        tm.stage2 = static_cast<std::uint8_t>(d.num(k + "stage2"));
        tm.target = static_cast<std::uint8_t>(d.num(k + "target"));
    }
    // S-DSP-Innenzustand
    snes_dsp::State& s = apu.dsp.s;
    const std::string dk = "spc.dsp.";
    s.noise_lfsr = static_cast<std::int32_t>(d.num(dk + "noiseLfsr"));
    s.counter = static_cast<std::uint16_t>(d.num(dk + "counter"));
    s.step = static_cast<std::uint8_t>(d.num(dk + "step"));
    s.out_reg_buffer = static_cast<std::uint8_t>(d.num(dk + "outRegBuffer"));
    s.env_reg_buffer = static_cast<std::uint8_t>(d.num(dk + "envRegBuffer"));
    s.voice_end_buffer = static_cast<std::uint8_t>(d.num(dk + "voiceEndBuffer"));
    s.voice_output = static_cast<std::int32_t>(d.num(dk + "voiceOutput"));
    s.out_samples[0] = static_cast<std::int32_t>(d.num(dk + "outSamples0"));
    s.out_samples[1] = static_cast<std::int32_t>(d.num(dk + "outSamples1"));
    s.pitch = static_cast<std::int32_t>(d.num(dk + "pitch"));
    s.sample_address = static_cast<std::uint16_t>(d.num(dk + "sampleAddress"));
    s.brr_next_address = static_cast<std::uint16_t>(d.num(dk + "brrNextAddress"));
    s.dir = static_cast<std::uint8_t>(d.num(dk + "dirSampleTableAddress"));
    s.noise_on = static_cast<std::uint8_t>(d.num(dk + "noiseOn"));
    s.pmon = static_cast<std::uint8_t>(d.num(dk + "pitchModulationOn"));
    s.key_on = static_cast<std::uint8_t>(d.num(dk + "keyOn"));
    s.new_key_on = static_cast<std::uint8_t>(d.num(dk + "newKeyOn"));
    s.key_off = static_cast<std::uint8_t>(d.num(dk + "keyOff"));
    s.every_other_sample = static_cast<std::uint8_t>(d.num(dk + "everyOtherSample"));
    s.source = static_cast<std::uint8_t>(d.num(dk + "sourceNumber"));
    s.brr_header = static_cast<std::uint8_t>(d.num(dk + "brrHeader"));
    s.brr_data = static_cast<std::uint8_t>(d.num(dk + "brrData"));
    s.looped = static_cast<std::uint8_t>(d.num(dk + "looped"));
    s.adsr1 = static_cast<std::uint8_t>(d.num(dk + "adsr1"));
    s.echo_in[0] = static_cast<std::int32_t>(d.num(dk + "echoIn0"));
    s.echo_in[1] = static_cast<std::int32_t>(d.num(dk + "echoIn1"));
    s.echo_out[0] = static_cast<std::int32_t>(d.num(dk + "echoOut0"));
    s.echo_out[1] = static_cast<std::int32_t>(d.num(dk + "echoOut1"));
    for (int i = 0; i < 16; ++i)
        s.echo_history[i / 2][i % 2] = static_cast<std::int16_t>(d.num(dk + "echoHistory" + std::to_string(i)));
    s.echo_pointer = static_cast<std::uint16_t>(d.num(dk + "echoPointer"));
    s.echo_length = static_cast<std::uint16_t>(d.num(dk + "echoLength"));
    s.echo_offset = static_cast<std::uint16_t>(d.num(dk + "echoOffset"));
    s.echo_history_pos = static_cast<std::uint8_t>(d.num(dk + "echoHistoryPos"));
    s.esa = static_cast<std::uint8_t>(d.num(dk + "echoRingBufferAddress"));
    s.echo_on = static_cast<std::uint8_t>(d.num(dk + "echoOn"));
    s.echo_enabled = d.num(dk + "echoEnabled") != 0;
    bool all_known = true;
    for (int v = 0; v < 8; ++v) {
        snes_dsp::Voice& vc = s.voice[v];
        const std::string vk = dk + "voices[" + std::to_string(v) + "].";
        for (int i = 0; i < 12; ++i)
            vc.buffer[i] = static_cast<std::int16_t>(d.num(vk + "sampleBuffer" + std::to_string(i)));
        vc.buffer_pos = static_cast<std::uint8_t>(d.num(vk + "bufferPos"));
        vc.interp_pos = static_cast<std::int32_t>(d.num(vk + "interpolationPos"));
        vc.brr_address = static_cast<std::uint16_t>(d.num(vk + "brrAddress"));
        vc.brr_offset = static_cast<std::uint16_t>(d.num(vk + "brrOffset"));
        vc.key_on_delay = static_cast<std::uint8_t>(d.num(vk + "keyOnDelay"));
        vc.env = static_cast<std::int32_t>(d.num(vk + "envVolume"));
        vc.prev_env = static_cast<std::int32_t>(d.num(vk + "prevCalculatedEnv"));
        vc.env_out = static_cast<std::uint8_t>(d.num(vk + "envOut"));
        if (vc.key_on_delay) {
            vc.env_mode = snes_dsp::EnvMode::attack;
        } else {
            vc.env_mode = snes_dsp::EnvMode::release;
            if (vc.env != 0) all_known = false;
        }
    }
    apu.samples.clear();
    apu.clear_cpu_writes();
    return all_known;
}

bool ApuOracle::load(const ApuDump& d) {
    const bool known = load_apu_state(d, apu);
    spc->a = static_cast<std::uint8_t>(d.num("spc.a"));
    spc->x = static_cast<std::uint8_t>(d.num("spc.x"));
    spc->y = static_cast<std::uint8_t>(d.num("spc.y"));
    spc->sp = static_cast<std::uint8_t>(d.num("spc.sp"));
    spc->pc = static_cast<std::uint16_t>(d.num("spc.pc"));
    const auto ps = static_cast<std::uint8_t>(d.num("spc.ps"));
    spc->n = ps & 0x80;
    spc->v = ps & 0x40;
    spc->p = ps & 0x20;
    spc->b = ps & 0x10;
    spc->h = ps & 0x08;
    spc->i = ps & 0x04;
    spc->z = ps & 0x02;
    spc->c = ps & 0x01;
    spc->stopped = false;
    spc->resetWanted = false;
    return known;
}

void post_port_log(audio::Apu& apu, const std::vector<PortWrite>& writes) {
    apu.clear_cpu_writes();
    std::uint64_t c = apu.cycle;
    for (const PortWrite& w : writes) apu.post_cpu_write(audio::port_visible_at(c, w.target), w.port, w.value);
}

void ApuOracle::set_port_log(const std::vector<PortWrite>& writes) {
    post_port_log(apu, writes);
}

void ApuOracle::run_until(std::uint64_t c) {
    while (apu.cycle < c) {
        if (on_exec) on_exec(spc->pc);
        spc_runOpcode(spc.get());
    }
}

void ApuOracle::run_samples(std::size_t n) {
    while (apu.samples.size() < n * 2) {
        if (on_exec) on_exec(spc->pc);
        spc_runOpcode(spc.get());
    }
}

std::vector<std::string> diff_apu(const audio::Apu& apu, const ApuDump& d) {
    std::vector<std::string> out;
    if (!d.ok) return {"Abzug unvollständig (aram.bin, dsp.bin oder state.txt)"};
    auto add = [&](const std::string& what, long long ours, long long theirs) {
        if (ours != theirs && out.size() < 40)
            out.push_back(what + ": ist " + std::to_string(ours) + ", Mesen " + std::to_string(theirs));
    };
    add("cycle", static_cast<long long>(apu.cycle), d.num("spc.cycle"));
    int ram_diffs = 0;
    for (int i = 0; i < 0x10000; ++i)
        if (apu.ram[i] != d.aram[static_cast<size_t>(i)]) {
            if (ram_diffs < 8) add("aram[" + std::to_string(i) + "]", apu.ram[i], d.aram[static_cast<size_t>(i)]);
            ++ram_diffs;
        }
    add("aram Unterschiede", ram_diffs, 0);
    for (int i = 0; i < 128; ++i)
        add("dsp[" + std::to_string(i) + "]", apu.dsp.s.regs[i], d.dsp[static_cast<size_t>(i)]);
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        add(k + "stage0", apu.timer[t].stage0, d.num(k + "stage0"));
        add(k + "stage1", apu.timer[t].stage1, d.num(k + "stage1"));
        add(k + "stage2", apu.timer[t].stage2, d.num(k + "stage2"));
        add(k + "output", apu.timer[t].output, d.num(k + "output"));
    }
    const snes_dsp::State& s = apu.dsp.s;
    const std::string dk = "spc.dsp.";
    add(dk + "step", s.step, d.num(dk + "step"));
    add(dk + "counter", s.counter, d.num(dk + "counter"));
    add(dk + "noiseLfsr", s.noise_lfsr, d.num(dk + "noiseLfsr"));
    add(dk + "echoOffset", s.echo_offset, d.num(dk + "echoOffset"));
    add(dk + "echoHistoryPos", s.echo_history_pos, d.num(dk + "echoHistoryPos"));
    add(dk + "keyOn", s.key_on, d.num(dk + "keyOn"));
    add(dk + "newKeyOn", s.new_key_on, d.num(dk + "newKeyOn"));
    add(dk + "everyOtherSample", s.every_other_sample, d.num(dk + "everyOtherSample"));
    add(dk + "outSamples0", s.out_samples[0], d.num(dk + "outSamples0"));
    add(dk + "outSamples1", s.out_samples[1], d.num(dk + "outSamples1"));
    add(dk + "voiceOutput", s.voice_output, d.num(dk + "voiceOutput"));
    add(dk + "echoIn0", s.echo_in[0], d.num(dk + "echoIn0"));
    add(dk + "echoIn1", s.echo_in[1], d.num(dk + "echoIn1"));
    add(dk + "echoOut0", s.echo_out[0], d.num(dk + "echoOut0"));
    add(dk + "echoOut1", s.echo_out[1], d.num(dk + "echoOut1"));
    for (int i = 0; i < 16; ++i)
        add(dk + "echoHistory" + std::to_string(i), s.echo_history[i / 2][i % 2],
            d.num(dk + "echoHistory" + std::to_string(i)));
    add(dk + "pitch", s.pitch, d.num(dk + "pitch"));
    add(dk + "brrHeader", s.brr_header, d.num(dk + "brrHeader"));
    add(dk + "brrData", s.brr_data, d.num(dk + "brrData"));
    add(dk + "looped", s.looped, d.num(dk + "looped"));
    add(dk + "adsr1", s.adsr1, d.num(dk + "adsr1"));
    add(dk + "brrNextAddress", s.brr_next_address, d.num(dk + "brrNextAddress"));
    add(dk + "sampleAddress", s.sample_address, d.num(dk + "sampleAddress"));
    add(dk + "envRegBuffer", s.env_reg_buffer, d.num(dk + "envRegBuffer"));
    add(dk + "outRegBuffer", s.out_reg_buffer, d.num(dk + "outRegBuffer"));
    add(dk + "voiceEndBuffer", s.voice_end_buffer, d.num(dk + "voiceEndBuffer"));
    add(dk + "echoPointer", s.echo_pointer, d.num(dk + "echoPointer"));
    add(dk + "echoLength", s.echo_length, d.num(dk + "echoLength"));
    for (int v = 0; v < 8; ++v) {
        const snes_dsp::Voice& vc = s.voice[v];
        const std::string vk = dk + "voices[" + std::to_string(v) + "].";
        add(vk + "envVolume", vc.env, d.num(vk + "envVolume"));
        add(vk + "interpolationPos", vc.interp_pos, d.num(vk + "interpolationPos"));
        add(vk + "brrAddress", vc.brr_address, d.num(vk + "brrAddress"));
        add(vk + "brrOffset", vc.brr_offset, d.num(vk + "brrOffset"));
        add(vk + "bufferPos", vc.buffer_pos, d.num(vk + "bufferPos"));
        add(vk + "envOut", vc.env_out, d.num(vk + "envOut"));
        add(vk + "prevCalculatedEnv", vc.prev_env, d.num(vk + "prevCalculatedEnv"));
        add(vk + "keyOnDelay", vc.key_on_delay, d.num(vk + "keyOnDelay"));
        for (int i = 0; i < 12; ++i)
            add(vk + "sampleBuffer" + std::to_string(i), vc.buffer[i], d.num(vk + "sampleBuffer" + std::to_string(i)));
    }
    return out;
}

std::vector<std::string> ApuOracle::diff(const ApuDump& d) const {
    std::vector<std::string> out = diff_apu(apu, d);
    auto add = [&](const std::string& what, long long ours, long long theirs) {
        if (ours != theirs) out.push_back(what + ": ist " + std::to_string(ours) + ", Mesen " + std::to_string(theirs));
    };
    add("pc", spc->pc, d.num("spc.pc"));
    add("a", spc->a, d.num("spc.a"));
    add("x", spc->x, d.num("spc.x"));
    add("y", spc->y, d.num("spc.y"));
    add("sp", spc->sp, d.num("spc.sp"));
    return out;
}

}  // namespace test
}  // namespace evermore
