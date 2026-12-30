"""Builds engine, launcher and setup with a version number and runs the tests that need no game data (Windows).

    uv run --no-project python -I tools/build_setup.py [--version 0.3.0] [--full] [--portable]

The same steps as in .github/workflows/build.yml, so the setup is the same here and on GitHub. Without --version the
last one stays in the CMake cache (handy locally); the workflow always gives one (tag or "dev-<commit>"). --full runs
the tests with the ROMs in .local/roms too (only locally, GitHub has none). Without game data the test program
gets an empty folder: cases that need the data report themselves as skipped (handbook 13, need_game_data).

--portable packs the zip of the list PORTABLE too: .local/bin/<project>-<version>-portable.zip with one folder, the same
bytes on every run. The version is --version, else the one of project(... VERSION x.y.z) in CMakeLists.txt (not passed on
to tools/build.py), else "dev". A game has an installer when setup/CMakeLists.txt (or src/setup/CMakeLists.txt) exists:
then setup and zip are built together. Without one, --portable builds the programs and the zip and asks for no setup.

Needs tools/build.py of the project with --no-test (and --version, when one is given), which needs neither
.local/machine.json nor game data.

Template: re-playbook/templates/tools/build_setup.py (handbook 13). In a project only the block "Project" changes.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
from machine import REPO, run

# Project
PROJECT = "re-evermore"  # setup: .local/bin/re-evermore-setup.exe
TEST_EXE = "evermore_test.exe"  # test program in .local/bin
BACKGROUND_ENV = "EVERMORE_BACKGROUND"  # background mode (handbook 18)
# The portable zip: file in the repo and its name in the zip, in this order. What the installer ships (setup/CMakeLists.txt),
# the engine under its installed name. README.txt is setup/portable-readme.txt. The font licence comes with anvil.
PORTABLE = ((".local/bin/evermore.exe", "re-evermore.exe"),
            (".local/bin/re-evermore-launcher.exe", "re-evermore-launcher.exe"),
            ("LICENSE", "LICENSE.txt"), ("NOTICE", "NOTICE.txt"),
            ("third_party/snes_dsp/LICENSE", "LICENSE-third-party.txt"),
            (".local/build-xp/_deps/anvil-src/third_party/archivo/OFL.txt", "LICENSE-font.txt"))


def has_installer(repo: Path) -> bool:
    return any((repo / folder / "CMakeLists.txt").is_file() for folder in ("setup", "src/setup"))


def cmake_version(repo: Path) -> str:
    file = repo / "CMakeLists.txt"
    text = file.read_text(encoding="utf-8") if file.is_file() else ""
    found = re.search(r"^\s*project\s*\([^)]*?\sVERSION\s+([0-9.]+)", text, re.M | re.I)
    return found[1] if found else ""


def readme() -> str:
    launcher = next((name for _, name in PORTABLE if "launcher" in name), "the launcher")
    return (f"{PROJECT} (portable)\n\n"
            f"{PROJECT} is a new engine for the original game. It needs your own copy of the game, which is not\n"
            "in this zip, and does not change it.\n\n"
            "Extract this folder anywhere you can write to, not into the folder of the game and not into\n"
            f"Program Files. Start {launcher} and choose the folder of your copy of the game there.\n\n"
            "To remove it, delete the folder. Nothing is written to the registry or the Start menu.\n")


def portable(version: str, repo: Path = REPO) -> Path:
    """The programs of the setup as a zip to unpack. Fixed order and time stamps: two runs give the same bytes."""
    missing = [source for source, _ in PORTABLE if not (repo / source).is_file()]
    if missing:
        sys.exit(f"portable zip: missing {', '.join(missing)}")
    files = [(name, (repo / source).read_bytes()) for source, name in PORTABLE]
    if "README.txt" not in (name for name, _ in files):
        own = repo / "setup/portable-readme.txt"
        files.append(("README.txt", own.read_bytes() if own.is_file() else readme().replace("\n", "\r\n").encode()))
    archive = repo / f".local/bin/{PROJECT}-{version}-portable.zip"
    archive.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive, "w") as out:
        for name, data in files:
            info = zipfile.ZipInfo(f"{PROJECT}/{name}", date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 0  # else it differs between Windows and the rest
            out.writestr(info, data)
    return archive


def main(argv: list[str] | None = None) -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version")
    p.add_argument("--full", action="store_true")
    p.add_argument("--portable", action="store_true", help="build the portable zip too; works without an installer "
                   "(a game has one when setup/CMakeLists.txt or src/setup/CMakeLists.txt exists)")
    o = p.parse_args(argv)
    if not machine.WINDOWS:
        sys.exit("the setup is for Windows and is built there")
    run(sys.executable, "-I", REPO / "tools/build.py", "--no-test", *(["--version", o.version] if o.version else []),
        failure="tools/build.py failed")
    setup = REPO / f".local/bin/{PROJECT}-setup.exe"
    installer = has_installer(REPO) or not o.portable
    if installer and not setup.is_file():
        sys.exit(f"setup missing: {setup}")
    os.environ[BACKGROUND_ENV] = "1"  # no window in front, no sound, no message box
    empty = REPO / ".local/no-game"
    empty.mkdir(parents=True, exist_ok=True)
    test = REPO / ".local/bin" / TEST_EXE
    if installer or test.is_file():
        run(test, empty, failure=f"{TEST_EXE} without game data failed")
        if o.full:
            run(test, REPO / ".local/roms", failure=f"{TEST_EXE} with game data failed")
    else:
        print(f"no {TEST_EXE}: no tests run")
    if o.portable:
        print(f"portable: {portable(o.version or cmake_version(REPO) or 'dev', REPO)}")
    if installer:
        print(f"setup {o.version or '(version from the CMake cache)'}: {setup}")
        print(f"SHA256 {hashlib.sha256(setup.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    main()
