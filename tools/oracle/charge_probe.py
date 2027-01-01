"""Record both charge bars from checkpoint 121 with Mesen. See docs/slice/charge.md."""
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, os.environ.get("SOE_REPO") or str(Path.cwd()))
from soe.mesen import run  # noqa: E402
from soe.slice import MESEN_SWITCHES  # noqa: E402

state, out = (Path(arg).resolve() for arg in sys.argv[1:3])
out.mkdir(parents=True, exist_ok=True)
script = Path(__file__).resolve().with_name("charge_watch.lua")
for player in ("boy", "dog"):
    for level, full, early in ((2, 350, 210), (3, 500, 360)):
        for mode, hold in (("full", full), ("early", early)):
            name = f"{player}-{level}-{mode}"
            capture = out / (name + ".bin")
            env = dict(CHARGE_STATE=str(state), CHARGE_OUT=str(capture), CHARGE_PLAYER=player,
                       CHARGE_LEVEL=str(level), CHARGE_HOLD=str(hold))
            result = run(script, env=env, timeout=60, args=MESEN_SWITCHES)
            if result.returncode or capture.stat().st_size != (hold + 100) * 170:
                raise SystemExit(f"{name} failed: {result.stderr[-500:]}")
            # Reject an idle recording if the controller or the initial checkpoint was wrong.
            frames = list(struct.iter_unpack("<HHH164x", capture.read_bytes()))
            actor, index = (0x4E89, 1) if player == "boy" else (0x4F37, 2)
            peak = max(row[index] for row in frames)
            cap = level * 1024
            charged = peak == cap if mode == "full" else cap - 1024 < peak < cap
            if frames[24][0] != actor or not charged or not any(row[index] == 0 for row in frames[hold + 25:]):
                raise SystemExit(f"{name}: check controller, charge and release")
            print(name, hold + 100, flush=True)
