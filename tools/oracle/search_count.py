"""Run tools/oracle/search_count.lua once: the idle loop of every pass along the slice oracle (idle_loop.lua).

Needs the secret-of-evermore-re checkout (soe.mesen.run, one Mesen per machine): start it from that folder, or set
SOE_REPO to it.

    uv run python <re-evermore>/tools/oracle/search_count.py <out> <oracle> <from-checkpoint> <until>

The oracle directory is only read (savestate and resume file of <from-checkpoint>). Written to <out>: search.txt,
the oracle's own files go to <out>/search-oracle/. For tests/test_e2e.cpp (jungle): <out> is the folder of the jungle
recording, from checkpoint 105-absturz until raptor-schritte. Further arguments are ignored.
"""
import os
import sys
from pathlib import Path

SOE = Path(os.environ.get("SOE_REPO") or Path.cwd()).resolve()
sys.path.insert(0, str(SOE))
from soe.mesen import run  # noqa: E402
from soe.slice import MESEN_SWITCHES  # noqa: E402

out, oracle, start, until = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3], sys.argv[4]
own = out / "search-oracle"
own.mkdir(parents=True, exist_ok=True)
script = Path(__file__).resolve().with_name("search_count.lua")
env = {"SRCH_OUT": out.as_posix() + "/",
       "SRCH_ORACLE_LUA": (SOE / "tools" / "mesen" / "slice_oracle.lua").as_posix(),
       "SRCH_IDLE_LUA": script.with_name("idle_loop.lua").as_posix(),
       "SOE_ORACLE_OUT": own.as_posix() + "/", "SOE_UNTIL": until,
       "SOE_RESUME_MSS": (oracle / start / "savestate.mss").as_posix(),
       "SOE_RESUME_TXT": (oracle / start / "resume.txt").as_posix()}
check = out / "search_check.txt"
run(SOE / "tools" / "mesen" / "lua_check.lua", timeout=60,
    env={"CHK_FILE": script.as_posix(), "CHK_OUT": check.as_posix()})
if check.read_text().strip() != "ok":
    raise SystemExit(check.read_text())
p = run(script, env=env, timeout=900, args=MESEN_SWITCHES + ["--enableStdout", "--timeout=800"])
(out / "search_mesen.log").write_bytes(p.stdout + p.stderr)
done = own / "run.txt"
print("exit", p.returncode, done.read_text().split() if done.exists() else "no run.txt")
