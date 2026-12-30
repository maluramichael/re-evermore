"""Run tools/oracle/death_watch.lua once: death of boy or dog from a slice checkpoint (tests/test_death.cpp).

Needs the secret-of-evermore-re checkout (soe.mesen.run, one Mesen per machine): start it from that folder, or set
SOE_REPO to it.

    uv run python <re-evermore>/tools/oracle/death_probe.py <out> <oracle> <from-checkpoint> <end-frame> [KEY=VALUE ...]

The oracle directory is only read (savestate and resume file of <from-checkpoint>, trace.csv for the buttons).
KEY=VALUE pairs are the DTH_* settings of death_watch.lua.

When the oracle has a pokes.csv (frame,address,value), what it wrote into WRAM in the recorded frames is repeated and
the lines go to pokes.csv of <out>, so that a test can do the same.
"""
import os
import sys
from pathlib import Path

SOE = Path(os.environ.get("SOE_REPO") or Path.cwd()).resolve()
sys.path.insert(0, str(SOE))
from soe.mesen import run  # noqa: E402
from soe.slice import MESEN_SWITCHES  # noqa: E402

out, oracle, start, end = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3], sys.argv[4]
out.mkdir(parents=True, exist_ok=True)
frame = (oracle / start / "resume.txt").read_text().split()[0]
env = {"DTH_OUT": out.as_posix() + "/", "DTH_MSS": (oracle / start / "savestate.mss").as_posix(),
       "DTH_FRAME": frame, "DTH_TRACE": (oracle / "trace.csv").as_posix(), "DTH_END": end}
env |= dict(e.split("=", 1) for e in sys.argv[5:])
if (oracle / "pokes.csv").exists():
    lines = (oracle / "pokes.csv").read_text().splitlines()
    pokes = [p for p in lines[1:] if int(frame) < int(p.split(",")[0]) <= int(end)]
    (out / "pokes.csv").write_text("\n".join(lines[:1] + pokes) + "\n", newline="\n")
    env["DTH_POKE"] = ",".join([p.replace(",", ":") for p in pokes] + [v for v in [env.get("DTH_POKE")] if v])
script = Path(__file__).resolve().with_name("death_watch.lua")
env["DTH_IDLE"] = script.with_name("idle_loop.lua").as_posix()
check = out / "lua_check.txt"
run(SOE / "tools" / "mesen" / "lua_check.lua", timeout=60,
    env={"CHK_FILE": script.as_posix(), "CHK_OUT": check.as_posix()})
if check.read_text().strip() != "ok":
    raise SystemExit(check.read_text())
p = run(script, env=env, timeout=900, args=MESEN_SWITCHES + ["--enableStdout", "--timeout=800"])
(out / "mesen.log").write_bytes(p.stdout + p.stderr)
print("exit", p.returncode)
