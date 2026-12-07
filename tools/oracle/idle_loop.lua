-- The idle loop $8F97C8 of every main-loop pass, for the test seam of the path search (docs/architecture.md, "Test
-- seams"): how far it gets depends on the CPU time left in the frame. dofile() this and call
-- idle_loop(path, now): it writes one line per call of the loop, "<frame> <rounds> <$3BC3> <$3BC5>". now() gives the
-- number of the running frame in the caller's numbering, the line carries the one the call began in. A round is one
-- pass over $8F97D9 (one control block is looked at), $3BC3/$3BC5 are the block and phase the call starts from (hex).
-- Counted per call, not per frame: the last round of a call can start after the end of its frame.
-- Returns a function that closes the file.
function idle_loop(path, now)
  local W = emu.memType.snesWorkRam
  local function w16(a) return emu.read(a, W) | (emu.read(a + 1, W) << 8) end
  local log = io.open(path, "w")
  local entered, rounds, block, phase = nil, 0, 0, 0
  emu.addMemoryCallback(function()
    entered, rounds = now(), 0
    block, phase = w16(0x3BC3), w16(0x3BC5)
  end, emu.callbackType.exec, 0x8F97CE, 0x8F97CE)
  emu.addMemoryCallback(function() rounds = rounds + 1 end, emu.callbackType.exec, 0x8F97D9, 0x8F97D9)
  emu.addMemoryCallback(function()
    if not entered then return end
    log:write(string.format("%d %d %04X %04X\n", entered, rounds, block, phase))
    log:flush()
    entered = nil
  end, emu.callbackType.exec, 0x8F9812, 0x8F9812)
  return function() log:close() end
end
