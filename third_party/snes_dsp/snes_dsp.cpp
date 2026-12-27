// S-DSP, Herkunft und Lizenz siehe snes_dsp.h.
#include "snes_dsp.h"

namespace snes_dsp {
namespace {

// Gauß-Interpolation der Hardware, aus LakeSnes snes/dsp.c (MIT).
constexpr std::int16_t kGauss[512] = {
    0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
    0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x002, 0x002, 0x002, 0x002, 0x002,
    0x002, 0x002, 0x003, 0x003, 0x003, 0x003, 0x003, 0x004, 0x004, 0x004, 0x004, 0x004, 0x005, 0x005, 0x005, 0x005,
    0x006, 0x006, 0x006, 0x006, 0x007, 0x007, 0x007, 0x008, 0x008, 0x008, 0x009, 0x009, 0x009, 0x00a, 0x00a, 0x00a,
    0x00b, 0x00b, 0x00b, 0x00c, 0x00c, 0x00d, 0x00d, 0x00e, 0x00e, 0x00f, 0x00f, 0x00f, 0x010, 0x010, 0x011, 0x011,
    0x012, 0x013, 0x013, 0x014, 0x014, 0x015, 0x015, 0x016, 0x017, 0x017, 0x018, 0x018, 0x019, 0x01a, 0x01b, 0x01b,
    0x01c, 0x01d, 0x01d, 0x01e, 0x01f, 0x020, 0x020, 0x021, 0x022, 0x023, 0x024, 0x024, 0x025, 0x026, 0x027, 0x028,
    0x029, 0x02a, 0x02b, 0x02c, 0x02d, 0x02e, 0x02f, 0x030, 0x031, 0x032, 0x033, 0x034, 0x035, 0x036, 0x037, 0x038,
    0x03a, 0x03b, 0x03c, 0x03d, 0x03e, 0x040, 0x041, 0x042, 0x043, 0x045, 0x046, 0x047, 0x049, 0x04a, 0x04c, 0x04d,
    0x04e, 0x050, 0x051, 0x053, 0x054, 0x056, 0x057, 0x059, 0x05a, 0x05c, 0x05e, 0x05f, 0x061, 0x063, 0x064, 0x066,
    0x068, 0x06a, 0x06b, 0x06d, 0x06f, 0x071, 0x073, 0x075, 0x076, 0x078, 0x07a, 0x07c, 0x07e, 0x080, 0x082, 0x084,
    0x086, 0x089, 0x08b, 0x08d, 0x08f, 0x091, 0x093, 0x096, 0x098, 0x09a, 0x09c, 0x09f, 0x0a1, 0x0a3, 0x0a6, 0x0a8,
    0x0ab, 0x0ad, 0x0af, 0x0b2, 0x0b4, 0x0b7, 0x0ba, 0x0bc, 0x0bf, 0x0c1, 0x0c4, 0x0c7, 0x0c9, 0x0cc, 0x0cf, 0x0d2,
    0x0d4, 0x0d7, 0x0da, 0x0dd, 0x0e0, 0x0e3, 0x0e6, 0x0e9, 0x0ec, 0x0ef, 0x0f2, 0x0f5, 0x0f8, 0x0fb, 0x0fe, 0x101,
    0x104, 0x107, 0x10b, 0x10e, 0x111, 0x114, 0x118, 0x11b, 0x11e, 0x122, 0x125, 0x129, 0x12c, 0x130, 0x133, 0x137,
    0x13a, 0x13e, 0x141, 0x145, 0x148, 0x14c, 0x150, 0x153, 0x157, 0x15b, 0x15f, 0x162, 0x166, 0x16a, 0x16e, 0x172,
    0x176, 0x17a, 0x17d, 0x181, 0x185, 0x189, 0x18d, 0x191, 0x195, 0x19a, 0x19e, 0x1a2, 0x1a6, 0x1aa, 0x1ae, 0x1b2,
    0x1b7, 0x1bb, 0x1bf, 0x1c3, 0x1c8, 0x1cc, 0x1d0, 0x1d5, 0x1d9, 0x1dd, 0x1e2, 0x1e6, 0x1eb, 0x1ef, 0x1f3, 0x1f8,
    0x1fc, 0x201, 0x205, 0x20a, 0x20f, 0x213, 0x218, 0x21c, 0x221, 0x226, 0x22a, 0x22f, 0x233, 0x238, 0x23d, 0x241,
    0x246, 0x24b, 0x250, 0x254, 0x259, 0x25e, 0x263, 0x267, 0x26c, 0x271, 0x276, 0x27b, 0x280, 0x284, 0x289, 0x28e,
    0x293, 0x298, 0x29d, 0x2a2, 0x2a6, 0x2ab, 0x2b0, 0x2b5, 0x2ba, 0x2bf, 0x2c4, 0x2c9, 0x2ce, 0x2d3, 0x2d8, 0x2dc,
    0x2e1, 0x2e6, 0x2eb, 0x2f0, 0x2f5, 0x2fa, 0x2ff, 0x304, 0x309, 0x30e, 0x313, 0x318, 0x31d, 0x322, 0x326, 0x32b,
    0x330, 0x335, 0x33a, 0x33f, 0x344, 0x349, 0x34e, 0x353, 0x357, 0x35c, 0x361, 0x366, 0x36b, 0x370, 0x374, 0x379,
    0x37e, 0x383, 0x388, 0x38c, 0x391, 0x396, 0x39b, 0x39f, 0x3a4, 0x3a9, 0x3ad, 0x3b2, 0x3b7, 0x3bb, 0x3c0, 0x3c5,
    0x3c9, 0x3ce, 0x3d2, 0x3d7, 0x3dc, 0x3e0, 0x3e5, 0x3e9, 0x3ed, 0x3f2, 0x3f6, 0x3fb, 0x3ff, 0x403, 0x408, 0x40c,
    0x410, 0x415, 0x419, 0x41d, 0x421, 0x425, 0x42a, 0x42e, 0x432, 0x436, 0x43a, 0x43e, 0x442, 0x446, 0x44a, 0x44e,
    0x452, 0x455, 0x459, 0x45d, 0x461, 0x465, 0x468, 0x46c, 0x470, 0x473, 0x477, 0x47a, 0x47e, 0x481, 0x485, 0x488,
    0x48c, 0x48f, 0x492, 0x496, 0x499, 0x49c, 0x49f, 0x4a2, 0x4a6, 0x4a9, 0x4ac, 0x4af, 0x4b2, 0x4b5, 0x4b7, 0x4ba,
    0x4bd, 0x4c0, 0x4c3, 0x4c5, 0x4c8, 0x4cb, 0x4cd, 0x4d0, 0x4d2, 0x4d5, 0x4d7, 0x4d9, 0x4dc, 0x4de, 0x4e0, 0x4e3,
    0x4e5, 0x4e7, 0x4e9, 0x4eb, 0x4ed, 0x4ef, 0x4f1, 0x4f3, 0x4f5, 0x4f6, 0x4f8, 0x4fa, 0x4fb, 0x4fd, 0x4ff, 0x500,
    0x502, 0x503, 0x504, 0x506, 0x507, 0x508, 0x50a, 0x50b, 0x50c, 0x50d, 0x50e, 0x50f, 0x510, 0x511, 0x511, 0x512,
    0x513, 0x514, 0x514, 0x515, 0x516, 0x516, 0x517, 0x517, 0x517, 0x518, 0x518, 0x518, 0x518, 0x518, 0x519, 0x519,
};

// Abstand der Zählerereignisse je Rate (in Samples) und Versatz (ares counter.cpp).
constexpr std::uint16_t kRate[32] = {0,   2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256,
                                     192, 160,  128,  96,   80,   64,  48,  40,  32,  24,  20,
                                     16,  12,   10,   8,    6,    5,   4,   3,   2,   1};
constexpr std::uint16_t kOffset[32] = {0,    0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0,
                                       1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
                                       0,    1040, 536, 0, 1040, 536, 0, 1040, 0, 0};

inline std::int32_t clamp16(std::int32_t v) { return v < -0x8000 ? -0x8000 : (v > 0x7FFF ? 0x7FFF : v); }

// Register-Nummern
constexpr int kMVolL = 0x0C, kMVolR = 0x1C, kEVolL = 0x2C, kEVolR = 0x3C, kKon = 0x4C, kKoff = 0x5C, kFlg = 0x6C,
              kEndx = 0x7C, kEfb = 0x0D, kPmon = 0x2D, kNon = 0x3D, kEon = 0x4D, kDir = 0x5D, kEsa = 0x6D,
              kEdl = 0x7D;

}  // namespace

void Dsp::reset() {
    // FLG verhält sich nach dem Einschalten wie 0xE0 (Reset, stumm, Echo-Schreiben aus).
    s.regs[kFlg] = 0xE0;
    s.counter = 0;
    s.echo_history_pos = 0;
    s.echo_offset = 0;
    s.every_other_sample = 1;
    s.noise_lfsr = 0x4000;
    s.step = 0;
}

void Dsp::write(std::uint8_t address, std::uint8_t value) {
    address &= 0x7F;
    s.regs[address] = value;
    switch (address & 0x0F) {
    case 0x08: s.env_reg_buffer = value; break;
    case 0x09: s.out_reg_buffer = value; break;
    case 0x0C:
        if (address == kKon) s.new_key_on = value;
        if (address == kEndx) {
            // Jedes Schreiben löscht ENDX, unabhängig vom Wert.
            s.voice_end_buffer = 0;
            s.regs[kEndx] = 0;
        }
        break;
    default: break;
    }
}

bool Dsp::counter_poll(std::uint32_t rate) const {
    if (rate == 0) return false;
    return ((s.counter + kOffset[rate]) % kRate[rate]) == 0;
}

std::int32_t Dsp::fir(int index, int ch) const {
    const std::int32_t sample = s.echo_history[(s.echo_history_pos + index + 1) & 7][ch];
    return (sample * static_cast<std::int8_t>(s.regs[0x0F + (index << 4)])) >> 6;
}

void Dsp::voice_output(int v, int ch) {
    const std::int32_t amp = (s.voice_output * static_cast<std::int8_t>(s.regs[v * 0x10 + ch])) >> 7;
    s.out_samples[ch] = clamp16(s.out_samples[ch] + amp);
    if (s.echo_on & (1 << v)) s.echo_out[ch] = clamp16(s.echo_out[ch] + amp);
}

void Dsp::brr_decode(int v) {
    Voice& vc = s.voice[v];
    const std::uint8_t next = ram(static_cast<std::uint32_t>(vc.brr_address) + vc.brr_offset + 1);
    std::int32_t nybbles = (s.brr_data << 8) | next;
    const int filter = (s.brr_header >> 2) & 3;
    const int shift = s.brr_header >> 4;
    for (int n = 0; n < 4; ++n) {
        // Bits 12-15: aktuelles Nibble, vorzeichenrichtig auf 4 Bit
        std::int32_t smp = static_cast<std::int16_t>(static_cast<std::uint16_t>(nybbles)) >> 12;
        nybbles <<= 4;
        if (shift <= 12) {
            smp = (smp * (1 << shift)) >> 1;  // smp is signed: no left shift of a negative value
        } else {
            smp = smp < 0 ? -0x800 : 0;
        }
        const int o1 = vc.buffer_pos > 0 ? vc.buffer_pos + n - 1 : (n == 0 ? 11 : n - 1);
        const int o2 = vc.buffer_pos + n >= 2 ? vc.buffer_pos + n - 2 : 10 + vc.buffer_pos + n;
        const std::int32_t p1 = vc.buffer[o1] >> 1;
        const std::int32_t p2 = vc.buffer[o2] >> 1;
        switch (filter) {
        case 1: smp += p1 + ((-p1) >> 4); break;
        case 2: smp += p1 * 2 + ((-p1 * 3) >> 5) - p2 + (p2 >> 4); break;
        case 3: smp += p1 * 2 + ((-p1 * 13) >> 6) - p2 + ((p2 * 3) >> 4); break;
        default: break;
        }
        // auf 16 Bit begrenzen, dann auf 15 Bit abschneiden (das Verdoppeln läuft über)
        vc.buffer[vc.buffer_pos + n] = static_cast<std::int16_t>(static_cast<std::uint16_t>(clamp16(smp) * 2));
    }
    vc.buffer_pos = vc.buffer_pos <= 4 ? static_cast<std::uint8_t>(vc.buffer_pos + 4) : 0;
}

void Dsp::envelope_run(int v) {
    Voice& vc = s.voice[v];
    std::int32_t env = vc.env;
    if (vc.env_mode == EnvMode::release) {
        env -= 8;
        vc.env = env < 0 ? 0 : env;
        return;
    }
    std::int32_t rate = 0;
    std::uint8_t sustain = 0;
    if (s.adsr1 & 0x80) {
        const std::uint8_t adsr2 = s.regs[v * 0x10 + 6];
        sustain = adsr2;
        switch (vc.env_mode) {
        case EnvMode::attack:
            if ((s.adsr1 & 0x0F) == 0x0F) {
                rate = 31;
                env += 0x400;
            } else {
                rate = ((s.adsr1 & 0x0F) << 1) | 1;
                env += 0x20;
            }
            break;
        case EnvMode::decay:
            env -= ((env - 1) >> 8) + 1;
            rate = ((s.adsr1 >> 3) & 0x0E) | 0x10;
            break;
        case EnvMode::sustain:
            env -= ((env - 1) >> 8) + 1;
            rate = adsr2 & 0x1F;
            break;
        default: break;
        }
    } else {
        const std::uint8_t gain = s.regs[v * 0x10 + 7];
        sustain = gain;
        if (gain & 0x80) {
            rate = gain & 0x1F;
            switch (gain & 0x60) {
            case 0x00: env -= 0x20; break;                                         // linear abwärts
            case 0x20: env -= ((env - 1) >> 8) + 1; break;                         // exponentiell abwärts
            case 0x40: env += 0x20; break;                                         // linear aufwärts
            case 0x60: env += static_cast<std::uint16_t>(vc.prev_env) < 0x600 ? 0x20 : 0x08; break;  // geknickt
            default: break;
            }
        } else {
            env = static_cast<std::int32_t>(gain) << 4;  // direkt
            rate = 31;
        }
    }
    if (vc.env_mode == EnvMode::decay && (env >> 8) == (sustain >> 5)) vc.env_mode = EnvMode::sustain;
    vc.prev_env = env;
    if (env < 0 || env > 0x7FF) {
        env = env < 0 ? 0 : 0x7FF;
        if (vc.env_mode == EnvMode::attack) vc.env_mode = EnvMode::decay;
    }
    if (counter_poll(static_cast<std::uint32_t>(rate))) vc.env = env;
}

void Dsp::v1(int v) {
    s.sample_address = static_cast<std::uint16_t>((s.dir << 8) + (s.source << 2));
    s.source = s.regs[v * 0x10 + 4];
}

void Dsp::v2(int v) {
    std::uint32_t a = s.sample_address;
    if (!s.voice[v].key_on_delay) a += 2;
    s.brr_next_address = static_cast<std::uint16_t>(ram(a) | (ram(a + 1) << 8));
    s.adsr1 = s.regs[v * 0x10 + 5];
    s.pitch = s.regs[v * 0x10 + 2];
}

void Dsp::v3a(int v) { s.pitch |= (s.regs[v * 0x10 + 3] & 0x3F) << 8; }

void Dsp::v3b(int v) {
    const Voice& vc = s.voice[v];
    s.brr_header = ram(vc.brr_address);
    s.brr_data = ram(static_cast<std::uint32_t>(vc.brr_address) + vc.brr_offset);
}

void Dsp::v3c(int v) {
    Voice& vc = s.voice[v];
    const std::uint8_t bit = static_cast<std::uint8_t>(1 << v);
    if (s.pmon & bit) s.pitch += ((s.voice_output >> 5) * s.pitch) >> 10;
    if (vc.key_on_delay) {
        if (vc.key_on_delay == 5) {
            vc.brr_address = s.brr_next_address;
            vc.brr_offset = 1;
            vc.buffer_pos = 0;
            s.brr_header = 0;  // Kopf wird in diesem Sample ignoriert
        }
        vc.env = 0;
        vc.prev_env = 0;
        --vc.key_on_delay;
        vc.interp_pos = (vc.key_on_delay & 3) ? 0x4000 : 0;
        s.pitch = 0;
    }
    // Gauß-Interpolation
    const std::uint8_t pos = static_cast<std::uint8_t>((vc.interp_pos >> 12) + vc.buffer_pos);
    const std::uint8_t off = static_cast<std::uint8_t>((vc.interp_pos >> 4) & 0xFF);
    std::int32_t out = static_cast<std::int16_t>(
        ((kGauss[255 - off] * static_cast<std::int32_t>(vc.buffer[pos % 12])) >> 11) +
        ((kGauss[511 - off] * static_cast<std::int32_t>(vc.buffer[(pos + 1) % 12])) >> 11) +
        ((kGauss[256 + off] * static_cast<std::int32_t>(vc.buffer[(pos + 2) % 12])) >> 11));
    out += (kGauss[off] * static_cast<std::int32_t>(vc.buffer[(pos + 3) % 12])) >> 11;
    out = clamp16(out) & ~1;
    if (s.noise_on & bit) out = static_cast<std::int16_t>(static_cast<std::uint16_t>(s.noise_lfsr * 2));
    s.voice_output = ((out * vc.env) >> 11) & ~1;
    vc.env_out = static_cast<std::uint8_t>(vc.env >> 4);
    // sofortige Stille durch Soft-Reset oder BRR-Ende ohne Schleife
    if ((s.regs[kFlg] & 0x80) || (s.brr_header & 3) == 1) {
        vc.env_mode = EnvMode::release;
        vc.env = 0;
    }
    if (s.every_other_sample) {
        if (s.key_off & bit) vc.env_mode = EnvMode::release;
        if (s.key_on & bit) {
            vc.key_on_delay = 5;
            vc.env_mode = EnvMode::attack;
        }
    }
    if (!vc.key_on_delay) envelope_run(v);
}

void Dsp::v4(int v) {
    Voice& vc = s.voice[v];
    s.looped = 0;
    if (vc.interp_pos >= 0x4000) {
        brr_decode(v);
        vc.brr_offset = static_cast<std::uint16_t>(vc.brr_offset + 2);
        if (vc.brr_offset >= 9) {
            vc.brr_address = static_cast<std::uint16_t>(vc.brr_address + 9);
            if (s.brr_header & 1) {
                vc.brr_address = s.brr_next_address;
                s.looped = static_cast<std::uint8_t>(1 << v);
            }
            vc.brr_offset = 1;
        }
    }
    vc.interp_pos = (vc.interp_pos & 0x3FFF) + s.pitch;
    if (vc.interp_pos > 0x7FFF) vc.interp_pos = 0x7FFF;
    voice_output(v, 0);
}

void Dsp::v5(int v) {
    voice_output(v, 1);
    std::uint8_t end = static_cast<std::uint8_t>(s.regs[kEndx] | s.looped);
    if (s.voice[v].key_on_delay == 5) end = static_cast<std::uint8_t>(end & ~(1 << v));
    s.voice_end_buffer = end;
}

void Dsp::v6(int) { s.out_reg_buffer = static_cast<std::uint8_t>(s.voice_output >> 8); }

void Dsp::v7(int v) {
    s.regs[kEndx] = s.voice_end_buffer;
    s.env_reg_buffer = s.voice[v].env_out;
}

void Dsp::v8(int v) { s.regs[v * 0x10 + 9] = s.out_reg_buffer; }

void Dsp::v9(int v) { s.regs[v * 0x10 + 8] = s.env_reg_buffer; }

void Dsp::echo22() {
    s.echo_history_pos = static_cast<std::uint8_t>((s.echo_history_pos + 1) & 7);
    s.echo_pointer = static_cast<std::uint16_t>((s.esa << 8) + s.echo_offset);
    const std::int16_t smp = static_cast<std::int16_t>(ram(s.echo_pointer) | (ram(s.echo_pointer + 1u) << 8));
    s.echo_history[s.echo_history_pos][0] = static_cast<std::int16_t>(smp >> 1);
    s.echo_in[0] = fir(0, 0);
    s.echo_in[1] = fir(0, 1);
}

void Dsp::echo23() {
    const std::int16_t smp =
        static_cast<std::int16_t>(ram(s.echo_pointer + 2u) | (ram(s.echo_pointer + 3u) << 8));
    s.echo_history[s.echo_history_pos][1] = static_cast<std::int16_t>(smp >> 1);
    s.echo_in[0] += fir(1, 0) + fir(2, 0);
    s.echo_in[1] += fir(1, 1) + fir(2, 1);
}

void Dsp::echo24() {
    s.echo_in[0] += fir(3, 0) + fir(4, 0) + fir(5, 0);
    s.echo_in[1] += fir(3, 1) + fir(4, 1) + fir(5, 1);
}

void Dsp::echo25() {
    std::int32_t l = static_cast<std::int16_t>(s.echo_in[0] + fir(6, 0));
    std::int32_t r = static_cast<std::int16_t>(s.echo_in[1] + fir(6, 1));
    l += static_cast<std::int16_t>(fir(7, 0));
    r += static_cast<std::int16_t>(fir(7, 1));
    s.echo_in[0] = clamp16(l) & ~1;
    s.echo_in[1] = clamp16(r) & ~1;
}

void Dsp::echo26() {
    s.out_samples[0] = clamp16(((s.out_samples[0] * static_cast<std::int8_t>(s.regs[kMVolL])) >> 7) +
                               ((s.echo_in[0] * static_cast<std::int8_t>(s.regs[kEVolL])) >> 7));
    const std::int32_t l =
        s.echo_out[0] + static_cast<std::int16_t>((s.echo_in[0] * static_cast<std::int8_t>(s.regs[kEfb])) >> 7);
    const std::int32_t r =
        s.echo_out[1] + static_cast<std::int16_t>((s.echo_in[1] * static_cast<std::int8_t>(s.regs[kEfb])) >> 7);
    s.echo_out[0] = clamp16(l) & ~1;
    s.echo_out[1] = clamp16(r) & ~1;
}

void Dsp::echo27() {
    s.out_samples[1] = clamp16(((s.out_samples[1] * static_cast<std::int8_t>(s.regs[kMVolR])) >> 7) +
                               ((s.echo_in[1] * static_cast<std::int8_t>(s.regs[kEVolR])) >> 7));
    if (s.regs[kFlg] & 0x40) {
        out_l_ = 0;
        out_r_ = 0;
    } else {
        out_l_ = static_cast<std::int16_t>(s.out_samples[0]);
        out_r_ = static_cast<std::int16_t>(s.out_samples[1]);
    }
    sample_ready_ = true;
    s.out_samples[0] = 0;
    s.out_samples[1] = 0;
}

void Dsp::echo28() { s.echo_enabled = (s.regs[kFlg] & 0x20) == 0; }

void Dsp::echo29() {
    if (s.echo_offset == 0) s.echo_length = static_cast<std::uint16_t>((s.regs[kEdl] & 0x0F) << 11);
    s.echo_offset = static_cast<std::uint16_t>(s.echo_offset + 4);
    if (s.echo_offset >= s.echo_length) s.echo_offset = 0;
    if (s.echo_enabled) {
        ram_[s.echo_pointer] = static_cast<std::uint8_t>(s.echo_out[0]);
        ram_[static_cast<std::uint16_t>(s.echo_pointer + 1)] = static_cast<std::uint8_t>(s.echo_out[0] >> 8);
    }
    s.echo_out[0] = 0;
    s.esa = s.regs[kEsa];
    s.echo_enabled = (s.regs[kFlg] & 0x20) == 0;
}

void Dsp::echo30() {
    if (s.echo_enabled) {
        ram_[static_cast<std::uint16_t>(s.echo_pointer + 2)] = static_cast<std::uint8_t>(s.echo_out[1]);
        ram_[static_cast<std::uint16_t>(s.echo_pointer + 3)] = static_cast<std::uint8_t>(s.echo_out[1] >> 8);
    }
    s.echo_out[1] = 0;
}

void Dsp::step() {
    const std::uint8_t st = s.step;
    s.step = static_cast<std::uint8_t>((s.step + 1) & 0x1F);
    switch (st) {
    case 0: v5(0); v2(1); break;
    case 1: v6(0); v3(1); break;
    case 2: v7(0); v4(1); v1(3); break;
    case 3: v8(0); v5(1); v2(2); break;
    case 4: v9(0); v6(1); v3(2); break;
    case 5: v7(1); v4(2); v1(4); break;
    case 6: v8(1); v5(2); v2(3); break;
    case 7: v9(1); v6(2); v3(3); break;
    case 8: v7(2); v4(3); v1(5); break;
    case 9: v8(2); v5(3); v2(4); break;
    case 10: v9(2); v6(3); v3(4); break;
    case 11: v7(3); v4(4); v1(6); break;
    case 12: v8(3); v5(4); v2(5); break;
    case 13: v9(3); v6(4); v3(5); break;
    case 14: v7(4); v4(5); v1(7); break;
    case 15: v8(4); v5(5); v2(6); break;
    case 16: v9(4); v6(5); v3(6); break;
    case 17: v1(0); v7(5); v4(6); break;
    case 18: v8(5); v5(6); v2(7); break;
    case 19: v9(5); v6(6); v3(7); break;
    case 20: v1(1); v7(6); v4(7); break;
    case 21: v8(6); v5(7); v2(0); break;
    case 22: v3a(0); v9(6); v6(7); echo22(); break;
    case 23: v7(7); echo23(); break;
    case 24: v8(7); echo24(); break;
    case 25: v3b(0); v9(7); echo25(); break;
    case 26: echo26(); break;
    case 27:
        s.pmon = static_cast<std::uint8_t>(s.regs[kPmon] & 0xFE);  // Stimme 0 kennt keine Modulation
        echo27();
        break;
    case 28:
        s.dir = s.regs[kDir];
        s.noise_on = s.regs[kNon];
        s.echo_on = s.regs[kEon];
        echo28();
        break;
    case 29:
        s.every_other_sample ^= 1;
        if (s.every_other_sample) s.new_key_on = static_cast<std::uint8_t>(s.new_key_on & ~s.key_on);
        echo29();
        break;
    case 30:
        if (s.every_other_sample) {
            s.key_on = s.new_key_on;
            s.key_off = s.regs[kKoff];
        }
        s.counter = s.counter == 0 ? 0x77FF : static_cast<std::uint16_t>(s.counter - 1);
        if (counter_poll(s.regs[kFlg] & 0x1F)) {
            const std::int32_t bit = ((s.noise_lfsr << 14) ^ (s.noise_lfsr << 13)) & 0x4000;
            s.noise_lfsr = bit ^ (s.noise_lfsr >> 1);
        }
        v3c(0);
        echo30();
        break;
    case 31: v4(0); v1(2); break;
    default: break;
    }
}

}  // namespace snes_dsp
