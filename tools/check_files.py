"""Refuses files that must never get into this public repository, also when a later commit removes them again.

    uv run --no-project python -I tools/check_files.py                  all files of HEAD
    uv run --no-project python -I tools/check_files.py <base>..<head>   every file version those commits bring

Looks at type, size and first bytes, and in source files for the names a decompiler gives. It cannot recognise code
that was copied and renamed: a person has to read the change. Runs in .github/workflows/contribution.yml.
"""
import re
import subprocess
import sys
from pathlib import PurePosixPath

MAX_BYTES = 1_000_000
BINARY = {".png", ".jpg", ".gif", ".ico"}  # the only binary files we keep
FORBIDDEN = {".sfc", ".smc", ".swc", ".fig", ".spc", ".srm", ".mss", ".mst",  # ROMs, sound and saves of the game
             ".exe", ".dll", ".bin", ".zip", ".7z", ".rar", ".dat", ".bmp", ".wav", ".brr", ".mp3", ".mp4", ".dmp",
             ".gpr", ".rep", ".gar", ".pdb", ".obj", ".lib"}
SOURCE = {".c", ".h", ".cpp", ".hpp", ".inl"}
DECOMPILED = re.compile(rb"\b(?:FUN|DAT|LAB|PTR|SUB)_[0-9a-fA-F]{6,8}\b|\bundefined[1248]\b")


def problem(path: str, data: bytes) -> str | None:
    suffix = PurePosixPath(path).suffix.lower()
    if suffix in FORBIDDEN:
        return f"{suffix} files do not belong here"
    if len(data) > MAX_BYTES:
        return f"{len(data):,} bytes, the limit is {MAX_BYTES:,}"
    if data[:2] == b"MZ" or data[:4] in (b"PK\x03\x04", b"\x7fELF"):
        return "a program or an archive"
    if suffix not in BINARY and b"\0" in data:
        return "a binary file"
    if suffix in SOURCE and (found := DECOMPILED.search(data)):
        return f"'{found[0].decode()}' looks like decompiled code"
    return None


def git(*args: str) -> bytes:
    return subprocess.run(["git", *args], capture_output=True, check=True).stdout


def files(commits: str | None):
    if commits:
        lines = git("rev-list", "--objects", commits).decode().splitlines()
        named = [line.split(" ", 1) for line in lines if " " in line]
        kinds = {sha for sha, _ in named if git("cat-file", "-t", sha).strip() == b"blob"}
        yield from ((path, sha) for sha, path in named if sha in kinds)
        return
    for entry in git("ls-tree", "-r", "-z", "HEAD").decode().split("\0"):
        if entry:
            meta, path = entry.split("\t", 1)
            if meta.split()[1] == "blob":
                yield path, meta.split()[2]


def main() -> int:
    bad = count = 0
    for path, sha in files(sys.argv[1] if len(sys.argv) > 1 else None):
        count += 1
        if reason := problem(path, git("cat-file", "blob", sha)):
            print(f"{path}: {reason}")
            bad += 1
    print(f"{count} files, {bad} refused")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
