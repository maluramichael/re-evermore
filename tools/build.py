"""Builds evermore.exe, the launcher, the setup and evermore_test.exe (Release, Win32, toolset v141_xp) to .local/bin and
runs the tests in background mode (Windows).

    uv run --no-project python -I tools/build.py [--no-test] [--roms <folder>] [--version 0.1.0] [--filter <part of a test name>]
                                                [--jobs 4]

--version sets the version of engine and setup, without it the last one stays. --filter runs only the matching test
cases (test-results.json is written by a whole run only). --jobs runs that many test processes at once
(tools/test_parallel.py), --jobs 1 all cases in one process in their order. Windows XP to today: Visual Studio 2022
with v141_xp (handbook 1). At most 4 parallel jobs and below normal priority, the machine is in use. On macOS:
sh tools/build-mac.sh.
"""
from __future__ import annotations

import argparse
import os
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_names
import machine
import test_parallel
from machine import REPO, run

# One build of this project at a time, over all work trees; tools/check.py takes the same mutex.
BUILD_LOCK = "Global\\re-evermore-build"
BUILT = ("app/Release/evermore.exe", "launcher/Release/re-evermore-launcher.exe", "tests/Release/evermore_test.exe",
         "setup/Release/re-evermore-setup.exe")


def below_normal() -> None:
    """Compilers and tests started from here inherit it."""
    import ctypes
    kernel = ctypes.windll.kernel32
    kernel.GetCurrentProcess.restype = ctypes.c_void_p
    kernel.SetPriorityClass(ctypes.c_void_p(kernel.GetCurrentProcess()), 0x4000)


def compile_release(build: Path, version: str = "") -> None:
    if not (build / "CMakeCache.txt").is_file():
        run("cmake", "-S", REPO, "-B", build, "-G", "Visual Studio 17 2022", "-A", "Win32", "-T", "v141_xp",
            failure="CMake configuration failed")
    if version:
        run("cmake", "-S", REPO, "-B", build, f"-DEVERMORE_VERSION={version}", failure="CMake configuration failed")
    with machine.build_slot():
        run("cmake", "--build", build, "--config", "Release", "--", "/m:4", "/nologo", "/v:minimal",
            "/p:XPDeprecationWarning=false", failure="build failed")


def main(argv: list[str] | None = None) -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--no-test", action="store_true")
    p.add_argument("--roms", default="", metavar="FOLDER")
    p.add_argument("--version", default="")
    p.add_argument("--filter", default="")
    p.add_argument("--jobs", type=int, default=4)
    o = p.parse_args(argv)
    if not machine.WINDOWS:
        sys.exit("tools/build.py builds with Visual Studio on Windows; on macOS use sh tools/build-mac.sh")
    below_normal()
    # A work tree has no ROMs of its own.
    roms = Path(o.roms).resolve() if o.roms else REPO / ".local/roms"  # the tests start programs in other folders
    if not o.roms and not roms.is_dir():
        roms = machine.main_worktree() / ".local/roms"

    bin_ = REPO / ".local/bin"
    # Released before the tests, they take minutes. Never build without it: the pre-push hook runs this.
    with machine.mutex((BUILD_LOCK,), 600, f"build lock {BUILD_LOCK} still taken after 10 minutes: another build runs, "
                                           "nothing built, try again later"):
        check_names.main()
        build = REPO / ".local/build-xp"
        compile_release(build, o.version)
        bin_.mkdir(parents=True, exist_ok=True)
        for exe in BUILT:
            try:
                shutil.copy2(build / exe, bin_)
            except PermissionError:  # running, e.g. through the link on the desktop
                sys.exit(f"{Path(exe).name} is running and locked: close it, then build again")
    print(f"built: {', '.join(str(bin_ / Path(exe).name) for exe in BUILT)}")

    if o.no_test:
        return
    if o.jobs > 1:
        if test_parallel.main(["--jobs", str(o.jobs), "--roms", str(roms), "--filter", o.filter]):
            sys.exit("evermore_test failed")
        return
    os.environ["EVERMORE_BACKGROUND"] = "1"  # no focus, behind, no sound (engine/core/background.h)
    run(bin_ / "evermore_test.exe", roms, *([o.filter] if o.filter else []), failure="evermore_test failed")


if __name__ == "__main__":
    main()
