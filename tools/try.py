"""Tries what was just built: starts evermore.exe at the spot it is about, with a real keyboard (Windows). Without a name
you get the list. The spots are in tools/try.txt, one line per new feature.

    uv run --no-project python -I tools/try.py                        list, then type a number or a name
    uv run --no-project python -I tools/try.py dschungel              starts it
    uv run --no-project python -I tools/try.py kampf --background     unseen (background mode): the window lies outside the
                                                                      screens, a click on the task bar button brings it,
                                                                      X sends it back. Ends after --quit seconds (600).
    uv run --no-project python -I tools/try.py kampf --wide off       more switches of the engine: --extra="-hud center"

ROM: Europe (.local/roms/*Europe*.sfc), else --rom <file>. Messages of the engine: .local/bin/evermore.log.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
from machine import REPO


def spots(text: str) -> dict[str, tuple[str, list[str]]]:
    """Name to description and switches, from the lines "name | description | switches"."""
    found = {}
    for line in text.splitlines():
        if line.strip() and not line.startswith("#"):
            name, description, switches = (part.strip() for part in line.split("|", 2))
            found[name] = (description, switches.split())
    return found


def choose(known: dict) -> str:
    for number, (name, (description, _)) in enumerate(known.items(), 1):
        print(f"{number}  {name:<12} {description}")
    pick = input("Number or name: ").strip()
    return list(known)[int(pick) - 1] if pick.isdigit() and 0 < int(pick) <= len(known) else pick


def main(argv: list[str] | None = None) -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("name", nargs="?")
    p.add_argument("--background", action="store_true")
    p.add_argument("--quit", type=int, default=600, metavar="SECONDS")
    p.add_argument("--wide", default="")
    p.add_argument("--extra", default="")
    p.add_argument("--rom", default="")
    o = p.parse_args(argv)
    if not machine.WINDOWS:
        sys.exit("tools/try.py starts evermore.exe of tools/build.py, Windows only")
    known = spots((REPO / "tools/try.txt").read_text(encoding="utf-8-sig"))
    name = o.name or choose(known)
    if name not in known:
        sys.exit(f"try: '{name}' is not in tools/try.txt")
    rom = o.rom or next(iter(sorted((REPO / ".local/roms").glob("*Europe*.sfc"))), None)
    if not rom:
        sys.exit("try: no ROM in .local/roms, give --rom <file>")
    switches = ["-rom", str(rom), *known[name][1], *(["-wide", o.wide] if o.wide else []), *o.extra.split()]
    env = {key: value for key, value in os.environ.items() if key != "EVERMORE_BACKGROUND"}
    if o.background:
        env["EVERMORE_BACKGROUND"] = "1"
        switches += ["-quit", str(o.quit)]
    folder = REPO / ".local/bin"
    subprocess.Popen([folder / "evermore.exe", *switches], cwd=folder, env=env)
    print(f"try: {name} started ({subprocess.list2cmdline(switches)})")


if __name__ == "__main__":
    main()
