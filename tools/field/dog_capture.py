"""Mitschnitte zum Hund als Begleiter im Dschungel (tests/test_movement.cpp, movement_dog_follows), ab dem
Slice-Prüfpunkt 121.

Nutzt tools/mesen/movement_capture.lua aus secret-of-evermore-re (Format MV02) über soe.mesen.run, das nur eine
Mesen-Instanz zulässt; dog_capture.lua nimmt den Gegner in Sichtweite aus der Figurenkette, sonst kämpft der Hund.
MESEN zeigt auf Mesen.exe.

    uv run --directory <secret-of-evermore-re> python <re-evermore>/tools/field/dog_capture.py <oracle-ordner>

Ausgabe: <oracle-ordner>/dog/<lauf>/{frames.bin, init_wram.bin, inputs.txt, checkpoint.txt}.
"""
import sys
from pathlib import Path

REPO = Path.cwd()  # secret-of-evermore-re (uv run --directory)
sys.path.insert(0, str(REPO))
from soe.mesen import run  # noqa: E402
from soe.slice import MESEN_SWITCHES  # noqa: E402

CHECKPOINT = "121-dschungel-kontrolle"
ENEMY = 0x41C7  # das Tier bei (584, 968)
RUNS = {
    # weg vom Hund, stehen bleiben (er kommt nach und ruht), zurück an ihm vorbei, und eine Runde mit Ecken
    "folgen": "none:20,up:90,none:200,left:50,up:40,none:150,down:130,none:60,right:60,down:30,none:300",
}


def main(argv):
    oracle = Path(argv[1]).resolve()
    for name, inputs in RUNS.items():
        out = oracle / "dog" / name
        out.mkdir(parents=True, exist_ok=True)
        env = {"MOVE_MSS": (oracle / CHECKPOINT / "savestate.mss").as_posix(), "MOVE_OUT": out.as_posix() + "/",
               "MOVE_INPUTS": inputs, "MOVE_TRACE": "", "MOVE_POKE": "",
               "DOG_BASE": (REPO / "tools" / "mesen" / "movement_capture.lua").as_posix(), "DOG_REMOVE": str(ENEMY)}
        (out / "inputs.txt").write_text(inputs + "\n")
        (out / "checkpoint.txt").write_text(CHECKPOINT + "\n")
        p = run(Path(__file__).with_suffix(".lua"), env=env, timeout=900,
                args=MESEN_SWITCHES + ["--enableStdout", "--timeout=800"])
        (out / "mesen.log").write_bytes(p.stdout + p.stderr)
        size = (out / "frames.bin").stat().st_size if (out / "frames.bin").exists() else 0
        print(f"{name}: exit {p.returncode}, frames.bin {size} bytes")


if __name__ == "__main__":
    main(sys.argv)
