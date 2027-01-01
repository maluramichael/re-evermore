"""Runs the cases of evermore_test.exe in several processes at once, one process per case (Windows).

    uv run --no-project python -I tools/test_parallel.py [--jobs 4] [--filter <part of a test name>] [--roms <folder>]

tools/build.py calls it after the build. A whole run (no filter) writes .local/bin/test-results.json like a serial run
does, so tools/progress.py --record takes it. Every worker has its own copy of the programs in .local/test-workers/<n>
(the tests write beside the exe) and its own TMP; pictures go to .local/e2e of this tree (EVERMORE_E2E_OUT), the files
to look at after the run (opcodes.txt, autopilot pictures) to .local/bin as in a serial run (EVERMORE_TEST_OUT). The order
comes from the times of the last run in .local/bin/test-times.json (schedule). The exit code is 1 when a case fails,
crashes or leaves no result.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
from machine import REPO

TEST_EXE = "evermore_test.exe"
QUICK_S = 2  # a case that took less in the last run counts as quick
WORKERS = REPO / ".local/test-workers"


def case_names(exe: Path) -> list[str]:
    done = subprocess.run([exe, "--list"], capture_output=True, encoding="utf-8", errors="replace")
    if done.returncode or not done.stdout.strip():
        sys.exit(f"{exe} --list failed (exit {done.returncode}): build again")
    return done.stdout.splitlines()


def worker_folder(n: int, bin_: Path) -> Path:
    """A copy of the programs, refreshed when a program changed, and an empty TMP."""
    folder = WORKERS / str(n)
    folder.mkdir(parents=True, exist_ok=True)
    for program in [*bin_.glob("*.exe"), *bin_.glob("*.dll")]:
        copy = folder / program.name
        source = program.stat()
        if not copy.is_file() or copy.stat().st_size != source.st_size or copy.stat().st_mtime != source.st_mtime:
            shutil.copy2(program, copy)
    shutil.rmtree(folder / "tmp", ignore_errors=True)
    (folder / "tmp").mkdir()
    return folder


def broken(returncode: int, outcome: dict | None) -> str:
    """Why a case failed although its result names no failure, or "" when the result tells the whole story."""
    if outcome is None:
        return "no result"  # a crash, a timeout (124) or an exit before the case wrote it
    if returncode and not outcome.get("failures"):
        return "no failure in the result"  # the process ended badly after the case, for example with a leak report
    return ""


class Run:
    def __init__(self, bin_: Path, roms: Path, jobs: int):
        self.bin = bin_
        self.roms = roms
        self.jobs = jobs
        self.lock = threading.Lock()
        self.free = list(range(jobs))
        self.folders = [worker_folder(n, bin_) for n in range(jobs)]
        self.results: dict[str, dict] = {}
        self.seconds: dict[str, float] = {}
        self.broken: list[str] = []

    def case(self, name: str) -> None:
        with self.lock:
            n = self.free.pop()
        folder = self.folders[n]
        result = folder / "result.json"
        result.unlink(missing_ok=True)
        env = dict(os.environ, EVERMORE_TEST_RESULTS=str(result), TMP=str(folder / "tmp"), TEMP=str(folder / "tmp"))
        begin = time.monotonic()
        done = subprocess.run([folder / TEST_EXE, self.roms, f"={name}"], cwd=REPO, env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        seconds = time.monotonic() - begin
        try:
            outcome = json.loads(result.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            outcome = None
        with self.lock:
            self.free.append(n)
            self.seconds[name] = seconds
            if why := broken(done.returncode, outcome):
                self.broken.append(name)
                print(f"{done.stdout}FAIL {name}: exit {done.returncode}, {why} ({seconds:.1f} s)", flush=True)
                return
            self.results[name] = outcome
            print(f"{done.stdout}     ({seconds:.1f} s)", flush=True)

    def play(self, names: list[str]) -> None:
        with ThreadPoolExecutor(self.jobs) as pool:
            for future in [pool.submit(self.case, name) for name in names]:
                future.result()


def schedule(names: list[str], times_file: Path) -> list[str]:
    """New cases first (likely the ones being worked on), then the quick ones shortest first, so that a broken rule
    shows within seconds, then the rest longest first. On the times of a whole run the end comes 1 s later than with
    longest first alone, but a quick case no longer waits for the slow ones."""
    try:
        last = json.loads(times_file.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        last = {}
    new = [name for name in names if name not in last]
    quick = sorted((name for name in names if name in last and last[name] < QUICK_S), key=lambda name: last[name])
    slow = sorted((name for name in names if name in last and last[name] >= QUICK_S), key=lambda name: -last[name])
    return new + quick + slow


def write_results(path: Path, names: list[str], results: dict[str, dict]) -> None:
    """The file of a serial run (tests/main.cpp write_results), cases in their registered order."""
    cases, skipped, progress, failures = {}, [], {}, 0
    for name in names:
        outcome = results[name]
        failures += outcome["failures"]
        cases.update(outcome["cases"])
        skipped += outcome["skipped"]
        progress.update(outcome["progress"])
    path.write_text(json.dumps({"failures": failures, "cases": cases, "skipped": skipped, "progress": progress},
                               indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Ergebnisse: {path}")


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--jobs", type=int, default=4)
    p.add_argument("--filter", default="")
    p.add_argument("--roms", default="", metavar="FOLDER")
    o = p.parse_args(argv)
    bin_ = REPO / ".local/bin"
    roms = Path(o.roms).resolve() if o.roms else REPO / ".local/roms"
    if not o.roms and not roms.is_dir():
        roms = machine.main_worktree() / ".local/roms"
    os.environ["EVERMORE_BACKGROUND"] = "1"  # no focus, behind, no sound (engine/core/background.h)
    # Pictures of the tests beside this work tree, not beside the game data of the main one that all trees share.
    os.environ.setdefault("EVERMORE_E2E_OUT", str(REPO / ".local/e2e"))
    os.environ.setdefault("EVERMORE_TEST_OUT", str(bin_))  # tools/restumfang.py and docs/durchspielen.md look there
    every = case_names(bin_ / TEST_EXE)
    names = [name for name in every if o.filter in name]
    if not names:
        print(f"FAIL kein Testfall passt zu {o.filter!r}")
        return 1
    results_file = bin_ / "test-results.json"
    if not o.filter:
        results_file.unlink(missing_ok=True)  # after a broken run no old state may be recorded
    times_file = bin_ / "test-times.json"
    begin = time.monotonic()
    run = Run(bin_, roms, max(1, min(o.jobs, len(names))))
    run.play(schedule(names, times_file))
    times = {**json.loads(times_file.read_text(encoding="utf-8"))} if times_file.is_file() else {}
    times.update({name: round(seconds, 3) for name, seconds in run.seconds.items()})
    times_file.write_text(json.dumps(times, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    failed = sorted({*run.broken, *(name for name, r in run.results.items() if r["failures"])}, key=names.index)
    failures = len(run.broken) + sum(r["failures"] for r in run.results.values())
    ran = len(run.broken) + sum(len(r["cases"]) for r in run.results.values())
    skipped = sum(len(r["skipped"]) for r in run.results.values())
    if not o.filter and not run.broken:  # a crashed case left no result: the file would lack it
        write_results(results_file, names, run.results)
    for name in failed:
        print(f"FAIL in {name}")
    print(f"{'FEHLGESCHLAGEN' if failed else 'BESTANDEN'} ({ran} Fälle gelaufen, {failures} Fehler, {skipped} "
          f"übersprungen) in {time.monotonic() - begin:.0f} s with {run.jobs} processes")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
