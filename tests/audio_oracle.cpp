// Referenz-APU für die Tests, siehe audio_oracle.h.
#include "audio_oracle.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

extern "C" {
#include "spc.h"
}

namespace evermore::test {
namespace {

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::uint8_t oracle_read(void* mem, std::uint16_t adr) {
    auto* o = static_cast<ApuOracle*>(mem);
    o->tick();
    if (o->on_access) o->on_access('R', adr);
    return o->bus_read(adr);
}

void oracle_write(void* mem, std::uint16_t adr, std::uint8_t val) {
    auto* o = static_cast<ApuOracle*>(mem);
    o->tick();
    if (o->on_access) o->on_access('W', adr);
    o->bus_write(adr, val);
}

void oracle_idle(void* mem, bool) {
    auto* o = static_cast<ApuOracle*>(mem);
    o->tick();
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
    d.aram = read_file(prefix + "aram.bin");
    d.dsp = read_file(prefix + "dsp.bin");
    std::ifstream f(prefix + "state.txt");
    std::string line;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (eq != std::string::npos) d.state[line.substr(0, eq)] = line.substr(eq + 1);
    }
    d.ok = d.aram.size() == 0x10000 && d.dsp.size() == 128 && d.state.count("spc.pc");
    return d;
}

std::vector<PortWrite> load_port_log(const std::string& path) {
    std::vector<PortWrite> out;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        PortWrite w;
        int port = 0, value = 0;
        const size_t p = line.find("port="), v = line.find("value="), t = line.find("target=");
        if (p == std::string::npos || v == std::string::npos || t == std::string::npos) continue;
        port = std::atoi(line.c_str() + p + 5);
        value = std::atoi(line.c_str() + v + 6);
        w.target = std::strtod(line.c_str() + t + 7, nullptr);
        // Mesen2 gibt den Master-Takt in emu.getState() nur mit 32 Bit aus (nach etwa 10000 PAL-Bildern läuft er
        // über). Dann den Überlauf über den mitgeschriebenen SPC-Takt zurückrechnen; das Taktverhältnis steht in
        // jedem Abzug als spc.clockRatio (PAL).
        const size_t m = line.find("mc="), c = line.find("spccycle=");
        if (m != std::string::npos && c != std::string::npos) {
            constexpr double kRatio = 0.096354698969098;
            constexpr double kWrap = 4294967296.0;
            const double mc = std::strtod(line.c_str() + m + 3, nullptr);
            const double spc = std::strtod(line.c_str() + c + 9, nullptr);
            if (std::fabs(w.target - spc) > 1e5) {
                const double k = std::round((spc / kRatio - mc) / kWrap);
                w.target = (mc + k * kWrap) * kRatio;
            }
        }
        w.port = port & 3;
        w.value = static_cast<std::uint8_t>(value);
        out.push_back(w);
    }
    return out;
}

void OracleTimer::clock() {
    std::uint8_t cur = stage1;
    if (!timers_enabled) cur = 0;
    const std::uint8_t prev = prev_stage1;
    prev_stage1 = cur;
    if (!enabled || !prev || cur) return;  // nur bei 1 -> 0
    if (++stage2 == target) {
        stage2 = 0;
        ++output;
    }
}

void OracleTimer::run(std::uint8_t step) {
    stage0 = static_cast<std::uint8_t>(stage0 + step);
    if (stage0 >= rate) {
        stage1 ^= 1;
        stage0 = static_cast<std::uint8_t>(stage0 - rate);
        clock();
    }
}

void OracleTimer::set_enabled(bool on) {
    if (!enabled && on) {
        stage2 = 0;
        output = 0;
    }
    enabled = on;
}

std::uint8_t OracleTimer::read_output() {
    const std::uint8_t v = output & 0x0F;
    output = 0;
    return v;
}

ApuOracle::ApuOracle() : dsp(ram) {
    spc = spc_init(this, oracle_read, oracle_write, oracle_idle);
    timer[2].rate = 16;
}

ApuOracle::~ApuOracle() { spc_free(spc); }

std::uint16_t ApuOracle::pc() const { return spc->pc; }

bool ApuOracle::load(const ApuDump& d) {
    std::copy(d.aram.begin(), d.aram.end(), ram);
    for (int i = 0; i < 128; ++i) dsp.s.regs[i] = d.dsp[static_cast<size_t>(i)];
    cycle = static_cast<std::uint64_t>(d.num("spc.cycle"));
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
    for (int i = 0; i < 4; ++i) {
        cpu_regs[i] = static_cast<std::uint8_t>(d.num("spc.cpuRegs[" + std::to_string(i) + "]"));
        out_regs[i] = static_cast<std::uint8_t>(d.num("spc.outputReg[" + std::to_string(i) + "]"));
    }
    ram_regs[0] = static_cast<std::uint8_t>(d.num("spc.ramReg[0]"));
    ram_regs[1] = static_cast<std::uint8_t>(d.num("spc.ramReg[1]"));
    dsp_addr = static_cast<std::uint8_t>(d.num("spc.dspReg"));
    rom_enabled = d.num("spc.romEnabled") != 0;
    write_enabled = d.num("spc.writeEnabled") != 0;
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        OracleTimer& tm = timer[t];
        tm.enabled = d.num(k + "enabled") != 0;
        tm.timers_enabled = d.num(k + "timersEnabled") != 0;
        tm.output = static_cast<std::uint8_t>(d.num(k + "output"));
        tm.stage0 = static_cast<std::uint8_t>(d.num(k + "stage0"));
        tm.stage1 = static_cast<std::uint8_t>(d.num(k + "stage1"));
        tm.prev_stage1 = static_cast<std::uint8_t>(d.num(k + "prevStage1"));
        tm.stage2 = static_cast<std::uint8_t>(d.num(k + "stage2"));
        tm.target = static_cast<std::uint8_t>(d.num(k + "target"));
    }
    // IPL-ROM (64 Byte am Ende des Adressraums, solange eingeblendet)
    static const std::uint8_t boot[64] = {
        0xcd, 0xef, 0xbd, 0xe8, 0x00, 0xc6, 0x1d, 0xd0, 0xfc, 0x8f, 0xaa, 0xf4, 0x8f, 0xbb, 0xf5, 0x78,
        0xcc, 0xf4, 0xd0, 0xfb, 0x2f, 0x19, 0xeb, 0xf4, 0xd0, 0xfc, 0x7e, 0xf4, 0xd0, 0x0b, 0xe4, 0xf5,
        0xcb, 0xf4, 0xd7, 0x00, 0xfc, 0xd0, 0xf3, 0xab, 0x01, 0x10, 0xef, 0x7e, 0xf4, 0x10, 0xeb, 0xba,
        0xf6, 0xda, 0x00, 0xba, 0xf4, 0xc4, 0xf4, 0xdd, 0x5d, 0xd0, 0xdb, 0x1f, 0x00, 0x00, 0xc0, 0xff};
    std::copy(boot, boot + 64, ipl);

    // S-DSP-Innenzustand
    snes_dsp::State& s = dsp.s;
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
    samples.clear();
    pending_.clear();
    next_pending_ = 0;
    return all_known;
}

void ApuOracle::set_port_log(std::vector<PortWrite> writes) {
    // Mesen2: Spc::Run läuft, solange Cycle < (int64)(mc*ratio) - 1, in Schritten von 2. Sieht die SPC den Wert
    // noch im selben Halbtakt (mc*ratio - Cycle <= 1), gilt er ab dem nächsten Buszugriff, sonst einen Takt später.
    pending_.clear();
    next_pending_ = 0;
    std::uint64_t c = cycle;
    for (const PortWrite& w : writes) {
        const auto target = static_cast<std::int64_t>(w.target) - 1;
        while (static_cast<std::int64_t>(c) < target) c += 2;
        const bool now = w.target - static_cast<double>(c) <= 1.0;
        pending_.push_back({now ? c : c + 2, w.port, w.value});
    }
}

void ApuOracle::tick() {
    while (next_pending_ < pending_.size() && pending_[next_pending_].apply_at <= cycle) {
        cpu_regs[pending_[next_pending_].port] = pending_[next_pending_].value;
        ++next_pending_;
    }
    cycle += 2;
    dsp.step();
    if (dsp.sample_ready()) {
        samples.push_back(dsp.sample_left());
        samples.push_back(dsp.sample_right());
        dsp.clear_sample();
    }
    for (OracleTimer& t : timer) t.run(2);
}

std::uint8_t ApuOracle::bus_read(std::uint16_t a) {
    if (a >= 0xFFC0 && rom_enabled) return ipl[a & 0x3F];
    switch (a) {
    case 0xF0:
    case 0xF1:
    case 0xFA:
    case 0xFB:
    case 0xFC: return 0;
    case 0xF2: return dsp_addr;
    case 0xF3: return dsp.read(dsp_addr & 0x7F);
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7: return cpu_regs[a - 0xF4];
    case 0xF8:
    case 0xF9: return ram_regs[a - 0xF8];
    case 0xFD:
    case 0xFE:
    case 0xFF: return timer[a - 0xFD].read_output();
    default: return ram[a];
    }
}

void ApuOracle::bus_write(std::uint16_t a, std::uint8_t v) {
    if (write_enabled) ram[a] = v;
    switch (a) {
    case 0xF0: {
        // Test-Register (vom Treiber nicht benutzt): nur der Schalter für das RAM-Schreiben und die Timer.
        write_enabled = (v & 0x02) != 0;
        const bool on = (v & 0x08) != 0 && (v & 0x01) == 0;
        for (OracleTimer& t : timer) {
            t.timers_enabled = on;
            t.clock();
        }
        break;
    }
    case 0xF1:
        if (v & 0x10) cpu_regs[0] = cpu_regs[1] = 0;
        if (v & 0x20) cpu_regs[2] = cpu_regs[3] = 0;
        for (int t = 0; t < 3; ++t) timer[t].set_enabled((v >> t) & 1);
        rom_enabled = (v & 0x80) != 0;
        break;
    case 0xF2: dsp_addr = v; break;
    case 0xF3:
        if (dsp_addr < 0x80) {
            dsp.write(dsp_addr, v);
            if (on_dsp_write) on_dsp_write(cycle, dsp_addr, v);
        }
        break;
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7: out_regs[a - 0xF4] = v; break;
    case 0xF8:
    case 0xF9: ram_regs[a - 0xF8] = v; break;
    case 0xFA:
    case 0xFB:
    case 0xFC: timer[a - 0xFA].target = v; break;
    default: break;
    }
}

void ApuOracle::run_until(std::uint64_t c) {
    while (cycle < c) {
        if (on_exec) on_exec(spc->pc);
        spc_runOpcode(spc);
    }
}

void ApuOracle::run_samples(std::size_t n) {
    while (samples.size() < n * 2) {
        if (on_exec) on_exec(spc->pc);
        spc_runOpcode(spc);
    }
}

std::vector<std::string> ApuOracle::diff(const ApuDump& d) const {
    std::vector<std::string> out;
    auto add = [&](const std::string& what, long long ours, long long theirs) {
        if (ours != theirs && out.size() < 40)
            out.push_back(what + ": ist " + std::to_string(ours) + ", Mesen " + std::to_string(theirs));
    };
    add("cycle", static_cast<long long>(cycle), d.num("spc.cycle"));
    add("pc", spc->pc, d.num("spc.pc"));
    add("a", spc->a, d.num("spc.a"));
    add("x", spc->x, d.num("spc.x"));
    add("y", spc->y, d.num("spc.y"));
    add("sp", spc->sp, d.num("spc.sp"));
    int ram_diffs = 0;
    for (int i = 0; i < 0x10000; ++i)
        if (ram[i] != d.aram[static_cast<size_t>(i)]) {
            if (ram_diffs < 8) add("aram[" + std::to_string(i) + "]", ram[i], d.aram[static_cast<size_t>(i)]);
            ++ram_diffs;
        }
    add("aram Unterschiede", ram_diffs, 0);
    for (int i = 0; i < 128; ++i) add("dsp[" + std::to_string(i) + "]", dsp.s.regs[i], d.dsp[static_cast<size_t>(i)]);
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        add(k + "stage0", timer[t].stage0, d.num(k + "stage0"));
        add(k + "stage1", timer[t].stage1, d.num(k + "stage1"));
        add(k + "stage2", timer[t].stage2, d.num(k + "stage2"));
        add(k + "output", timer[t].output, d.num(k + "output"));
    }
    const snes_dsp::State& s = dsp.s;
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
        add(dk + "echoHistory" + std::to_string(i), s.echo_history[i / 2][i % 2], d.num(dk + "echoHistory" + std::to_string(i)));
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

}  // namespace evermore::test
