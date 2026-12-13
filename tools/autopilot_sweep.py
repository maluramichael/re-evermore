"""Spielt die Autopilot-Route mit verschobenem Takt und meldet, was nicht durchläuft.

    uv run --no-project tools/autopilot_sweep.py [--lang english,german] [--offsets 0-45] [--from 5] [--to 5]

--from n (1 = ganzer Lauf): bis vor Abschnitt n wird einmal gespielt, der Stand im Speicher gemerkt und von dort
je Verschiebung weitergespielt (-autopilot-shift), --to m endet nach Abschnitt m. Die Verschiebungen sind Leerbilder
am Einstieg. Ausgabe: Zusammenfassung und je roter Verschiebung eine Zeile, die Protokolle liegen unter
.local/sweep/<tag>/. Exitcode 1, sobald etwas rot ist.
"""

import argparse
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
TIMEOUT = 900  # s je Prozess


def run(base, lang, chunk, section, last):
    log = base / f"{lang}-{chunk[0]}.log"
    spec = f"{section}:{chunk[0]}-{chunk[-1]}" + (f":{last}" if last else "")
    rom = REPO / ".local/roms/Secret of Evermore (Europe).sfc"
    args = [str(REPO / ".local/bin/evermore.exe"), "-rom", str(rom), "-autopilot", str(REPO / "tests/playthrough"),
            "-autopilot-shift", spec, "-godmode", "on", "-lang", lang]
    # In eine Datei, nicht in eine Pipe: die GUI-Anwendung schreibt ihr Protokoll sonst nicht.
    with open(log, "wb") as out:
        try:
            code = subprocess.run(args, stdout=out, stderr=out, timeout=TIMEOUT, stdin=subprocess.DEVNULL).returncode
        except subprocess.TimeoutExpired:
            code = 124
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    red = [f"{lang} {line.removeprefix('Autopilot: ')}" for line in lines if " rot: " in line]
    if code and not red:  # schon vor dem Einstieg gescheitert, Zeitlimit oder Absturz
        why = next((l for l in lines if "nicht erreicht" in l or "hält an" in l), lines[-1] if lines else "")
        red = [f"{lang} +{n}: Exit {code} {why}" for n in chunk]
    return red


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--lang", default="english,german")
    p.add_argument("--offsets", default="0-45")
    p.add_argument("--from", dest="section", type=int, default=1)
    p.add_argument("--to", type=int, default=0)
    p.add_argument("--jobs", type=int, default=8)
    p.add_argument("--tag", default="now")
    a = p.parse_args()
    first, _, last = a.offsets.partition("-")
    offsets = list(range(int(first), int(last or first) + 1))
    base = REPO / ".local/sweep" / a.tag
    base.mkdir(parents=True, exist_ok=True)
    languages = a.lang.split(",")
    size = -(-len(offsets) * len(languages) // a.jobs)  # aufgerundet
    jobs = [(base, lang, offsets[i:i + size], a.section, a.to)
            for lang in languages for i in range(0, len(offsets), size)]
    with ThreadPoolExecutor(a.jobs) as pool:
        red = [line for lines in pool.map(lambda j: run(*j), jobs) for line in lines]
    total = len(offsets) * len(languages)
    print(f"{total - len(red)}/{total} grün ab Abschnitt {a.section}" + (f" bis {a.to}" if a.to else ""))
    for line in red[:25]:
        print("  " + line[:170])
    return 1 if red else 0


if __name__ == "__main__":
    sys.exit(main())
