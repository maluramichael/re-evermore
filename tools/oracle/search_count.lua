-- The idle loop along the slice oracle (resumed from a checkpoint, same inputs): writes search.txt, see idle_loop.lua.
-- Driver: tools/oracle/search_count.py
local OUT = os.getenv("SRCH_OUT") or "./"
dofile(os.getenv("SRCH_ORACLE_LUA"))
dofile(os.getenv("SRCH_IDLE_LUA"))

local cur = nil  -- last finished frame
emu.addEventCallback(function() cur = emu.getState()["ppu.frameCount"] end, emu.eventType.endFrame)
idle_loop(OUT .. "search.txt", function() return (cur or emu.getState()["ppu.frameCount"]) + 1 end)
