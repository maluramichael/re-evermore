"""Zählt, welche Skriptbefehle, Flüge und Alchemie-Aufrufe die Engine je Karte noch nicht kann (docs/plan/restumfang.md).

    uv run --no-project python -I tools/build.py --filter field_play_lists_its_opcodes     (schreibt .local/bin/opcodes.txt)
    uv run --no-project tools/restumfang.py <Europa-ROM> [Pfad zu secret-of-evermore-re]

Statisch: Start- und Zonenskripte aller 127 Karten samt allem, was sie aufrufen. Die Ausgabe enthält nur Zahlen.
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
OURS = {int(x) for x in (ROOT / ".local/bin/opcodes.txt").read_text().split()}
res = script.Resolver()
SPELL, SCREEN, FLY, WARP = {0x9E, 0xAC}, 0x63, 0x99, 0x22


def r16(a):
    return script._r16(d, a)


def packed(at):
    """Gepackter 24-Bit-Zeiger an der SNES-Adresse at -> Skriptadresse."""
    return script.script2rom(script._r24(d, at), SCRIPTS)


def relative(op_addr, off):  # engine/script/vm.cpp, call_relative
    bank = (op_addr >> 16) - 0x93
    total = ((op_addr & 0x7FFF) | (0x8000 if bank & 1 else 0)) + off
    hi = ((bank >> 1) + 0xFFFF + (1 if total > 0xFFFF else 0)) & 0xFF
    return script.script2rom(hi << 16 | (total & 0xFFFF), SCRIPTS)


def target(i):
    """Skript, das der Befehl startet oder einer Figur anhängt, sonst None."""
    op, a, end = i.opcode, i.addr, i.addr + i.length
    if op in (0x07, 0x29, 0xB4):
        return packed(end - 3)
    if op in (0xA3, 0xB0):  # Eintrag der Unterskripttabelle
        n = d[script.file_off(end - 1)]
        return packed(0x938000 + ((n * 3 + r16(0x938008) + r16(0x938000)) & 0xFFFF))
    if op in (0xA4, 0xB1, 0x3D, 0x3F):  # Nummer in der globalen Tabelle
        sid = r16(end - 2)
        return None if sid in (0, 0xFFFF) else script.resolve_scriptid(rom, sid)
    if op in (0xA5, 0xB2):
        return relative(a, 0xFF00 | d[script.file_off(end - 1)])
    if op in (0xA6, 0xB3):
        return relative(a, r16(end - 2))
    return None


walked = {}


def scan(mapid):
    """Alle Befehle, die von der Karte aus erreichbar sind: {Adresse: Instr}, dazu kaputte Skripte."""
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
# Der gebaute Abschnitt in Spielreihenfolge: Vorspann, Labor, Dschungel, Raptoren (Karte je Prüfpunkt des Orakels),
# Hütte und Dorf (tests/playthrough/08 und 09). Danach genähert: Breitensuche über CHANGE_MAP ab dem Dorf.
SLICE = [49, 2, 50, 3, 70, 56, 92, 81, 37]
order, dist = list(SLICE), dict.fromkeys(SLICE, 0)
queue = deque(reversed(SLICE[5:]))  # nur Karten nach dem Flug: die Sprünge des Labors gehören nicht zum Weg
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
                 sum(ops[o] for o in SPELL), ops[SCREEN], new, broken))
all_instr = {}
for found, _ in per_map.values():
    all_instr.update(found)
total = Counter(i.opcode for i in all_instr.values())
missing = sorted((o for o in total if o not in OURS), key=lambda o: -total[o])

out = ["## Fehlende Befehle", "", "| Befehl | Name | Stellen | Karten | zuerst auf Karte |", "|---|---|---|---|---|"]
for o in missing:
    out.append(f"| `${o:02X}` | {script.OPNAMES.get(o, '?')} | {total[o]} | {missing_maps[o]} | {first_seen[o]} |")
out += ["", "## Je Karte, in Spielreihenfolge", "",
        "| Karte | Abstand | Befehle | fehlend (Stellen/Arten) | Flüge | Zauber | Alchemie-Schirm | neu hier |",
        "|---|---|---|---|---|---|---|---|"]
for m, name, dd, n, sites, kinds, fly, spell, screen, new, broken in rows:
    out.append(f"| {m} {name} | {'-' if dd is None else dd} | {n} | {sites}/{kinds} | {fly} | {spell} | {screen} | "
               + " ".join(f"`${o:02X}`" for o in new) + " |")
(ROOT / ".local/restumfang-tabellen.md").write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"Befehle erreichbar {len(all_instr)}, verschiedene {len(total)}, davon fehlen {len(missing)} "
      f"an {sum(total[o] for o in missing)} Stellen; Karten ohne Lücke "
      f"{sum(1 for r in rows if r[4] == 0)}/{len(rows)}, erreicht {len(dist)}, "
      f"unsaubere Skripte {sum(r[10] for r in rows)}")
print(" ".join(f"{o:02X}={script.OPNAMES.get(o,'?')}:{total[o]}" for o in missing))
fly = [i for i in all_instr.values() if i.opcode == FLY]
kinds = Counter(script.parse_sub(d, f.addr + 1)[2] for f in fly)
print("Flugarten:", dict(kinds))
