-- Death of boy and dog (docs/slice.md, "Tod"): loads a savestate of the slice oracle, replays the oracle's buttons up to a
-- frame, then plays buttons of its own, and records what happens after a poke has made the next hit deadly (or has
-- made the hit itself).
--
-- Driver: tools/oracle/death_probe.py. Env:
--   DTH_OUT      output directory, trailing slash
--   DTH_MSS      savestate of a checkpoint; DTH_FRAME its frame number (first number of resume.txt)
--   DTH_TRACE    the oracle's trace.csv; its held column is replayed up to DTH_REPLAY (inclusive)
--   DTH_KEYS     own buttons after that: "from-to:btn+btn;..." (frame = row of trace.csv, like the oracle)
--   DTH_POKE     "frame:addr:value16,...": write the word at the end of that frame (WRAM offsets, hex)
--   DTH_OR       "frame:addr:bits16,...": like DTH_POKE but ORed into the word
--   DTH_END      last frame
--   DTH_STATE    "frame,..." full WRAM, VRAM, CGRAM, OAM as state_<F>_<name>.bin
--   DTH_SHOT     "from-to/step,..." visible picture as shot_<F>.rgb (256x224 RGB)
--   DTH_EXTRA    "lo-hi,..." more WRAM ranges (hex) for frames.bin, behind the fixed ones
--   DTH_OAM      "1": write oam.bin as well
-- Output (frame numbers as the slice oracle):
--   trace.csv    one row per frame, the columns re-evermore's tests/e2e_trace.cpp reads plus party values
--   frames.bin   per frame: u32 frame, then WRAM $0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,
--                4E89-50A6,6387-66FF,1400-147F (the ranges of tests/fight_frames.h plus the last one), then DTH_EXTRA
--   cgram.bin    per frame: u32 frame, then CGRAM
--   oam.bin      per frame: u32 frame, then OAM ($220 bytes), only with DTH_OAM=1
--   figures.txt  "<frame> <tick> <rng 4 words>" before the figures of every pass ($8FAF5F)
--   search.txt   the idle loop $8F97C8 of every pass (format of idle_loop.lua; DTH_IDLE is the path of that file)
--   events.txt   "<frame> <label> <tick> over=<$143E> bright=<$0106>" at the addresses of the death path
--   snd.txt      every sound command ($2143): "<frame> <pc> <cmd> <p0> <p1>"
local function env(n, d) return os.getenv(n) or d end
local OUT = env("DTH_OUT", "./")
local END = tonumber(env("DTH_END", "0"))
local REPLAY = tonumber(env("DTH_REPLAY", "0"))
local W = emu.memType.snesWorkRam
local CPU = emu.memType.snesMemory
local function rd(a) return emu.read(a, W) end
local function w16(a) return emu.read(a, W) | (emu.read(a + 1, W) << 8) end

local BTN = { "a", "b", "x", "y", "l", "r", "select", "start", "up", "down", "left", "right" }
local replay = {}
do
  local col = nil
  for line in io.lines(env("DTH_TRACE", "")) do
    if not col then
      local i = 0
      for c in line:gmatch("[^,]+") do if c == "held" then col = i end; i = i + 1 end
    else
      local i, frame, held = 0, 0, 0
      for c in line:gmatch("[^,]*") do
        if i == 0 then frame = tonumber(c) end
        if i == col then held = tonumber(c); break end
        i = i + 1
      end
      replay[frame] = held
    end
  end
end

local own = {}
for from, to, btns in env("DTH_KEYS", ""):gmatch("(%d+)%-(%d+):([%a%+]+)") do
  local mask = 0
  for b in btns:gmatch("%a+") do
    for i, k in ipairs(BTN) do if k == b then mask = mask | (1 << (i - 1)) end end
  end
  own[#own + 1] = { tonumber(from), tonumber(to), mask }
end

local function maskFor(f)
  if f <= REPLAY then return replay[f] or 0 end
  for _, o in ipairs(own) do if f >= o[1] and f <= o[2] then return o[3] end end
  return 0
end

local function pokes(name)
  local t = {}
  for f, a, v in env(name, ""):gmatch("(%d+):(%x+):(%x+)") do
    f = tonumber(f)
    t[f] = t[f] or {}
    table.insert(t[f], { tonumber(a, 16), tonumber(v, 16) })
  end
  return t
end
local POKE, ORS = pokes("DTH_POKE"), pokes("DTH_OR")

local STATE_AT = {}
for f in env("DTH_STATE", ""):gmatch("%d+") do STATE_AT[tonumber(f)] = true end
local SHOTS = {}
for from, to, step in env("DTH_SHOT", ""):gmatch("(%d+)%-(%d+)/(%d+)") do
  SHOTS[#SHOTS + 1] = { tonumber(from), tonumber(to), tonumber(step) }
end

local frame = tonumber(env("DTH_FRAME", "0"))
local mask = 0
local trace = io.open(OUT .. "trace.csv", "w")
trace:write("frame,held,inidisp,boy_x,boy_y,cam_x,cam_y,rng,map,song,boy_hp,dog_hp,dog_x,dog_y,over,tick\n")
local bin = io.open(OUT .. "frames.bin", "wb")
local cg = io.open(OUT .. "cgram.bin", "wb")
local oam = env("DTH_OAM", "") == "1" and io.open(OUT .. "oam.bin", "wb") or nil
local figures = io.open(OUT .. "figures.txt", "w")
local events = io.open(OUT .. "events.txt", "w")
local snd = io.open(OUT .. "snd.txt", "w")

local RANGES = { { 0x0000, 0x01FF }, { 0x0A00, 0x0BFF }, { 0x0E00, 0x0FFF }, { 0x2200, 0x29FF }, { 0x3364, 0x3DE4 },
                 { 0x3DE5, 0x4E88 }, { 0x4E89, 0x50A6 }, { 0x6387, 0x66FF }, { 0x1400, 0x147F } }
for lo, hi in env("DTH_EXTRA", ""):gmatch("(%x+)%-(%x+)") do RANGES[#RANGES + 1] = { tonumber(lo, 16), tonumber(hi, 16) } end

local function rng() return string.format("%04X%04X%04X%04X", w16(0x0133), w16(0x0135), w16(0x0137), w16(0x0139)) end

-- Bytes from..to of a memory, four at a time: every frame needs thousands of them.
local function bytes(from, to, mt)
  local t = {}
  local a = from
  while a + 3 <= to do t[#t + 1] = string.pack("<I4", emu.read32(a, mt)); a = a + 4 end
  while a <= to do t[#t + 1] = string.char(emu.read(a, mt)); a = a + 1 end
  return table.concat(t)
end

local function dump(mt, len, h) h:write(bytes(0, len - 1, mt)) end

local function shot(path)
  local buf, w = emu.getScreenBuffer(), emu.getScreenSize().width
  local h = io.open(path, "wb")
  for y = 7, 230 do
    local t = {}
    for x = 1, w do
      local c = buf[y * w + x]
      t[#t + 1] = string.char((c >> 16) & 255, (c >> 8) & 255, c & 255)
    end
    h:write(table.concat(t))
  end
  h:close()
end

local loaded = false
local RESET_VEC = emu.read16(0xFFFC, emu.memType.snesDebug)
emu.addMemoryCallback(function()
  if loaded then return end
  loaded = true
  local f = io.open(env("DTH_MSS", ""), "rb")
  emu.loadSavestate(f:read("a"))
  f:close()
  mask = maskFor(frame + 1)
end, emu.callbackType.exec, RESET_VEC, RESET_VEC)

emu.addEventCallback(function()
  local held = {}
  for i, k in ipairs(BTN) do held[k] = mask & (1 << (i - 1)) ~= 0 end
  emu.setInput(held, 0)
end, emu.eventType.inputPolled)

local LABELS = {
  [0x9084E4] = "death", [0x9084F0] = "revive", [0x908559] = "boy_dies", [0x8EE124] = "gameover",
  [0x8EE184] = "gameover_bright", [0x8EE22C] = "bg_faded", [0x8EE2A9] = "song", [0x8EE2EF] = "text",
  [0x8EE300] = "text_done", [0x8EE3A9] = "dark", [0x8EE3BA] = "fade_out", [0x8EE3C7] = "reset",
  [0x8EE120] = "reset_blank", [0x808034] = "boot", [0x80B5B1] = "logo_skippable", [0x808B66] = "main_loop",
  [0x8FD236] = "dog_down",
}
local seenDown = 0
for addr, label in pairs(LABELS) do
  emu.addMemoryCallback(function()
    if label == "dog_down" then
      seenDown = seenDown + 1
      if seenDown > 3 then return end
    end
    events:write(string.format("%d %s %04X over=%04X bright=%02X\n", frame + 1, label, w16(0x0B19), w16(0x143E),
      rd(0x0106)))
    events:flush()
  end, emu.callbackType.exec, addr, addr)
end

emu.addMemoryCallback(function()
  figures:write(string.format("%d %04X %s\n", frame + 1, w16(0x0B19), rng()))
end, emu.callbackType.exec, 0x8FAF5F, 0x8FAF5F)

dofile(env("DTH_IDLE", ""))
local close_search = idle_loop(OUT .. "search.txt", function() return frame + 1 end)

local port = { [0] = 0, 0, 0 }
local function onPort(addr, value)
  local r = addr & 3
  if r < 3 then port[r] = value; return end
  local st = emu.getState()
  snd:write(string.format("%d %02X%04X %02X %02X %02X\n", frame + 1, st["cpu.k"], st["cpu.pc"], value, port[0], port[1]))
end
for b = 0, 0xBF do
  if b <= 0x3F or b >= 0x80 then
    emu.addMemoryCallback(onPort, emu.callbackType.write, (b << 16) | 0x2140, (b << 16) | 0x2143)
  end
end

emu.addEventCallback(function()
  if not loaded then return end
  frame = frame + 1
  trace:write(string.format("%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%d,%d,%d,%d\n", frame, mask, rd(0x0106),
    w16(0x4EA3), w16(0x4EA5), w16(0x0059), w16(0x005B), rng(), rd(0x0ADB), rd(0x0E4D), w16(0x4EB3), w16(0x4F61),
    w16(0x4F51), w16(0x4F53), w16(0x143E), w16(0x0B19)))
  bin:write(string.pack("<I4", frame))
  for _, r in ipairs(RANGES) do bin:write(bytes(r[1], r[2], W)) end
  cg:write(string.pack("<I4", frame))
  dump(emu.memType.snesCgRam, 0x200, cg)
  if oam then
    oam:write(string.pack("<I4", frame))
    dump(emu.memType.snesSpriteRam, 0x220, oam)
  end
  if STATE_AT[frame] then
    for name, m in pairs({ wram = { W, 0x20000 }, vram = { emu.memType.snesVideoRam, 0x10000 },
                           cgram = { emu.memType.snesCgRam, 0x200 }, oam = { emu.memType.snesSpriteRam, 0x220 } }) do
      local h = io.open(OUT .. "state_" .. frame .. "_" .. name .. ".bin", "wb")
      dump(m[1], m[2], h)
      h:close()
    end
  end
  for _, s in ipairs(SHOTS) do
    if frame >= s[1] and frame <= s[2] and (frame - s[1]) % s[3] == 0 then
      shot(OUT .. "shot_" .. frame .. ".rgb")
      break
    end
  end
  for _, p in ipairs(POKE[frame] or {}) do emu.write16(p[1], p[2], W) end
  for _, p in ipairs(ORS[frame] or {}) do emu.write16(p[1], w16(p[1]) | p[2], W) end
  mask = maskFor(frame + 1)
  if frame % 200 == 0 then trace:flush(); bin:flush(); cg:flush(); figures:flush(); snd:flush() end
  if frame >= END then
    if oam then oam:close() end
    trace:close(); bin:close(); cg:close(); figures:close(); events:close(); snd:close(); close_search()
    emu.stop(0)
  end
end, emu.eventType.endFrame)
