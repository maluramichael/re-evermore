-- Dog recording: tools/mesen/movement_capture.lua from secret-of-evermore-re (environment MOVE_*), and after loading
-- take the enemy DOG_REMOVE (figure address) out of the figure chain $3DDF, so that the dog follows instead of fighting.
-- init_wram.bin shows the state after that.
--   DOG_BASE    path to movement_capture.lua
--   DOG_REMOVE  figure address, decimal; 0 = nothing
dofile(os.getenv("DOG_BASE"))

local WR = emu.memType.snesWorkRam
local RESET_VEC = emu.read16(0xFFFC, emu.memType.snesDebug)
local remove = tonumber(os.getenv("DOG_REMOVE") or "0")
local done = false

local function r16(a) return emu.read(a, WR) | emu.read(a + 1, WR) << 8 end
local function w16(a, v)
  emu.write(a, v & 0xFF, WR)
  emu.write(a + 1, (v >> 8) & 0xFF, WR)
end

-- Per frame also the control blocks $3BC0-$3DDE (blocks.bin), which movement_capture.lua does not record.
local blocks = io.open(os.getenv("MOVE_OUT") .. "blocks.bin", "wb")
emu.addEventCallback(function()
  local t = {}
  for i = 0x3BC0, 0x3DDE do t[#t + 1] = string.char(emu.read(i, WR)) end
  blocks:write(table.concat(t))
  blocks:flush()
end, emu.eventType.endFrame)

-- Registered after the callback of the base, so it runs after loading the savestate.
emu.addMemoryCallback(function()
  if done or remove == 0 then return end
  done = true
  local prev = 0x3DDF
  local e = r16(prev)
  while e ~= 0 and e ~= remove do
    prev = e + 0x5E
    e = r16(prev)
  end
  if e == remove then w16(prev, r16(e + 0x5E)) end
  local t = {}
  for i = 0, 0x1FFFF do t[#t + 1] = string.char(emu.read(i, WR)) end
  local h = io.open(os.getenv("MOVE_OUT") .. "init_wram.bin", "wb")
  h:write(table.concat(t))
  h:close()
end, emu.callbackType.exec, RESET_VEC, RESET_VEC)
