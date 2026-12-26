"""Takes the gallery pictures of the README and writes the gallery.

    uv run --no-project --with pillow python -I tools/shots.py [--only a,b] [--copy <folder>]   needs your ROM
    uv run --no-project python -I tools/shots.py --check        gallery fits docs/images/shots.txt, all pictures there
    uv run --no-project python -I tools/shots.py --readme       writes only the gallery, takes no pictures

Template: re-playbook/templates/tools/shots.py (handbook 21). A project changes only the block "Project" and writes
docs/images/shots.txt, one line each:  name | caption (English) | arguments of the engine
    glass-hall | Glass hall of the castle  | -room 16                                    a whole map
    title      | Title screen              | -shot-at 1900                               frame 1900 of the run
    podunk     | Podunk, 1965              | -keys @docs/images/keys-boy.txt -shot-at 3450
    bolts      | Title lightning           | -gif 1640 1880 3                            animated: from, to, step
    flight     | The escape pod            | -autopilot ../../tests/playthrough -pick 06-flug   a picture of the route
"@<path>" is a key list file below the repo that the engine reads itself. Frames are engine frames at 60 Hz.
Every picture: engine in background mode (no window, no focus, no sound), from its own frame buffer, saved as
docs/images/<name>.jpg (.gif for animations). The engine is deterministic: the same line gives the same picture.
The gallery stands between <!-- gallery:start --> and <!-- gallery:end --> in the README, two columns.
"""
import argparse
import html
import os
import re
import shlex
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

# Project
EXE = {"win32": ".local/bin/evermore.exe", "darwin": ".local/bin-mac/evermore"}  # below the repo, by sys.platform
BACKGROUND_ENV = "EVERMORE_BACKGROUND"  # background mode (handbook 18)
ROM = ".local/roms/Secret of Evermore (Europe).sfc"  # below the main work tree, or EVERMORE_ROM
SHOT = "-shot"  # switch of the picture file (BMP)
LIMIT_S = 120  # per picture
WIDTH = 1024  # of the JPEG files
GIF_WIDTH = 512

IMAGES = REPO / "docs/images"
README = REPO / "README.md"
BLOCK = re.compile(r"<!-- gallery:start -->.*?<!-- gallery:end -->", re.S)


def read_list(text: str) -> list[tuple[str, str, list[str]]]:
    shots = []
    for line in text.splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        name, caption, args = (part.strip() for part in (line + "||").split("|")[:3])
        if not re.fullmatch(r"[a-z0-9-]+", name):
            raise SystemExit(f"shots.txt: name '{name}' may only have a-z, 0-9 and -")
        shots.append((name, caption, shlex.split(args)))
    return shots


def picture(name: str, args: list[str]) -> str:
    return f"{name}.{'gif' if '-gif' in args else 'jpg'}"


def gallery(shots) -> str:
    """HTML: a Markdown table always has a header row, GitHub shows it as an empty line above the pictures."""
    rows = ["<table>"]
    for i in range(0, len(shots), 2):
        rows.append("<tr>")
        for name, caption, args in shots[i:i + 2]:
            text = html.escape(caption, quote=True)
            rows.append(f'<td width="50%"><img src="docs/images/{picture(name, args)}" alt="{text}"><br>{text}</td>')
        rows.append("</tr>")
    return "\n".join([*rows, "</table>"])


def with_gallery(text: str, shots) -> str:
    block = f"<!-- gallery:start -->\n{gallery(shots)}\n<!-- gallery:end -->"
    if BLOCK.search(text):
        return BLOCK.sub(lambda _: block, text)
    return f"{text.rstrip()}\n\n## Screenshots\n\n{block}\n"


def write_readme(shots) -> None:
    README.write_bytes(with_gallery(README.read_text(encoding="utf-8"), shots).encode())


def check(shots) -> int:
    bad = [f"missing: docs/images/{picture(n, a)}" for n, _, a in shots if not (IMAGES / picture(n, a)).is_file()]
    text = README.read_text(encoding="utf-8")
    if with_gallery(text, shots) != text:
        bad.append("the gallery in README.md does not fit docs/images/shots.txt: tools/shots.py --readme")
    print("\n".join(bad) if bad else f"gallery fits ({len(shots)} pictures)")
    return 1 if bad else 0


def rom_file() -> Path:
    if os.environ.get("EVERMORE_ROM"):
        return Path(os.environ["EVERMORE_ROM"])
    # In a worktree the ROM lies in the main work tree.
    git = subprocess.run(["git", "-C", str(REPO), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                         capture_output=True, text=True, check=True)
    return Path(git.stdout.strip()).parent / ROM


def cut(args: list[str], switch: str, count: int) -> tuple[list[str], list[str]]:
    """The arguments without "switch v1 .. vcount", and those values: switches of this script, not of the engine."""
    if switch not in args:
        return args, []
    i = args.index(switch)
    return args[:i] + args[i + 1 + count:], args[i + 1:i + 1 + count]


def engine(exe: Path, args: list[str], raw: Path) -> Path | None:
    args = [f"@{REPO / a[1:]}" if a.startswith("@") else a for a in args]
    try:
        code = subprocess.run([str(exe), "-background", "-rom", str(rom_file()), *args, SHOT, str(raw)],
                              cwd=exe.parent, env={**os.environ, BACKGROUND_ENV: "1"}, timeout=LIMIT_S,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
    except subprocess.TimeoutExpired:
        code = f"stopped after {LIMIT_S} s"
    if code != 0:
        print(f"{raw.name}: engine ended with {code}")
    return raw if raw.is_file() else None


def scaled(raw: Path, width: int):
    """Pixel art: nearest neighbour, or the tiles blur."""
    from PIL import Image
    with Image.open(raw) as source:
        size = (width, round(source.height * width / source.width))
        return source.convert("RGB").resize(size, Image.NEAREST)


def take(shots, copy: Path | None) -> list[str]:
    if sys.platform not in EXE:
        raise SystemExit(f"no engine for {sys.platform} in EXE")
    exe = REPO / EXE[sys.platform]
    for path in (exe, rom_file()):
        if not path.exists():
            raise SystemExit(f"not there: {path}")
    stamp, failed = time.strftime("%Y%m%d-%H%M%S"), []
    # The raw pictures stay as evidence, nobody deletes them.
    keep = Path.home() / ".claude/screenshots" / "re-evermore" / "gallery" / stamp
    keep.mkdir(parents=True, exist_ok=True)
    for name, _, args in shots:
        out = IMAGES / picture(name, args)
        args, gif = cut(args, "-gif", 3)
        args, pick = cut(args, "-pick", 1)
        if gif:
            first, last, step = (int(v) for v in gif)
            frames = []
            for f in range(first, last + 1, step):
                raw = engine(exe, [*args, "-shot-at", str(f)], keep / f"{name}-{f:06}.bmp")
                if not raw:
                    break
                frames.append(scaled(raw, GIF_WIDTH))
            if len(frames) != len(range(first, last + 1, step)):
                failed.append(name)
                continue
            frames[0].save(out, save_all=True, append_images=frames[1:], duration=1000 * step // 60, loop=0,
                           optimize=True)
        else:
            # The autopilot writes one picture per "shot" of the route, <target>-<name>.bmp, never <target> itself.
            raw = keep / f"{name}-{pick[0]}.bmp" if pick else keep / f"{name}.bmp"
            engine(exe, args, keep / f"{name}.bmp")
            if not raw.is_file():
                print(f"{name}: no picture")
                failed.append(name)
                continue
            scaled(raw, WIDTH).save(out, quality=88)
        if copy:
            copy.mkdir(parents=True, exist_ok=True)
            (copy / f"{stamp}-{out.name}").write_bytes(out.read_bytes())
        print(f"{name}: docs/images/{out.name}")
    return failed


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--readme", action="store_true")
    parser.add_argument("--only", default="")
    parser.add_argument("--copy", type=Path)
    options = parser.parse_args()
    shots = read_list((IMAGES / "shots.txt").read_text(encoding="utf-8"))
    if options.check:
        return check(shots)
    failed = []
    if not options.readme:
        only = [n for n in options.only.split(",") if n]
        unknown = set(only) - {name for name, _, _ in shots}
        if unknown:
            raise SystemExit(f"not in shots.txt: {', '.join(sorted(unknown))}")
        failed = take([s for s in shots if not only or s[0] in only], options.copy)
    write_readme(shots)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
