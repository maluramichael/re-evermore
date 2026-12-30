"""Run single routines of the original in a small 65816 interpreter, as a reference where no recording exists.

    uv run --no-project python tools/oracle/rom_run.py <europe-rom.sfc> throws|messages|cycles

Needs the secret-of-evermore-re checkout next to this repository (its opcode table), or SOE_REPO. Prints the numbers
tests/test_throws.cpp and tests/test_color_cycles.cpp (cycles) expect. No interrupts, no timing; of the hardware only the multiplier and the divider. An
opcode or mode the routines do not use raises an error instead of being guessed.
"""
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOE = Path(os.environ.get("SOE_REPO") or ROOT.parent / "secret-of-evermore-re")
sys.path.insert(0, str(SOE / "tools"))
from text_disasm import decode  # noqa: E402

RETURN = 0x00FFFF  # the address a finished routine returns to
READS = {"LDA", "LDX", "LDY", "ADC", "SBC", "AND", "ORA", "EOR", "CMP", "CPX", "CPY", "BIT"}
CHANGES = {"ASL", "LSR", "ROL", "ROR", "INC", "DEC", "TSB", "TRB"}


class Cpu:
    def __init__(self, rom: bytes):
        self.rom, self.ram = rom, bytearray(0x20000)
        self.a = self.x = self.y = self.d = self.db = 0
        self.s = 0x1FFF
        self.m8 = self.x8 = False
        self.c = self.z = self.n = self.v = self.dec = 0
        self.io = {}

    # memory
    def read8(self, at: int) -> int:
        bank, low = at >> 16 & 0xFF, at & 0xFFFF
        if bank in (0x7E, 0x7F):
            return self.ram[at & 0x1FFFF]
        if bank & 0x40 == 0 and low < 0x2000:
            return self.ram[low]
        if bank & 0x40 == 0 and low < 0x8000:
            return self.io[low]
        return self.rom[at & 0x3FFFFF]

    def write8(self, at: int, v: int):
        bank, low = at >> 16 & 0xFF, at & 0xFFFF
        if bank in (0x7E, 0x7F):
            self.ram[at & 0x1FFFF] = v
        elif bank & 0x40 == 0 and low < 0x2000:
            self.ram[low] = v
        elif bank & 0x40 == 0 and 0x4202 <= low <= 0x4206:
            self.io[low] = v
            if low == 0x4203:
                self.result(0x4216, self.io[0x4202] * v)
            if low == 0x4206:
                n = self.io[0x4204] | self.io[0x4205] << 8
                self.result(0x4214, n // v if v else 0xFFFF)
                self.result(0x4216, n % v if v else n)
        else:
            raise NotImplementedError(f"write ${at:06X}")

    def result(self, at: int, v: int):
        self.io[at], self.io[at + 1] = v & 0xFF, v >> 8

    def read(self, at: int, size: int) -> int:
        return sum(self.read8(at + i) << 8 * i for i in range(size))

    def write(self, at: int, v: int, size: int):
        for i in range(size):
            self.write8(at + i, v >> 8 * i & 0xFF)

    def r16(self, at: int) -> int:
        return self.read(0x7E0000 + at, 2)

    def w16(self, at: int, v: int):
        self.write(0x7E0000 + at, v & 0xFFFF, 2)

    def push(self, v: int, size: int):
        for i in reversed(range(size)):
            self.write8(self.s, v >> 8 * i & 0xFF)
            self.s -= 1

    def pull(self, size: int) -> int:
        self.s += size
        return self.read(self.s - size + 1, size)

    # flags
    def nz(self, v: int, size: int) -> int:
        v &= (1 << 8 * size) - 1
        self.z, self.n = int(v == 0), v >> 8 * size - 1
        return v

    def flags(self) -> int:
        return self.n << 7 | self.v << 6 | self.m8 << 5 | self.x8 << 4 | self.dec << 3 | self.z << 1 | self.c

    def set_flags(self, p: int):
        self.n, self.v, self.dec, self.z, self.c = p >> 7 & 1, p >> 6 & 1, p >> 3 & 1, p >> 1 & 1, p & 1
        self.m8, self.x8 = bool(p & 0x20), bool(p & 0x10)
        self.narrow()

    def narrow(self):
        if self.x8:
            self.x, self.y = self.x & 0xFF, self.y & 0xFF

    def address(self, mode: str, v: int, pc: int) -> int:
        d, bank = self.d, self.db << 16
        pointer = (d + v) & 0xFFFF if v is not None else 0
        return {
            "dp": lambda: pointer, "dpx": lambda: (d + v + self.x) & 0xFFFF, "dpy": lambda: (d + v + self.y) & 0xFFFF,
            "dpi": lambda: bank | self.read(pointer, 2), "dpil": lambda: self.read(pointer, 3),
            "dpiy": lambda: (bank | self.read(pointer, 2)) + self.y, "dpily": lambda: self.read(pointer, 3) + self.y,
            "abs": lambda: bank | v, "absx": lambda: (bank | v) + self.x, "absy": lambda: (bank | v) + self.y,
            "absl": lambda: v, "abslx": lambda: v + self.x, "sr": lambda: self.s + v,
        }[mode]()

    def add(self, v: int, size: int):
        top = 1 << 8 * size
        a = self.a & top - 1
        if self.dec:
            total, carry = 0, self.c
            for shift in range(0, 8 * size, 4):
                digit = (a >> shift & 15) + (v >> shift & 15) + carry
                carry = int(digit > 9)
                total |= (digit - 10 * carry & 15) << shift
            self.c = carry
        else:
            total = a + v + self.c
            self.c = int(total >= top)
        self.v = (~(a ^ v) & (a ^ total)) >> 8 * size - 1 & 1
        self.set_a(self.nz(total, size), size)

    def set_a(self, v: int, size: int):
        self.a = v if size == 2 else self.a & 0xFF00 | v

    def change(self, mn: str, v: int, size: int) -> int:
        top = 8 * size - 1
        if mn in ("TSB", "TRB"):
            a = self.a & (1 << 8 * size) - 1
            self.z = int(v & a == 0)
            return v | a if mn == "TSB" else v & ~a
        if mn in ("ASL", "ROL"):
            r, self.c = v << 1 | (self.c if mn == "ROL" else 0), v >> top & 1
        elif mn in ("LSR", "ROR"):
            r, self.c = v >> 1 | (self.c << top if mn == "ROR" else 0), v & 1
        else:
            r = v + (1 if mn == "INC" else -1)
        return self.nz(r, size)

    def call(self, start: int, *, stop: int = 0, limit: int = 200000):
        """Runs a routine until its RTL, or until it reaches stop."""
        self.push(RETURN, 3)
        pc = start
        for _ in range(limit):
            pc = self.step(pc)
            if pc in (RETURN + 1 & 0xFFFF, stop):
                return
        raise RuntimeError(f"no end, at ${pc:06X}")

    def step(self, pc: int) -> int:
        length, mn, mode, v, m8, x8 = decode(self.rom, pc, self.m8, self.x8)
        bank, after = pc & 0xFF0000, pc + length
        m, i = 1 if self.m8 else 2, 1 if self.x8 else 2
        index = mn in ("LDX", "LDY", "CPX", "CPY", "STX", "STY")
        size = i if index else m
        if mode == "rel":
            target = bank | (after + (v ^ 0x80) - 0x80) & 0xFFFF
            taken = {"BRA": 1, "BEQ": self.z, "BNE": not self.z, "BMI": self.n, "BPL": not self.n, "BCS": self.c,
                     "BCC": not self.c, "BVS": self.v, "BVC": not self.v}[mn]
            return target if taken else after
        if mn in READS:
            w = v if mode.startswith("imm") else self.read(self.address(mode, v, pc), size)
            mask = (1 << 8 * size) - 1
            if mn == "LDA":
                self.set_a(self.nz(w, m), m)
            elif mn == "LDX":
                self.x = self.nz(w, i)
            elif mn == "LDY":
                self.y = self.nz(w, i)
            elif mn in ("AND", "ORA", "EOR"):
                a = self.a & mask
                self.set_a(self.nz({"AND": a & w, "ORA": a | w, "EOR": a ^ w}[mn], m), m)
            elif mn == "ADC":
                self.add(w, m)
            elif mn == "SBC":
                if self.dec:
                    raise NotImplementedError("decimal SBC")
                self.add(w ^ mask, m)
            elif mn == "BIT":
                self.z = int(self.a & w & mask == 0)
                if not mode.startswith("imm"):
                    self.n, self.v = w >> 8 * m - 1, w >> 8 * m - 2 & 1
            else:
                r = {"CMP": self.a, "CPX": self.x, "CPY": self.y}[mn] & mask
                self.c = int(r >= w)
                self.nz(r - w, size)
            return after
        if mn in ("STA", "STX", "STY", "STZ"):
            self.write(self.address(mode, v, pc), {"STA": self.a, "STX": self.x, "STY": self.y, "STZ": 0}[mn], size)
            return after
        if mn in CHANGES:
            if mode == "imp":
                self.set_a(self.change(mn, self.a & (1 << 8 * m) - 1, m), m)
            else:
                at = self.address(mode, v, pc)
                self.write(at, self.change(mn, self.read(at, m), m), m)
            return after
        if mn == "JSL":
            self.push(after - 1, 3)
            return v
        if mn == "JSR":
            self.push(after - 1 & 0xFFFF, 2)
            return bank | (v if mode == "abs" else self.read(bank | v + self.x & 0xFFFF, 2))
        if mn in ("JMP", "JML"):
            return {"abs": lambda: bank | v, "absl": lambda: v,
                    "absix": lambda: bank | self.read(bank | v + self.x & 0xFFFF, 2)}[mode]()
        if mn == "RTL":
            at = self.pull(3)
            return at & 0xFF0000 | at + 1 & 0xFFFF
        if mn == "RTS":
            return bank | self.pull(2) + 1 & 0xFFFF
        self.implied(mn, v, pc, m, i, m8, x8)
        return after

    def implied(self, mn, v, pc, m, i, m8, x8):
        if mn in ("REP", "SEP"):
            p = self.flags()
            self.set_flags(p & ~v if mn == "REP" else p | v)
        elif mn in ("CLC", "SEC"):
            self.c = int(mn == "SEC")
        elif mn in ("CLD", "SED"):
            self.dec = int(mn == "SED")
        elif mn in ("INX", "DEX"):
            self.x = self.nz(self.x + (1 if mn == "INX" else -1), i)
        elif mn in ("INY", "DEY"):
            self.y = self.nz(self.y + (1 if mn == "INY" else -1), i)
        elif mn in ("TAX", "TYX"):
            self.x = self.nz(self.a if mn == "TAX" else self.y, i)
        elif mn in ("TAY", "TXY"):
            self.y = self.nz(self.a if mn == "TAY" else self.x, i)
        elif mn in ("TXA", "TYA"):
            self.set_a(self.nz(self.x if mn == "TXA" else self.y, m), m)
        elif mn == "TDC":
            self.a = self.nz(self.d, 2)
        elif mn == "XBA":
            self.a = self.a >> 8 | (self.a & 0xFF) << 8
            self.nz(self.a, 1)
        elif mn in ("PHA", "PHX", "PHY"):
            self.push({"PHA": self.a, "PHX": self.x, "PHY": self.y}[mn], m if mn == "PHA" else i)
        elif mn == "PLA":
            self.set_a(self.nz(self.pull(m), m), m)
        elif mn == "PLX":
            self.x = self.nz(self.pull(i), i)
        elif mn == "PLY":
            self.y = self.nz(self.pull(i), i)
        elif mn == "PHB":
            self.push(self.db, 1)
        elif mn == "PLB":
            self.db = self.nz(self.pull(1), 1)
        elif mn == "PHK":
            self.push(pc >> 16, 1)
        elif mn == "PHP":
            self.push(self.flags(), 1)
        elif mn == "PLP":
            self.set_flags(self.pull(1))
        elif mn == "PEA":
            self.push(v, 2)
        elif mn == "PEI":
            self.push(self.read(self.d + v & 0xFFFF, 2), 2)
        elif mn != "NOP":
            raise NotImplementedError(f"{mn} at ${pc:06X}")


# Thrown projectiles: launch ($90DCC7) and flight ($90DE81) of one record, no figure in the chain.
SLOTS, SLOT_SIZE, SLOTS_END, OWNER = 0x6387, 0x2C, 0x64E7, 0x3DE5
STRAIGHT, AIMED = (0xD9E1, 0xD9F9, 0xDA11), 0xDA59
TARGETS = ((0x260, 0x1D0), (0x210, 0x180), (0x1F0, 0x190), (0x180, 0x1F8), (0x1C0, 0x230), (0x1F8, 0x290), (0x240, 0x240),
           (0x200, 0x200))


def throw(rom: bytes, record: int, facing: int, target: tuple[int, int]):
    cpu = Cpu(rom)
    cpu.db = 0x7E
    for slot in range(SLOTS, SLOTS_END, SLOT_SIZE):
        cpu.w16(slot + 0x10, 0)
    cpu.w16(0x0EC4, SLOTS)
    boy = 0x4E89
    cpu.w16(0x0F44, boy)
    cpu.w16(boy + 0x1A, target[0])
    cpu.w16(boy + 0x1C, target[1])
    cpu.w16(OWNER + 0x22, facing)
    cpu.w16(OWNER + 0x60, 0x8000)
    cpu.w16(0x4C, OWNER)
    cpu.w16(0x06, record)
    cpu.w16(0x46, 0x200)
    cpu.w16(0x48, 0x200)
    cpu.w16(0x4A, 0)
    cpu.call(0x90DCC7)
    slot = SLOTS
    speed = cpu.r16(slot + 0x20), cpu.r16(slot + 0x22)
    ticks = peak = 0
    last = 0, 0
    while cpu.r16(slot + 0x10):
        cpu.call(0x90DE81)
        ticks += 1
        peak = max(peak, cpu.r16(slot + 0x18))
        last = cpu.r16(slot + 0x14), cpu.r16(slot + 0x16)
    return (record, facing, *speed, ticks, peak, *last, cpu.r16(slot + 0x28), cpu.r16(slot + 0x2A))


def text(cpu: Cpu, at: int) -> str:
    end = cpu.ram.index(0, at)
    return cpu.ram[at:end].decode("latin-1")


def message(rom: bytes, routine: int, words: dict, *, tail: int = 0, ring: int = 0x3074, stop: int = 0):
    cpu = Cpu(rom)
    cpu.db = 0x7E
    cpu.w16(0x0B57, ring)
    cpu.w16(0x0B31, tail)
    for at, v in words.items():
        cpu.w16(at, v)
    cpu.ram[0x2210:0x2215] = b"Boy1\0"
    cpu.ram[0x2234:0x2239] = b"Dog2\0"
    cpu.call(routine, stop=stop)
    entry = 0x0DFD + tail
    pointer = cpu.r16(entry) | cpu.ram[entry + 2] << 16
    return (f"{pointer:06X}", text(cpu, pointer & 0xFFFF), f"tail {cpu.r16(0x0B31):02X}", f"ring {cpu.r16(0x0B57):04X}",
            f"0A52 {cpu.r16(0x0A52):04X} 0A9C {cpu.r16(0x0A9C):04X}")


# Script command $B6 (color cycle) with its four operands as script bytes, then passes of the cycles ($90D582).
CYCLE_FIELDS = (0x1374, 0x1394, 0x13B4, 0x13D4, 0x13F4)  # first color, a, b, speed, counter


def start_cycle(cpu: Cpu, operands: str):
    script, end = 0x7F0000, 0xEFFF  # the handler returns with RTS to the script runner in its own bank
    for i, byte in enumerate(bytes.fromhex(operands)):
        cpu.write8(script + i, byte)
    cpu.db = 0x7E
    cpu.w16(0x82, script & 0xFFFF)
    cpu.w16(0x84, script >> 16)
    cpu.push(end, 2)
    pc = 0x8CEC5E
    while pc != 0x8C0000 + end + 1:
        pc = cpu.step(pc)
    if cpu.r16(0x82) != len(bytes.fromhex(operands)):
        raise RuntimeError("the command did not read all operands")


def cycles(cpu: Cpu) -> dict:
    places = {x: [cpu.ram[at + x] for at in CYCLE_FIELDS] for x in range(32)}
    return {x: fields for x, fields in places.items() if any(fields)}


def color_cycles(rom: bytes):
    cpu = Cpu(rom)
    cpu.w16(0x23CB, 0x20)
    start_cycle(cpu, "bab1bfb0")  # as the script of map 37: row 10, colors 1 to 15, speed 0
    print(cycles(cpu), f"row palette {cpu.r16(0x127A + 2 * 2):04X}",
          [f"{cpu.r16(0x6187 + 2 * (160 + i)):04X}" for i in range(1, 15)])
    cpu = Cpu(rom)
    start_cycle(cpu, "beb1beb5")
    print(cycles(cpu))
    for _ in range(5):
        cpu.call(0x90D582)
    print("after five passes", cycles(cpu))
    cpu = Cpu(rom)
    start_cycle(cpu, "beb1becb")
    print("backward", cycles(cpu))
    cpu = Cpu(rom)
    for operands in ("b3b1b4b5", "b3b8bab6", "b3bcbeb7"):
        start_cycle(cpu, operands)
    print("three on background row 3", cycles(cpu))


def main():
    rom = Path(sys.argv[1]).read_bytes()
    if sys.argv[2] == "throws":
        runs = [(record, facing, TARGETS[0]) for record in STRAIGHT for facing in range(0, 16, 2)]
        for record, facing, to in runs + [(AIMED, 4, to) for to in TARGETS]:
            print("{{0x{:04X}, {}, 0x{:X}, 0x{:X}, 0x{:04X}, 0x{:04X}, {}, {}, 0x{:04X}, 0x{:04X}, 0x{:04X}, {}}},".format(
                record, facing, *to, *throw(rom, record, facing, to)[2:]))
    elif sys.argv[2] == "cycles":
        color_cycles(rom)
    else:
        for weapon in range(2, 0x1A, 2):
            print(weapon, message(rom, 0x8F9714, {0x0ABA: weapon, 0x0ADD + weapon: 0x01FE}))
        print(message(rom, 0x8F9787, {0x0B07: 0x02FE}, tail=0x18, ring=0x3234))
        # $8F8692 onwards: the amount is already in $02.
        for currency in (0, 3, 6, 9):
            print(currency, message(rom, 0x8F8692, {0x02: 12345, 0x04: 0, 0x2348: currency}))
        print(message(rom, 0x8F8344, {0x02: 12, 0x04: 0}, stop=0x8F8380))
        print(message(rom, 0x8F8519, {0x02: 99, 0x04: 0}, stop=0x8F8555))


main()
