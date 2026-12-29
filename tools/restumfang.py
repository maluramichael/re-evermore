"""Counts per map the script commands, flights and alchemy calls the engine lacks (docs/plan/restumfang.md).

    uv run --no-project python -I tools/build.py --filter field_play_lists_its_opcodes     (writes .local/bin/opcodes.txt)
    uv run --no-project tools/restumfang.py <Europe ROM> [path to secret-of-evermore-re] [opcode list]

The test program writes opcodes.txt next to itself: .local/bin/ on Windows, .local/bin-mac/ and .local/bin-linux/.
Static: enter and trigger scripts of all 127 maps with everything they call. The output holds numbers and command
names only. The tables go to .local/restumfang-tabellen.md.
"""
import sys
from collections import Counter, deque
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT.parent / "secret-of-evermore-re"))
from soe import maps, script  # noqa: E402
from soe.rom import Rom  # noqa: E402

rom = Rom(sys.argv[1])
d = rom.data
SCRIPTS = script._consts(rom)["scripts"]
OPCODES = Path(sys.argv[3]) if len(sys.argv) > 3 else ROOT / ".local/bin/opcodes.txt"
OURS = {int(x) for x in OPCODES.read_text().split()}
res = script.Resolver()
SPELL, SCREEN, FLY, WARP = {0x9E, 0xAC}, 0x63, 0x99, 0x22


def r16(a):
    return script._r16(d, a)


def packed(at):
    """Packed 24-bit pointer at the SNES address at -> script address."""
    return script.script2rom(script._r24(d, at), SCRIPTS)


def relative(op_addr, off):  # engine/script/vm.cpp, call_relative
    bank = (op_addr >> 16) - 0x93
    total = ((op_addr & 0x7FFF) | (0x8000 if bank & 1 else 0)) + off
    hi = ((bank >> 1) + 0xFFFF + (1 if total > 0xFFFF else 0)) & 0xFF
    return script.script2rom(hi << 16 | (total & 0xFFFF), SCRIPTS)


def target(i):
    """Script the command starts or attaches to a character, else None."""
    op, a, end = i.opcode, i.addr, i.addr + i.length
    if op in (0x07, 0x29, 0xAF, 0xB4):  # $AF and $B4 carry arguments, the pointer is last
        return packed(end - 3)
    if op in (0xA3, 0xB0):  # entry of the sub-script table
        n = d[script.file_off(end - 1)]
        return packed(0x938000 + ((n * 3 + r16(0x938008) + r16(0x938000)) & 0xFFFF))
    if op in (0xA4, 0xB1, 0x3D, 0x3F):  # number in the global table
        sid = r16(end - 2)
        return None if sid in (0, 0xFFFF) else script.resolve_scriptid(rom, sid)
    if op in (0xA5, 0xB2):
        return relative(a, 0xFF00 | d[script.file_off(end - 1)])
    if op in (0xA6, 0xB3):
        return relative(a, r16(end - 2))
    return None


walked = {}


def scan(mapid):
    """All commands reachable from the map: {address: Instr}, plus the number of broken scripts."""
    todo = [script.enter_script_addr(rom, mapid)]
    todo += [script.resolve_scriptid(rom, t[5]) for t in script._map_triggers(rom, mapid)]
    seen, found, broken = set(), {}, 0
    while todo:
        a = todo.pop()
        if a is None or a in seen or not 0x800000 <= a <= 0xFFFFFF:
            continue
        seen.add(a)
        if a not in walked:
            walked[a] = script.walk(d, a, res)
        ins, clean = walked[a]
        broken += not clean
        for i in ins:
            found[i.addr] = i
            todo.append(target(i))
    return found, broken


per_map = {m: scan(m) for m in range(maps.MAP_COUNT)}
# The built part in game order: opening, lab, jungle, raptors (map per oracle checkpoint), hut and village
# (tests/playthrough/08 and 09). After that approximated: breadth-first search over CHANGE_MAP from the village.
SLICE = [49, 2, 50, 3, 70, 56, 92, 81, 37]
order, dist = list(SLICE), dict.fromkeys(SLICE, 0)
queue = deque(reversed(SLICE[5:]))  # only maps after the flight: the jumps of the lab are not part of the way
while queue:
    m = queue.popleft()
    if m not in order:
        order.append(m)
    for i in sorted(per_map[m][0].values(), key=lambda i: i.addr):
        if i.opcode == WARP:
            t = r16(i.addr + 3) & 0xFF
            if t < maps.MAP_COUNT and t not in dist:
                dist[t] = dist[m] + 1
                queue.append(t)
order += [m for m in range(maps.MAP_COUNT) if m not in order]

missing_sites, missing_maps, done_ops = Counter(), Counter(), set()
rows, first_seen = [], {}
for m in order:
    found, broken = per_map[m]
    ops = Counter(i.opcode for i in found.values())
    miss = {o: n for o, n in ops.items() if o not in OURS}
    for o, n in miss.items():
        first_seen.setdefault(o, m)
        missing_maps[o] += 1
    new = sorted(set(miss) - done_ops)
    done_ops |= set(miss)
    name = res.mapnames.get(str(m), "").strip()
    rows.append((m, name, dist.get(m), len(found), sum(miss.values()), len(miss), ops[FLY],
                 sum(ops[o] for o in SPELL), ops[SCREEN], sorted(miss), new, broken))
all_instr = {}
for found, _ in per_map.values():
    all_instr.update(found)
total = Counter(i.opcode for i in all_instr.values())
missing = sorted((o for o in total if o not in OURS), key=lambda o: -total[o])

def names(ops):
    return " ".join(f"`${o:02X}`" for o in ops)


out = ["## Missing commands", "", "| Command | Name | Sites | Maps | first on map |", "|---|---|---|---|---|"]
for o in missing:
    out.append(f"| `${o:02X}` | {script.OPNAMES.get(o, '?')} | {total[o]} | {missing_maps[o]} | {first_seen[o]} |")
out += ["", "## Per map, in game order", "",
        "| Map | Distance | Commands | missing (sites/kinds) | Flights | Spells | Alchemy screen | new here | missing |",
        "|---|---|---|---|---|---|---|---|---|"]
for m, name, dd, n, sites, kinds, fly, spell, screen, miss, new, broken in rows:
    out.append(f"| {m} {name} | {'-' if dd is None else dd} | {n} | {sites}/{kinds} | {fly} | {spell} | {screen} | "
               f"{names(new)} | {names(miss)} |")
(ROOT / ".local/restumfang-tabellen.md").write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"commands reachable {len(all_instr)}, distinct {len(total)}, of those missing {len(missing)} "
      f"at {sum(total[o] for o in missing)} sites; maps without a gap "
      f"{sum(1 for r in rows if r[4] == 0)}/{len(rows)}, reached {len(dist)}, "
      f"scripts not cleanly decoded {sum(r[11] for r in rows)}")
print(" ".join(f"{o:02X}={script.OPNAMES.get(o,'?')}:{total[o]}" for o in missing))
fly = [i for i in all_instr.values() if i.opcode == FLY]
kinds = Counter(script.parse_sub(d, f.addr + 1)[2] for f in fly)
print("flight kinds:", dict(kinds))
