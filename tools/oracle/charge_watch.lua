-- PAL checkpoint 121. One record per video frame, before NMI. See docs/slice/charge.md.
local ram, video = emu.memType.snesWorkRam, emu.memType.snesVideoRam
local reset = emu.read16(0xfffc, emu.memType.snesDebug)
local level = tonumber(os.getenv("CHARGE_LEVEL"))
local dog = os.getenv("CHARGE_PLAYER") == "dog"
local hold = tonumber(os.getenv("CHARGE_HOLD"))
local log = assert(io.open(os.getenv("CHARGE_OUT"), "wb"))
local frame, loaded = 0, false

local function setWord(address, value)
  emu.write(address, value & 255, ram)
  emu.write(address + 1, value >> 8, ram)
end

emu.addMemoryCallback(function()
  if loaded then return end
  loaded = true
  local file = assert(io.open(os.getenv("CHARGE_STATE"), "rb"))
  emu.loadSavestate(file:read("a"))
  file:close()
  -- Raise practice, weapon caps and the partner's Action setting. Leave charge and timers alone.
  emu.write(0xade + emu.read16(0xaba, ram), level, ram)
  emu.write(0xb08, level, ram)
  setWord(0xa52, level * 1024)
  setWord(0xa9c, level * 1024)
  setWord(0xb0b, level * 2)
  setWord(0xb0f, level * 2)
end, emu.callbackType.exec, reset, reset)

emu.addEventCallback(function()
  emu.setInput({select = dog and frame >= 10 and frame < 14, b = frame >= 25 and frame < hold + 25}, 0)
end, emu.eventType.inputPolled)

local function record(memory, address, length)
  local bytes = {}
  for i = 1, length do bytes[i] = string.char(emu.read(address + i - 1, memory)) end
  log:write(table.concat(bytes))
end

emu.addEventCallback(function()
  if not loaded then return end
  frame = frame + 1
  record(ram, 0xf44, 2)
  record(ram, 0x4eb7, 2)
  record(ram, 0x4f65, 2)
  record(ram, 0xb4d, 4)
  record(video, 0x1688, 16)
  record(video, 0x16a8, 16)
  record(video, 0x3e00, 128)
  if frame == hold + 100 then
    log:close()
    emu.stop(0)
  end
end, emu.eventType.endFrame)
