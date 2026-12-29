"""Puts a link "re-SPIEL (dev)" on the Windows desktop that starts the newest local build from .local/bin.

    uv run --no-project python -I tools/desktop_link.py [<name>]

tools/build.py overwrites .local/bin with every build, so the link always starts the newest state of the main work tree
(work trees build into their own .local/bin). The target is the launcher if there is one, else the engine, both with
the Europe ROM from .local/roms as -rom. Close them before a build, a running program cannot be replaced.

Template: re-playbook/templates/tools/desktop_link.py (handbook 19). In a project only the block "Project" changes.
"""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
from machine import REPO

# Project
PROJECT = "re-evermore"  # repo name, appears as the name of the link
TARGETS = ("re-evermore-launcher.exe", "evermore.exe")  # the first one that exists in .local/bin wins

# Only the shell of Windows writes .lnk files; its COM object is one call away in the PowerShell that Windows brings.
# The values come as environment variables, so nothing needs quoting.
SCRIPT = """$ErrorActionPreference = 'Stop'
$file = Join-Path ([Environment]::GetFolderPath('Desktop')) "$env:LINK_NAME.lnk"
$link = (New-Object -ComObject WScript.Shell).CreateShortcut($file)
$link.TargetPath = $env:LINK_TARGET; $link.Arguments = $env:LINK_ARGS; $link.WorkingDirectory = $env:LINK_FOLDER
$link.IconLocation = "$env:LINK_TARGET,0"; $link.Description = $env:LINK_TEXT; $link.Save()"""


def main(argv: list[str] | None = None) -> None:
    argv = sys.argv[1:] if argv is None else argv
    if not machine.WINDOWS:
        sys.exit("only for Windows: a desktop link is a Windows .lnk file")
    name = argv[0] if argv else f"{PROJECT} (dev)"
    folder, game = REPO / ".local/bin", REPO / ".local/roms/Secret of Evermore (Europe).sfc"
    target = next((folder / exe for exe in TARGETS if (folder / exe).is_file()), None)
    if not target:
        sys.exit(f"no program in {folder} ({', '.join(TARGETS)}): first tools/build.py")
    if not game.is_file():
        sys.exit(f"ROM missing: {game}")
    env = {**os.environ, "LINK_NAME": name, "LINK_TARGET": str(target), "LINK_FOLDER": str(folder),
           "LINK_ARGS": f'-rom "{game.resolve()}"', "LINK_TEXT": f"{PROJECT}: newest local build"}
    if subprocess.run(["powershell", "-NoProfile", "-Command", SCRIPT], env=env).returncode:
        sys.exit("link not written")
    print(f"link on the desktop: {name} -> {target}")


if __name__ == "__main__":
    main()
