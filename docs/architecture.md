# Architecture

re-evermore is a C++17 engine for Secret of Evermore (SNES, 1995) for Windows. It reads the player's own ROM once, converts it into data structures of its own, and then plays the game from that data. No emulator and no code from the ROM runs. This document says where things live and how data flows. The rules the code follows are in [conventions.md](conventions.md), the plan and the milestones in [plan.md](plan.md), all documents in the [index](README.md).

## Principles

1. **Meaning first, SNES output second.** Game logic, the script VM, actors, menus and windows keep state with a meaning (map, camera, a figure at x/y with an animation frame, a window, a cursor). Only a separate output layer turns that state into SNES form (`PpuState`: VRAM, CGRAM, OAM and registers). Today every scene produces `PpuState` because the tests compare each frame byte for byte with recordings of the real game. Later a native output can draw the same state without the SNES limits.
2. **Data, not ROM code.** Bytecode (event scripts, animation scripts) and big tables (metasprites, songs) are read through a data view over the checked ROM. No ROM code runs.
3. **Swappable graphics.** The window and the scenes know only the `Presenter` interface. Direct3D 9 (runs from Windows XP) is the default, GDI the fallback; both show the same software-composed picture, so they are pixel-identical.
4. **Deterministic.** One logic frame is one step of a scene. The same inputs give the same frames, so a save slot is "the inputs since the start" and can be replayed. Frames the original loses under CPU load are never reproduced; tests compare such places tick by tick.
5. **Oracle tests.** Mesen2 recordings (checkpoints with VRAM, CGRAM, OAM, registers, sound) are the reference. A step is done when the engine equals them.
6. **Different dice.** The game rolls differently than the original. The original keeps turning its random number generator in an idle loop for as long as CPU time is left in a frame (`$8F97C8`), so the sequence cannot be computed from the game state; only a cycle-accurate emulation could. Formulas and thresholds are the original ones. Tests take the random words from the recording through a named seam. Evidence: secret-of-evermore-re `docs/rng.md`.

## Layers

Dependencies point downwards only.

```
app/ launcher/ setup/          programs: evermore.exe, launcher, installer
  engine/autopilot             plays a route with controller buttons, headless or in a viewing window
  engine/game                  session, game loop, flow of scenes, save slots, dev tools
  engine/scene  engine/debug   scenes (boot, name entry, load menu, intro, field), overlay and slot menu
  engine/script engine/sprite  script VM, actors, animation VM, sprite output
  engine/platform engine/menu  window, Direct3D 9 and GDI presenters, audio out; ring menu state
  engine/gfx    engine/text    PPU renderer and map drawing, text and windows
  engine/audio                 sound driver port (APU)
  engine/world  engine/combat  maps, movement and collision; combat rules without state of their own
  engine/codec  engine/rom  engine/save  engine/core
```

| Module | What it holds |
|---|---|
| `core` | bytes, colors, SHA-1, UTF-8, log, background mode (`EVERMORE_BACKGROUND`), handles |
| `rom` | recognizes the six retail releases, loads the ROM, strips a copier header |
| `codec` | LZSS, the 2D word codec of the map grid, the 16-mode tile codec |
| `world` | map blobs (header, triggers, families, blocks, animation), collision, step width, camera |
| `combat` | the rules of a fight as pure functions (ammunition, attack kinds, hit roll, attack strength, damage, evasion, weapon practice, loot, money, experience), the values of boy and dog by level, weapon and armor (`party_values`) and the data view of stat records, level tables and the hit threshold table (`CombatRom`). Depends on `core` only, draws nothing, random numbers come in through `RandomSource`. `scene/fight` applies it to the figures, `scene/party` to the party records |
| `text` | the game's text engine: dialogue tables, two variable-width fonts, windows, number format |
| `menu` | the ring menu as state with a meaning: the data view of its tables (`RingRom`), the inventory it reads and the ring lists built from it (`ring_lists`, also those of a shop from the list a script filled), the title line (`ring_title`), the geometry of icons and cursor, and the state machine (`Ring`: open, turn, switch rings, sub-rings, two-press confirm, close, and the buy and sell rings of a shop), one step per video frame. Takes keys as `RingKeys`, reports sounds, title writes and what the caller has to do (`RingOutcome`). Depends on `core` and `text/number.h` only, draws nothing. `scene/field_ring` drives it on the map |
| `script` | the event script VM (`vm`, `ops`, `expr`), the main-loop pieces the scripts rely on |
| `sprite` | actors (position, layer, frame, palette), the animation VM, the data view of metasprites, and the SNES output (display list, OAM, sprite character uploads, OBJ palettes) |
| `gfx` | `PpuState` (the contract), the renderer (pixel-equal to Mesen), dump loader, map drawing |
| `audio` | a bit-exact C++ port of the Squaresoft sound driver, APU, song data, the bounded sample buffer to the output |
| `scene` | the scenes themselves, see below |
| `game` | session, `Game`, `Flow`, stages, save slots, input, clock |
| `debug` | overlay, key help, slot menu (developer tools, not part of the game) |
| `platform` | Win32 window, display modes and Alt+Enter, presenter, audio output |
| `autopilot` | the route (`route`, goals read from text files), the pilot that chooses the buttons for the next frame from what it sees (`pilot`), its path search on the collision grid (`pathfind`) and the map picture for routes (`map_picture`), the run with its limits and findings (`autopilot`), the state dump (`report`) and the viewing window (`showcase`) |

## Scenes

A scene is a pair: the **state** (what the game knows) and its **SNES output** (how it looks as `PpuState`). Files ending in `_snes` are the output half.

- `boot` runs from power-on through the Squaresoft logo to the title screen, frame for frame (title script, bolts, actors).
- `name_entry` and `load_menu`/`load_confirm` are the menus after START.
- `script_map` is the main loop of a map with the game's event scripts: the script VM and its host (sound, map objects, frame waits, text windows, map changes), the figure pass and the camera. `map_snes` is its output half (map, figures, OBJ colors, BG3 with HUD and text, screens). The intro and the playable map share both; on the playable map the pad drives the boy and step, button and talk triggers start their scripts, in the intro the loop runs as a film without a player figure, where the pad only ends pauses and button waits in texts. `$0104` is polled once per video frame like the NMI does. Messages at the bottom of the screen are queued and timed in `script/text_box`.
- The ring menu on a map is a pair of its own: `field_ring` binds `menu::Ring` to the game state (request from Y or X at the start of the next pass, opening condition, `$0104`, grayed enemies, camera on `$143C`, weapon, ammunition and gear, the title window struct, icon animations) and `ring_snes` turns it into palettes and sprite draws. The ring tables (`menu::RingRom`) are read once by `GameData`. `script_map_ring` is the glue: a running message is closed before the ring opens and rebuilt afterwards (`$8CC906`, `$8CC920`), and while a ring is open the main loop does not run (the pass counter, random numbers, scripts, figures, tile animation, color cycles and HUD boxes stand), one step is one video frame. Projectiles in flight are not drawn then: only the main loop puts them into the display list (`$90DBC1`, called from `$8EE469`). The buy and sell rings of a shop run through the same pair, but a script opens them (expressions `$5A` and `$5B`, `ScriptHost::open_shop_ring`) and waits for the value: `field_ring` does the trade with money and inventory, `script_map_shop` opens and closes the windows ([slice/laden.md](slice/laden.md)).
- What a ring entry opens lives in its own files, again state apart from SNES output. Target selection is `field_target` (candidates from the figure chain by the mode of the entry, arrow, name for the title window). A status page is a `Page` (`page.h`): frames, text windows, palettes, sprite draws and what its keys do, one module per page (`page_*`). `field_page` runs the sequence around it (fade out, build, fade in, loop, back to the field), `page_snes` draws it on the menu screen the name entry uses too (`$8CBB0A`). The way back is `MapSnes::return_from_menu`: the original does not restore the map, it reloads graphics and tilemaps on top of what the menu left in VRAM (`$9092CC`, `$8CAED7`), and the engine does the same, so leftovers are equal byte for byte. How long the original computes on the black screen is lost time and not reproduced. R on the status page shows the dog (`page_status`), Select on Control Prefs toggles stereo and mono (SRAM `$306000`). An item goes from the target selection into an effect script (`effect_script`), which runs on the map after the ring has closed. Not built: the alchemy page and casting from the ring.
- The figures' values from level, charms and gear (`$8F8388`, `$8F855D`) are one pure rule, `combat::party_values`; `refresh_party_values` in `scene/party` reads the state and writes the two records. It runs whenever an item, the weapon or the gear changes (equipment of the figure pass and the ring); the status page, damage and shot power read the records. The ROM addresses of weapons and gear that combat, menu and scene share are in `core/item_tables.h`.
- A map change (`CHANGE_MAP`, `script_map_load`) fades out, loads the new room over what the old map left in VRAM and starts its enter script; the party walks in with a shared script (`$93A050`) that reads the direction the exit left behind. Like the original loader (`$9092B1`) it draws the HUD boxes again, which the cleared BG3 lost.
- `script_map_text` are the script text windows on the map: with and without ornamental frame (MSGBOX `$44`-`$47`), pauses, the wait for a button inside a text (`$8CA605`, `$8CA66A`) with the blinking mark of framed windows, and opening and closing: a framed window unrolls and rolls up one row per pass of the main loop like the original (`$8CB097`-`$8CB1A4`, `$8CB247`-`$8CB2B6`), the other windows open and close at once.
- The flight of the escape pod (opcode `$99`, `$80BC00` with kind 4) is a loop of its own and a pair of its own: `flight` keeps what the game knows (the way across its map, heading, height, brightness, the turn and scale of the map, color cycles, the two parts of the jet, run by the animation VM) and makes one pass per video frame; `flight_snes` builds the Mode 7 picture, the registers and the jet sprites from it. `FlightData` (map, graphics, sine, scale and sway tables) is read once by `GameData`. `script_map_flight` is the glue: the song, two sound commands per pass, no main loop while it flies, and the way back, which like the original clears VRAM and CGRAM and rebuilds window tiles and HUD but not the map (the script changes to the jungle next). The picture has no HDMA: the original turns and scales one flat Mode 7 plane per frame. The 147 frames the original needs to set the flight up are not reproduced. The other flight kinds of the routine (the plane the player steers and other flights) are not built. Scripts call two of them, kind 21 on map 54 and kind 22 on map 58: the original plays a list of buttons (`$80CB1C`) into the steered plane, in a second loop (`$80C961`). `ScriptMap::mode7_flight` leaves them out: the picture stays dark, the way back to the map runs as after any flight, the script goes on, and the flight is reported as a gap.
- `intro` runs the 1965 prologue (new game on a `script_map`) and hands over to the first map.
- `field` and `field_snes` are a map with its streaming, `actors`, `party`, `steering` and `player` are the figures and the player's control, `hud` the boxes at the screen edge with HP and charge line. `fight` is attack and hit on the figure blocks (rules from `combat`, ammunition, reaction, damage taken, a monster's death with experience, money and loot), `effects` the one effect list of the game (`$6387`: projectiles of `$4C` and the lightning bolts), `effect_script` the scripts of used items (their slots at `$3364`, animation at the target, particles, color cycles and the blend of the background, [slice/ringmenue.md](slice/ringmenue.md#using-an-item)), `numbers` the damage numbers over the figures (their own slots and script runner, drawn straight into the sprite list), `color_cycles` the turning colors a script starts on a palette row (`$B6`), `charge_glow` the palette blink while charging and the flash and sound when full, `player_combat` the part of `FieldActors` that connects the animation VM's strike, launch, sound and death commands with them. What a figure pass does to the rest of the game (start a death or hit script, take a defeated monster out of the chain, redraw the HP numbers) leaves it as a `FieldEvent`, which `script_map` carries out after the pass. `steering` holds the control blocks: scripted walks, and the trails that `trail` follows and `trail_search` builds and smooths over the cell tests of `world/path`. `partner` is the dog following the boy, fighting what comes near and sniffing while L or R is held (`$8FCFAD`: it walks to the sniffing point the figure pass picks), `monster` the behaviour of the enemies by their control type (`$8FCB75`): walkers evade while charging, walk into line, shoot and go back home, flyers hover and then do the same, rooted ones only strike what comes in reach. Dog and enemies share the fighting steps (`engage_target`) and the control blocks. `actors_random` are the random draws every figure pass makes before the figures and the sight check of six figures per pass that moves figures between the chain and the waiting list (`$8FDC4F`). `actors_spawner` is the spawner list of `$C2`: places that make figures at the edge of the picture and take them back when they go out of sight (`$8FDD65`, `$8FDEEB`). `player_view` is the camera and the views of the figures for the output.
- `text_screen` is the text display of the event scripts: two windows, each with its record in the VM memory (position, tiles, frame kind), its content and whether it is open. Everything uses the main window (`$034D`) except the purse beside a dialogue (script commands `$9F` to `$A1`, `script_map_purse`) and the purse of a shop ring (`script_map_shop`, record `$03DD`), which have the second one (`$0435`); its coin is a sprite (`FieldActors::purse_coin`, in a shop ring `ring_snes`). `text_screen_snes` is the output on BG3 (tilemap mirror, window tiles, text colors), main window first.
- Death: `fight` starts a figure's death script or lets it fall (`$9084AC`), `partner` keeps a fallen dog lying and trailing. When the boy falls, the next pass starts the game over: `game_over` is its state (phase, fade step, where it leads), `game_over_snes` the colors, `script_map_death` the sequence on the map (and the healing command `$95` death scripts use). The map scene then exits with `Title` (restart at the logo) or `Retry` (name entry with the old name and a new game that starts in the jungle, flag `$499`), which `Flow` turns into the next scene.

What a scene leaves for the next one (the original cleans up nothing, the next scene builds on the leftovers) is the `SceneCarry`: the VM memory, bank `$7F` of the last map, and for a map that continues an intro the `MapHandover` (map, SNES output with its queues, text display, last picture). A map load also puts bank `$7F` (grid and stamp records) into the VM memory, because steering without a control block reads there like the original (`follow_trail`). The map scene shows the carried text display with its first frame, because the original uploads a window closed by a script only in the next vertical blank.

## Data flow of one frame

```
keys (window) -> KeyMap -> pad bits -> Flow::step -> current Scene::step
                                              |            |
                                   next_scene() on exit    v
                                                        PpuState -> ppu_render -> Image -> Presenter -> screen
                                                        sounds,  -> SoundSink (GameAudio) -> sound driver port
                                                        song           one logic step of sound
                                                                       -> SampleBuffer ==> audio out (own thread)
```

`Session` creates the data (`GameData`, read once from the ROM), the first scene, audio and `Game`, and runs the main loop on a fixed logic clock (60 Hz, or 50 Hz like the European original) separate from the display rate. `Game` adds the developer tools (pause, single step, fast forward, layer switches, nine save slots with preview, restart of a scene, skipping a running film). `Flow` owns the current scene, decides the next one when a scene exits (title, name entry or load menu, intro, field) and records all inputs. A save slot is a copy of the scene plus the input list; from a file it is replayed in slices over several loop passes. Scenes whose script commands point into them (power-on, intro, the playable map) copy themselves by replaying their inputs since they were entered; the playable map also keeps a copy of its state every 600 frames (when no command is waiting), so a snapshot replays at most that far.

Fast forward does not change a frame: the clock (`game/clock.h`) says how many ticks are due, `logic_steps` multiplies them by the speed step, and only the last state of a loop pass is drawn.

## One time source

The logic is the only clock for picture and sound. `FrameClock` says how many logic steps are due; nothing else reads the time or counts frames of its own.

- **Each logic step drives the sound chip by one step.** `Game` hands the scene's new commands and a changed song to `SoundSink`, then calls `step()`. A command goes out at the start of the step in which the scene sends it. At 50 Hz a step is exactly one PAL frame (425568 master clocks, `audio::steps_master`, not 1/50 s), so the chip gets its commands at the same times as a reference fed by frame number, which the tests compare bit for bit. A run of the game is still not sample-equal to the console: commands lose their offset within the frame, song uploads are estimated and the engine does not reproduce the frames the original loses. At 60 Hz a step is a sixtieth of a second: the chip runs in real time, so music keeps its tempo and effects stay on the picture, while waits that scenes count in frames pass 1.2 times faster than the upload they stand for.
- **Commands wait for each other like on the console.** Several commands of one step, or commands sent while a song is still loading, go out one after another once the driver has acknowledged the previous one. The first command after the start of a song always waits for the driver to take that start: the driver is still clearing the echo buffer then and would otherwise find only the later command on the ports.
- **Only `SampleBuffer` touches real time.** The logic thread fills it with the samples of each step, the output thread drains it. Empty means silence (and it refills before playing again), full means the oldest samples are dropped. Fast forward advances the chip but discards the samples. Pause, the slot menu and loading make no step and are therefore silent.
- **One place for jumps.** Start, skipping a film, loading from memory or from a file, restarting a scene, `-load` and `-goto` all end in `Game::jumped()`: the sound is reset, the commands sent before count as sent, and the song of the new place starts. A reset restores one of two states prepared once at startup: switched on freshly when the game stands at the first frame of the logo (the chip then loads driver and song 0 during the first frames like the original), otherwise a snapshot with both already loaded.
- The sound chip can run ahead of the logic for a moment, because the driver clears the echo buffer after a song load in one piece (about 150 ms). `Sound::take_samples` hands out only the samples up to the logic time, so what is heard stays aligned.

`re/timeline.h` from anvil is not used: the engine's tick count is `Flow::ticks()` (restored with every save state), and `FrameClock` also needs the time to the next tick, so adopting it would mean two counters.

## Starting somewhere else

- `game/startup` builds the first scene (power-on, `-room`, `-start` from an oracle checkpoint) and reads the save state of `-load` (a slot or a slot file), checked against the ROM and the start like a slot loaded with F9.
- `game/headless` (`HeadlessRun`) plays one frame per pass without clock and picture. Scripted keys go to a window of its own that is never shown, so the real keyboard and focus cannot change the run. `-shot-at`, `-shots` and `-goto` use this one loop. It refuses a target before the frame it starts at, and captures never skip a film.
- `Session` applies `-load`, then `-goto`, before the visible window exists. During this jump the game is muted (`GameSetup::muted`) and no film is skipped, so the sound chip does not run at all. `Game::unmute` then does the same as after any other jump. `-speed` takes effect when the window loop starts.

## Autopilot

`engine/autopilot` sits on top of `game` and uses only its public interface: it builds a `Game` from power-on, reads the running scene (`Flow::scene`, `FieldStage::script_map`, the name entry state, the ring) and answers with pad bits that go in as a keyboard state through `Game::update`, the same way real keys do. It never writes into a scene, loads no slot and jumps nowhere; there is no autopilot code in the scenes. The route is a list of goals per section in `tests/playthrough/NN_name.route` (grammar in `autopilot/route.h`), read at run time. Every goal has a limit in game frames.

What the scenes cannot do they report through `Scene::report` (`SceneReport`): a halted script VM, the paths not rebuilt (`FieldActors::gaps`) and how often god mode prevented a death. `Flow::report` keeps the reports of the scenes it has left, and records the fallback after the prologue. The sound chip runs along without a device, so a driver path that is missing shows up too. The run fails on a limit, a halt or any such report, except the gaps a route section declares (`gap <message>`); those are listed on every run, and the run fails once one of them no longer appears.

God mode (`GameSetup::god_mode`, `-godmode on`) is the only help: a hit that would kill the boy or the dog leaves them 1 HP (`combat::suffer` is unchanged, `Fight::suffer` applies it), and each time is counted.

`autopilot/showcase` (`-showcase`) is the same run with a window: a spectator window (`WindowOptions::spectator`: never activated, not topmost, no full screen, no vertical sync so that fast forward draws every frame) on the tile given by `-showcase-window`, with the step of the route and the number of helps in the corner. It does not set background mode, reads and writes no ini, and plays sound only with `-showcase-sound` at speed 1. The final picture stays for ten seconds, then the program ends; `-showcase-hold` keeps the window until it is closed.

`autopilot/record` (`-showcase-record <file.mp4>`) is the same run without a window as a video: one picture per logic frame and the samples of that frame (`Options::audio`) go to ffmpeg, which scales to 1920x1080 and joins picture and sound. The picture is the window's 16:9 one (`record_picture`): widescreen where the engine has it, otherwise centred with the blurred border, plus the showcase caption (step and helps) in the top right corner. `-showcase-nomusic` (also with `-showcase`) leaves out the music: the sound driver reads volume 0 for the song voices (`Driver::mute_music` is `set_music_volume(0)`, effects use their own volume `$62` and stay). Ambient layers that are part of a song are muted with it.

## Test seams

Tests drive the same classes the game uses, without a window, sound or real time:

- `PassClock` and the trace of a Mesen run map oracle frames to engine ticks (`tests/support.h`). While the original loads a song its NMI is off, so the clock keeps those frames on the picture of the music command.
- On the first playable map (70) the original loses ticks when scripts load songs and in the menus. The E2E test reads a recording of its main-loop passes (`.local/field/trace-s11/passes.txt` up to map 92, else `trace-slice` up to checkpoint 123, else `.local/field/trace-map70/passes.txt` up to checkpoint 101, how to make them: [slice/takt.md](slice/takt.md)): passes are counted on both sides (a script command that waits for a frame adds a frame without a pass), keys and checkpoints of an oracle frame belong to the pass that had started by then, and after every pass the boy and the camera are compared with the trace. Without the recording the keys are fed by frame number and the test case counts as skipped.
- Time in the ring menu: it counts video frames, not passes. The E2E test feeds the keys frame by frame from the last pass while `ScriptMap::in_ring()` is true. The original loses a video frame after some title lines; the engine does not, and `tests/test_ring_field.cpp` skips those frames to compare picture, OAM and ring state of the first ring session one pass at a time. Pages count as ring time (`ScriptMap::in_ring()`). The engine is back from a page earlier than the original, so the same file compares the field after the same number of passes (`state_20318`: VRAM, CGRAM, OAM) and the brightness steps without their durations. What the oracle never presses on the pages and in target selection is tested from the code in `tests/test_ring_pages.cpp`.
- `tests/test_ring_oracle.cpp` replays the ring menu runs of secret-of-evermore-re: one engine step per pass of the original's ring loop (the original loses a video frame after some title lines), and in every frame with an open ring the state, the keys left in `$0104`, every icon and cursor position, every sound and title text are compared.
- `combat::RandomSource` lets a test set the four words of the random generator as recorded; `tests/test_combat.cpp` replays the hit and damage rolls of the combat runs of secret-of-evermore-re this way. In the scenes the random numbers are those of the VM memory (`$80859B` on `$0133`); only tests set the recorded state (principle 6).
- The fight test (`tests/test_fight.cpp`) enters a recording of the first fight at frame 21238 (up to there the ring menu still writes palettes, VRAM and OAM), sets the recorded random state before every pass and compares boy, robots (including their behaviour state, target and position), ammunition, effect list, hits and sounds frame by frame up to the song of the victory scene, and OAM, sprite characters, HUD lines and OBJ colors at seven frames. Nothing leads the robots. A second seam, `FieldActors::idle_search`, lets the path search of the idle loop (`$8F97C8`) go as far in each pass as the original did: that amount depends on the spare CPU time like the random numbers. The game searches one full round per pass. With the random state alone the run is equal up to frame 21760; from there a robot follows a path that the engine has smoothed one frame earlier. A third case plays the fight from checkpoint 78 without any seam. The game never sets these seams.
- The death test (`tests/test_death.cpp`) enters recordings of the original in which `tools/oracle/death_watch.lua` lowered HP in WRAM, and makes the same writes through the seam. It compares boy and dog pass by pass, the fade steps, music commands and pictures of the game over. Without the recordings those cases are skipped; further cases need only the ROM (no key moves a fallen boy, restart and retry reach their next scene, god mode lets nobody die).
- `GameSetup::map_seam` runs before the figures of every pass on the map. The E2E test feeds it the random state of the original from `trace.csv`: the original stirs it in its idle loop, and the path search that scripted walks use depends on it. `GameSetup::search_seam` is `FieldActors::idle_search` for the whole run: the E2E test lets the search go as far as in the fight recording, which the pictures of the fight and of everything after it (checkpoints 93 to 101) depend on. The game never sets either.
- The seam of `map_seam` also runs once when a flight starts (`$0E72` holds its kind then). The E2E test sets the frame counter `$0100` there to the original's value: the way of the flight rests while bit 2 of that counter is set, and the original does not count it while it loads a song. Checkpoints 102 to 105 are counted in frames from the start of the flight (`tests/e2e_run.h`), since the flight has no pass counter.
- The dog test (`tests/test_movement.cpp`) uses the same seam to feed the random state of the original, and once more with boy, dog and control blocks before every pass, so that each step of the follower is compared on its own. Both runs also compare the sniffing point (`$1455`-`$145E`), which the engine picks itself.
- Checkpoints from 124 on continue the oracle run from checkpoint 123 and lie in `.local/oracle/s11/` with their own `trace.csv`, which the E2E test appends. The case `e2e_jungle_exit_matches_oracle` enters the map from the dump of checkpoint 128 and compares the way into map 92 on its own, with the same seams, so that this stretch is also checked without the run before it.
- In the jungle (maps 56 and 92) the E2E test takes more seams from a recording (`.local/fight/jungle-s11` from checkpoint 105 on): the random state before the figures of each pass (`rng.txt`, `combat_probe.py`: the idle loop goes on stirring it after the end of a video frame, so `trace.csv` is not enough there) and how far the path search of that loop went (`search.txt`, `tools/oracle/search_count.py`: for every call of the loop the number of rounds and the control block and phase it starts from). Matching the cursor alone, as the fight does, is not enough there: the original gets through several hundred rounds a frame. Once, at the first pass in the jungle, it also takes the timer `$0E9A` from `frames.bin`: when it expires it draws twice before the figures. This covers a deviation that is still open: up to the jungle the engine's timer does not match the original (it is still 0 at checkpoint 72, and at 98 to 100 it moves while the original's stands still). It sets the frame counter `$0100` to the original's value, which the blinking mark of the texts reads. A checkpoint shortly before the end of a pass in which the original loaded the map is counted back from the next pass. `tests/e2e_jungle.cpp` compares the figures after every pass with the pass recording, and from `frames.bin` the scripts holding the boy; every pass must be equal. The village run after the ambush (checkpoints 138 to 152) uses the same path search recording from `.local/fight/village/search.txt`, because villagers walk on searched paths (`docs/slice/speichern-laden.md`). `EVERMORE_E2E_OUT` moves the pictures and dumps of the run to another folder.
- The attack test (`tests/test_attacks.cpp`) enters recordings of the jungle in the same way (`tests/probe_run.h`, shared with the death test): random state, pokes and the path search of every pass come from the recording, and all figure blocks of the chain are compared word by word after every pass.
- `IntroSeam` lets the comparison with the oracle align what depends on when the player pressed START in the original: the figure phase `$0F38` and the pass counter `$0B19` (the charge blink reads it). The game never sets it.
- `tests/e2e_fight.cpp` compares song, weapon, values, counters, rewards and the figure chain after every pass from checkpoint 73 to the victory scene, and every sound command `$04`/`$30` with its frame, against a recording of that stretch.
- `IntroScene::set_bolt_rng` feeds the recorded random state of the original into the lightning bolts of the intro. The original stirs it in its idle loop, and the shape of the bolts decides which sprite slots are used. The same random numbers set the screen shake, and with it which map cells the streaming writes.
- `SoundSink` is the seam for sound: tests record the calls (`tests/game_support.h`) or run the real `GameAudio` without a device and drain its buffer step by step (`tests/test_audio_game.cpp`), which checks that sound and logic stay within one step after every jump.
- `GameSetup::skip_intro` is off by default, so tests, the gallery and oracle comparisons play every film as the original. In background mode without switches nothing jumps and the speed is 1.
- E2E tests (`tests/test_e2e.cpp`, the comparison of one checkpoint and the named deviations in `tests/e2e_compare.cpp`) compare the whole run against the checkpoints; checkpoints that still differ are listed with their reason, and the test turns red when one of them becomes equal. The run itself (inputs, clocks, seams) is `tests/e2e_run`. The test also fails when a script VM halts anywhere in the run.
- `tests/test_playthrough.cpp` takes the same run into the victory scene and then plays on without any recording until the player controls the boy again in the jungle (B tapped there for the text boxes) and the boy walks on a key press. A halted script VM means no script runs any more and the boy may never move again, so this case turns red then and names the command.

## Programs

- `evermore.exe` (`app/`): command line (`options`), window, session. `-shot`, `-shot-at` and `-shots` save pictures and exit (`tools/shots.py` uses the first two for the README gallery). `-autopilot` and `-showcase` run the autopilot instead of a session; both refuse every other way to start or to feed keys.
- `re-evermore-launcher.exe` (`launcher/`): the launcher of [anvil](https://github.com/maluramichael/anvil) (`anvil::launcher` for logic, ini files and the start, `anvil::launcher_ui` for the window with the title picture from edge to edge and the spine of the case beside the settings). `launcher/evermore_launcher` only describes this game: one control per setting and per start switch, the two ini files (`launcher.ini`, `evermore.ini`), the ROM check, the engine's key names and the pictures in `launcher/art/` (title picture, lettering, spine; composed from the game's own art). Capture switches, `-quit`, `-background`, `-autopilot` and the `-showcase` switches are not saved. `tests/test_launcher.cpp` reads `app/options.cpp` and fails for a switch without a control or a stated exception, and feeds the command line to the engine's parser.
- `re-evermore-setup.exe` (`setup/`): per-user installer, asks for the ROM.

- macOS and Linux build `evermore` and `re-evermore-launcher`, without an installer. The platform layer has one implementation per system, CMake picks it: `platform/window.cpp` (Win32) or `window_sdl.cpp` (`re::sdl::Window` from anvil), `win32_util.cpp` or `util_posix.cpp`. The menu text is `re::SystemFont` from anvil (`anvil::text`: GDI, Core Text, FreeType) on every system. Sound output is `re::AudioOutput` from anvil on every system (`game/game_audio`). Shared code includes `platform/os.h`, which takes anvil's `re/os.h`: `windows.h` on Windows and small stand-ins (`HWND`, `DWORD`, `VK_*`) elsewhere. See `docs/macos.md` and `docs/linux.md`.

Whoever adds a module, moves code between layers or adds a setting updates this file in the same commit.

## Internal menu (re/menu.h from anvil)

`re::menu::Menu` is the shared frame of the internal menu (playbook handbook section 37): tabs, entries as data
(toggle, choice, number, key, action), navigation, values read from and written to the game's ini through a `Store`
callback pair (unknown keys stay), labels through a language callback, drawing only through `Canvas` callbacks in
virtual pixels with a scale. It never opens when `set_allowed(false)` (background mode, autopilot). It comes from
[anvil](https://github.com/maluramichael/anvil) (fetched by CMake on a fixed tag, never changed here). `set_developer` follows the
cheats switch (`-cheats on`, launcher "Cheats"): without it there are settings and saves only. `engine/debug/menu_entries.*` is evermore's table (what `evermore.ini` reads today) and its ini store.
Skip the intro and Logic rate (tab Game) only take effect at the next start: the menu writes them into `launcher.ini` under the launcher's keys (`skip_intro`, `hz`), and the launcher passes them as `-skipintro` and `-hz`.
F10 (changeable: `[keys] menu`, `-menukey`, launcher page Controls) and Esc open the slot menu; loading is F9 only.

The look (#3769) is a separate layer in window resolution, not part of the game picture: `ui/internal_menu` paints a
small centred panel with tabs on top (Spielstände with the nine slots and preview, then Graphics, Controls, Language,
and with cheats on also Cheats and Developer) into an `Image` with alpha, with the system font (`re::SystemFont` from anvil, scaled with the HUD/UI size).
`game/menu_ui` glues it to the game: it reads the keys before `Game::update`, applies changed settings (display
mode, borders, integer scale, widescreen, HUD position, UI size, menu key, developer switches) and writes them to
`launcher.ini` and `evermore.ini`, and hands the layer to `Window::present(image, overlay)`, which blends it in the
presenter (Direct3D shader, GDI and software reference alike). The game keeps owning the open/closed state and the
slots. The teleporter (`game/teleport`) leaves the running map through the original's CHANGE_MAP ($8CDF5A), so the
scripts of the target map start as on a normal way in; a jumped run keeps its developer slots in memory only. Texts go through `menu_label` (English table, the start of the language interface); other ROM languages are
not extracted yet.

## Dialogue languages (text/language)

The German, French and Spanish releases run the same code as the English one. Their event scripts differ in the text
ids (3 080 texts, the later ids are shifted), in call targets (code and scripts moved) and in a handful of inserted
instructions; the text window commands are the same. `language_text` therefore keeps no id table: it looks for the same
text command in the same script of the other ROM, near the same distance from the script start or end, takes the place
whose neighbouring bytes match best, and decodes with that ROM's own follower table (its address is the operand at
$8CD199). Measured over all scripts, including those only reached by a call, every text command resolves. Code, maps,
scripts and the font stay English. The VM remembers where it read each id (`script::Vm::fetch_text`), so the language
can change while the game runs; text already on screen stays. The save location stays English so the `.srm` does not
depend on the language.

Menu strings and names (items, weapons, formulas, descriptions) are one block of zero-terminated strings in bank $C5
(Europe and Germany) or $C4 (France, Spain), in the same order in every release. `translated` pairs
them once per language, counting from the title "Window Prefs" in both directions; every reader of such a string asks
it with the Europe address (`page_rom_text`, `RingRom::name`, `localized` for the strings `GameData` keeps). The test
checks all 162 ring entry names against each language ROM's own table. Not translated: labels drawn as graphics, the
default dog name (it goes into the save). The US ROM uses another codec and is not a language source.

## Widescreen (scene/wide_view, gfx/wide_layout)

In the window the map scene can show more map than the original (`-wide on|off`, default on; off in background mode and
for shots unless `-wide on` is given). `wide_layout` (pure, tested) decides how many pixels come in left and right
(window width / scale, the view stays in the middle, the rest shifts at the map edge, small maps stay narrower). The room
it may use comes from `FieldSnes::room_around`: the connected part of the map around the view's centre (searched from the middle, so a blank column scrolling into the view does not make the picture jump, #3981), ending at the map edge or
at a column whose cells are empty in both layers (map 81 holds several hut interiors side by side, the neighbour must not
show); the camera is read as a signed 16-bit value (small rooms have it left of the map). `render_wide` composes the picture: the
middle is exactly the original picture; each side is a strip rendered by the same PPU renderer from a copy of the state
whose BG1/BG2 tilemaps are rewritten for the shifted cells (`FieldSnes::write_strip`, tested for seams; it follows the
PPU scroll registers of the middle picture, which lag the field by a frame while walking), with the actors placed by a
fresh `SpriteSnes` per strip (no load budget; only actors within 96 pixels of the strip are drawn, far ones would push
visible ones out of the tile slots). The strips also draw the actors of the waiting list (`$3DE1`,
`actors::parked_actors`): the original parks NPCs outside its 256 pixel view and would only show them at its edge. This is
display only; a parked actor stands still in its last pose, one that never appeared in the first pose of its script. A walking or flying enemy
that never appeared is left out (#3979): it is not awake yet and would hover motionless next to the picture. The
HUD (BG3 boxes and HUD sprites) can sit in the middle or at
the window edges (`-hud edges|center`, scaled by `-uiscale 1..4`), found as the pixels that differ between two renderings of the middle with the same fresh sprites, with and without HUD (#3980): the plain one is
without BG3 and HUD figures; it stays at the edge while a text window is open above it and goes back to the middle only when a window reaches into
the HUD rows. The flight scene (Mode 7) widens too: the plane wraps, so the strips are the same matrix at columns
beside 0 to 255 (`render(state, hidden, mode7_shift)`), the jet only in the middle. Otherwise only plain map pictures
widen; ring pages, title and menus keep 256x224 with the border. `Window::wide_width` gives the width the window can show.
Taller views and a separate world scale are not built.
