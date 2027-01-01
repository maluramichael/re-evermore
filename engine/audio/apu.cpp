#include "audio/apu.h"

#include <algorithm>
#include <iterator>

namespace evermore::audio {

std::uint64_t port_visible_at(std::uint64_t& spc_pos, double target) {
    // Catch up in steps of 2 up to last, without a loop (target can be far ahead).
    const auto last = static_cast<std::int64_t>(target) - 1;
    const auto pos = static_cast<std::int64_t>(spc_pos);
    if (pos < last) spc_pos += static_cast<std::uint64_t>((last - pos + 1) / 2 * 2);
    return target - static_cast<double>(spc_pos) <= 1.0 ? spc_pos : spc_pos + 2;
}

void ApuTimer::clock() {
    std::uint8_t cur = stage1;
    if (!timers_enabled) cur = 0;
    const std::uint8_t prev = prev_stage1;
    prev_stage1 = cur;
    if (!enabled || !prev || cur) return;  // Count only on a 1 -> 0 transition.
    if (++stage2 == target) {
        stage2 = 0;
        ++output;
    }
}

void ApuTimer::run(int step) {
    int stage = stage0 + step;
    while (stage >= rate) {
        stage1 ^= 1;
        stage -= rate;
        clock();
    }
    stage0 = static_cast<std::uint8_t>(stage);
}

void ApuTimer::set_enabled(bool on) {
    if (!enabled && on) {
        stage2 = 0;
        output = 0;
    }
    enabled = on;
}

std::uint8_t ApuTimer::read_output() {
    const std::uint8_t v = output & 0x0F;
    output = 0;
    return v;
}

Apu::Apu() : dsp(ram) {
    timer[2].rate = 16;
}

std::uint8_t Apu::ipl_rom(std::uint16_t a) {
    static constexpr std::uint8_t kBoot[64] = {
        0xCD, 0xEF, 0xBD, 0xE8, 0x00, 0xC6, 0x1D, 0xD0, 0xFC, 0x8F, 0xAA, 0xF4, 0x8F, 0xBB, 0xF5, 0x78,
        0xCC, 0xF4, 0xD0, 0xFB, 0x2F, 0x19, 0xEB, 0xF4, 0xD0, 0xFC, 0x7E, 0xF4, 0xD0, 0x0B, 0xE4, 0xF5,
        0xCB, 0xF4, 0xD7, 0x00, 0xFC, 0xD0, 0xF3, 0xAB, 0x01, 0x10, 0xEF, 0x7E, 0xF4, 0x10, 0xEB, 0xBA,
        0xF6, 0xDA, 0x00, 0xBA, 0xF4, 0xC4, 0xF4, 0xDD, 0x5D, 0xD0, 0xDB, 0x1F, 0x00, 0x00, 0xC0, 0xFF};
    return kBoot[a & 0x3F];
}

void Apu::load_state(const Apu& from) {
    cycle = from.cycle;
    std::copy(std::begin(from.ram), std::end(from.ram), std::begin(ram));
    dsp.s = from.dsp.s;  // The DSP keeps its pointer to its own RAM; no sample is produced between ticks.
    std::copy(std::begin(from.timer), std::end(from.timer), std::begin(timer));
    std::copy(std::begin(from.cpu_regs), std::end(from.cpu_regs), std::begin(cpu_regs));
    std::copy(std::begin(from.out_regs), std::end(from.out_regs), std::begin(out_regs));
    std::copy(std::begin(from.ram_regs), std::end(from.ram_regs), std::begin(ram_regs));
    dsp_addr = from.dsp_addr;
    rom_enabled = from.rom_enabled;
    write_enabled = from.write_enabled;
    pending_ = from.pending_;
    samples.clear();
}

void Apu::step_sound() {
    if (!pending_.empty()) {
        size_t n = 0;
        while (n < pending_.size() && pending_[n].at <= cycle) {
            cpu_regs[pending_[n].port] = pending_[n].value;
            ++n;
        }
        if (n) pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(n));
    }
    cycle += 2;
    dsp.step();
    if (dsp.sample_ready()) {
        samples.push_back(dsp.sample_left());
        samples.push_back(dsp.sample_right());
        dsp.clear_sample();
    }
}

void Apu::tick() {
    step_sound();
    for (ApuTimer& t : timer) t.run(2);
}

void Apu::ticks(int n) {
    for (int i = 0; i < n; ++i) step_sound();
    for (ApuTimer& t : timer) t.run(2 * n);
}

void Apu::post_cpu_write(std::uint64_t at, int port, std::uint8_t value) {
    Pending p{at, port & 3, value};
    auto it = pending_.end();
    while (it != pending_.begin() && (it - 1)->at > at) --it;
    pending_.insert(it, p);
}

std::uint8_t Apu::io_read(std::uint16_t a) {
    switch (a) {
        case 0xF2:
            return dsp_addr;
        case 0xF3:
            return dsp.read(dsp_addr & 0x7F);
        case 0xF4:
        case 0xF5:
        case 0xF6:
        case 0xF7:
            return cpu_regs[a - 0xF4];
        case 0xF8:
        case 0xF9:
            return ram_regs[a - 0xF8];
        case 0xFD:
        case 0xFE:
        case 0xFF:
            return timer[a - 0xFD].read_output();
        case 0xF0:
        case 0xF1:
        case 0xFA:
        case 0xFB:
        case 0xFC:
            return 0;
        default:
            return ram[a];
    }
}

void Apu::io_write(std::uint16_t a, std::uint8_t v) {
    if (write_enabled) ram[a] = v;
    switch (a) {
        case 0xF0: {
            write_enabled = (v & 0x02) != 0;
            const bool on = (v & 0x08) != 0 && (v & 0x01) == 0;
            for (ApuTimer& t : timer) {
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
        case 0xF2:
            dsp_addr = v;
            break;
        case 0xF3:
            if (dsp_addr < 0x80) {
                dsp.write(dsp_addr, v);
                if (on_dsp_write) on_dsp_write(cycle, dsp_addr, v);
            }
            break;
        case 0xF4:
        case 0xF5:
        case 0xF6:
        case 0xF7:
            out_regs[a - 0xF4] = v;
            break;
        case 0xF8:
        case 0xF9:
            ram_regs[a - 0xF8] = v;
            break;
        case 0xFA:
        case 0xFB:
        case 0xFC:
            timer[a - 0xFA].target = v;
            break;
        default:
            break;
    }
}

}  // namespace evermore::audio
