# Plan and technology

An engine of its own for Secret of Evermore (Squaresoft, SNES, 1995). Derivation, sources and decisions are in [archiv/exploration.md](archiv/exploration.md) (German). This document says how it is built and how far it is.

## Goal

`evermore.exe` takes the player's own ROM (Secret of Evermore (Europe)), converts it once on first start into data of its own, and then runs on that data only. Today it still reads the ROM at every start. No emulator and no ROM code at run time. Scripts and animations come from the ROM as bytecode and run in interpreters of our own, graphics and sound are our own code, the rest of the game logic is rebuilt. In the end the whole game can be played from the title to the credits.

## Technology

- **Platform:** Windows XP SP3 (32-bit) and everything after it (card #3944, before that only Windows 10 x64). Visual Studio 2022 with toolset v141_xp, Win32, C++17, static runtime, CMake 3.20 or newer, as in the playbook of the re- rebuilds (HANDBUCH.md section 1, not in this repo). Graphics Direct3D 9 with GDI as fallback, sound DirectSound, no import that XP does not export (`tools/xp_check.py` in CI). The game is built with `tools/build.py` only (`-A Win32 -T v141_xp`, folder `.local/build-xp`); the check builds of `tools/check.py` (format, tidy, ASan) still run with v143 and x64. Whether it runs on a real XP and Windows 7 is checked by an external tester; until then the import check counts. macOS and Linux build natively over SDL2 ([macos.md](macos.md), [linux.md](linux.md)).
- **Build:** `uv run --no-project python -I tools/build.py` (at most 4 parallel jobs, tests in background mode against `.local/roms`). `tools/build_setup.py [--version x.y.z]` builds like CI does and tests without a ROM.
- **Compiler options** (`CMakeLists.txt`): `/W4 /WX /utf-8 /EHsc /Zc:threadSafeInit- /Zc:__cplusplus`, `/MP4` in the normal build, `/permissive-` only in the check builds (`RE_CHECK`), definitions `WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0501 WINVER=0x0501 UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS`. `/Zc:threadSafeInit-` because thread-safe initialization of static locals needs TLS calls that XP does not know.
- **Graphics (from M2):** the graphics layer can be exchanged (set on 2026-12-06: later for example OpenGL or Vulkan): `Presenter` is a narrow interface with a factory by name, Direct3D 9 (from Windows XP) and GDI are the implementations (since #3944, before that Direct3D 11 with WARP). The picture is always made by the software reference (`compose`), Direct3D 9 only shows it (page flip, exclusive fullscreen). So both are pixel-identical, and picture tests run in CI without a graphics device with GDI. Virtual area 256x224, integer scaled after HANDBUCH.md section 5, more map on wide screens, status bar anchored to the bottom edge.
- **Sound (from S2):** a sequencer of the Square driver and an S-DSP (BRR, ADSR, Gaussian interpolation, echo) as our own code (`third_party/snes_dsp`, written after ares, Gaussian table from LakeSnes), output through DirectSound (SDL2 on macOS and Linux). No SPC700 at run time.
- **Tick:** game logic at a fixed 60 Hz like the US release, the tempo of the Europe data adjusted; `-hz 50` (or the logic rate setting) runs it at the PAL rate. The display is free. The logic is also the clock of the sound ([architecture.md](architecture.md), "One time source"): every logic frame drives the sound chip by one tick length, song and effect starts apply from their logic frame on, without a logic frame (pause, menu, loading) it is silent. At 60 Hz the tick length is one sixtieth of a second, so the music keeps the tempo of its timers in the sound chip.
- **Bugs of the original:** rebuilt faithfully, each fix as an option of its own.
- **ROM:** recognized by the SHA1 of the headerless file, all six retail releases by name, only Europe is accepted to play (US follows soon). The German, French and Spanish releases add their texts when they lie beside it. Data from the ROM will later go into a data file of its own under `%LOCALAPPDATA%\re-evermore` (format version and ROM hash in the header).
- **Oracle:** Mesen2 with Lua as a development tool (dumps of VRAM, CGRAM, OAM, WRAM), never part of the engine. Tests with ROM data run locally and count as skipped on GitHub.

## Structure

Layers, modules and data flow: [architecture.md](architecture.md).

## Milestones: slice 1 in game order

Set on 2026-12-06: a clean slice from the start, in game order: menu and music, create, load and save saves, intro, the first level, the first two enemies, the ring menu, the jet, the crash landing and the jungle. Nothing out of order, everything correct from the start.

From that follows: things are built in the order in which the game runs, and a step is only done when it equals the original. "Equal" means: picture and state at the checkpoint of the oracle match (picture pixel-identical in the 256x224 cut, for music the output against the APU dump of the same moment). `evermore.exe` starts like the game at power-on; the map selection in the launcher remains a developer tool.

**Oracle:** a Mesen2 run from power-on with fixed inputs (`secret-of-evermore-re/tools/mesen/slice_oracle.lua`) that stores picture, VRAM, CGRAM, OAM, WRAM, PPU registers and APU state at every checkpoint, and save states for entering in the middle of the slice. It also fixes which maps, scripts, songs and graphics the slice needs ([slice.md](slice.md), German). Mesen runs only through `soe.mesen.run` (one instance per machine).

| No | Step (names from memory, the oracle confirms them) | Done when | State |
|---|---|---|---|
| S0 | Oracle from power-on, checkpoints, [slice.md](slice.md) | all checkpoints up to the first playable map stored reproducibly | done: checkpoints from power-on to the ambush, two runs byte-identical |
| S1 | Power-on: logos, opening up to the title | every picture equals the oracle, same tick | title scene built including lightning and lettering (`title_slice_checkpoints`, `e2e_flow_matches_oracle`); lost ticks of the original are not rebuilt |
| S2 | Title picture with title music | picture equal, music equal to the APU dump | title song (song 1) 30 s bit-identical to the real driver, from the ROM only; picture as S1 |
| S3 | Title menu: new game, load | pictures and flow equal | in progress: load menu and load question pixel-identical (`e2e_load_matches_oracle`) |
| S4 | Enter names, create saves, save, load (SRAM format, import of real saves) | a save of the original loads, our own save loads in the emulator | in progress: saving byte-identical to the SRAM of the original, loading the slot from the village equal, naming the dog built and compared ([recording](slice/speichern-laden.md), German) |
| S5 | Prologue (Podunk 1965) from the scripts of the game | every picture at the checkpoint equal | in progress: prologue tick by tick equal; open: HUD at the end and some checkpoints ([state](plan/s05-vorspann.md)) |
| S6 | First playable map: walking, camera, collision, dog | picture equal, movement equal for equal inputs | in progress: walking, camera, triggers and dog equal; open: running and combat branches ([state](plan/s06-erste-karte.md)) |
| S7 | First fight: the two robots | equal hits and damage for equal inputs, beatable | equal up to the victory scene (E2E 93 to 97 required) ([state](plan/s07-erster-kampf.md)) |
| S8 | Ring menu with all menu items | every menu picture equal | in progress: rings and pages equal; open: alchemy, items and formulas ([state](plan/s08-ringmenue.md)) |
| S9 | Jet and crash landing | pictures equal | in progress: victory script and flight equal; open: how the flight is set up ([state](plan/s09-flug.md)) |
| S10 | Jungle: walking around | picture and movement equal | equal to the end of the oracle run (E2E 106 to 123), death and game over built ([state](plan/s10-dschungel.md)) |
| S11 | From the jungle to the map of the raptors (92) | picture equal, player controls there | the way to map 92, ambush, village and hut up to the alchemy lesson equal (`e2e_ambush_matches_oracle`) ([state](plan/s11-raptoren.md)) |

The state documents under `plan/` are German. The table ends with S11, the last step of the first slice. What is still missing after it is counted in [plan/restumfang.md](plan/restumfang.md) (German), features in [progress.md](progress.md).

## Path to an engine of its own

Without SNES limits (set on 2026-12-06: first in SNES format, but with state of our own for a later output without the SNES). For now the scenes build the picture state in SNES format (`PpuState`), because only that way can every picture be proven byte-exact against the oracle. The goal after that is an output of our own without SNES limits (wider, more map, no sprite limits, HUD at the edge). So this already holds now:

- Every scene keeps its state with meaning (map, camera, characters with position and animation, text window, palettes, menu cursor) separate from the part that makes VRAM, OAM and registers from it. Game logic never reads or writes VRAM or registers.
- What is only needed for equality with the original (leftovers in registers, ring buffer remains, order of writes) stays in the SNES output and is commented as such there.
- Logo and title are fixed picture sequences and may stay entirely on the SNES level.

A second output comes later that draws the same state directly; the SNES output stays as a test tool.

Basics the slice needs on the way (earlier milestones, cards 3369 to 3372):

| No | Content | State |
|---|---|---|
| M0 | Skeleton, ROM check, background mode, icon, setup, CI | done (#3369) |
| M1a | Format gaps: maps | all 127 maps in grid and stamps byte-exactly equal to the loader of the game (`secret-of-evermore-re/tools/verify_rooms.py`, commit 047144c); Europe dialogues decoded (`text_all_decode`, `text_all_match_python`); CHR and palettes: see M2 (#3370) |
| M1b | Extraction in C++, own data file | codecs and room parser in C++; the data file is missing (#3371) |
| M2 | Drawing | software drawing, Direct3D 9 and GDI (before #3944 D3D11 with WARP), priorities, parallax, animation, camera, display tests, `-shot`, gallery; all 127 maps against the dumps of the loader (`field_all_maps_match_loader_dumps`, references `secret-of-evermore-re/assets/dumps/snescall`): tiles equal except map 41 (slot 160), colors equal except 2 maps (99 one palette row, 100 in the middle of a color fade) and graphics slot 160 on map 41; open are these 3 (`kOpen` in `tests/test_field.cpp`); on entry a color cycle is only one rotation behind if its upload still waits in the CGRAM queue ($1292 to $1290, $8085FA) (#3372); wide screen in the window (`-wide`, `-hud`, `-uiscale`, `scene/wide_view`, #3726): more map left and right including characters, HUD at the edge, the middle exactly the picture of the original |

Sound moves forward (S2 instead of M8), because the title picture already has music. The music driver is built as a C++ rebuild of the Square driver (bit-exact, no SPC700 at run time), also in public (decision of 2026-12-06).

## Lost ticks

Where the original loses main loop passes under CPU load (for example the title from the lightning on), the tests check tick by tick (picture F of the oracle against the scene state after as many ticks as the original managed up to F). Decision of 2026-12-06: stutter and lost ticks of the original are never rebuilt, not even as an option (improve everything); the engine always runs smoothly. They could only be predicted with a CPU timing model. An intended consequence: where the original loses ticks (for example the title from the lightning on without a key press), our flow runs on a little earlier than a recording of the original.

The same holds for work the original does in the rest of the computing time of a frame: the idle loop `$8F97C8` (path search of the control blocks) keeps advancing the random number as often as there is time (secret-of-evermore-re docs/movement.md). The engine does not rebuild that; where the random number becomes visible (quakes, lightning) the tests only check what does not depend on it (named exceptions in `tests/test_intro.cpp` and `tests/test_e2e.cpp`). This is an interpretation of the decision above, not expressly confirmed. Likewise the frame phase of the character loop `$0F38` when leaving the title depends in the original on when START comes and how many ticks were lost up to then; so it is player input, not state. The comparison with the oracle takes it at a named test seam (`IntroSeam` in `engine/game/flow.h`, set only by `tests/test_e2e.cpp`) from checkpoint 20, as it takes the input times; the game never sets the seam (decision of 2026-12-06).

The repo goes public on GitHub with the first picture from its own extraction (decision of 2026-12-05), with a normal history (HANDBUCH.md section 15).

## Open points

- Drawing in 1920x1080 with blurred borders: `compose` 7 ms, Direct3D 9 in total 9 ms per frame on the build machine (before with Direct3D 11 hardware 3.5 to 4.3 ms); the read-back (`GetRenderTargetData`) takes about 45 ms and only happens in tests and `-shot`. GDI on the GitHub runner is not measured yet.
- On maps with parallax (for example 56, 65) the front layer sits offset in `-shot` because it scrolls differently in the game; comes with M2.
- The setup does not yet accept a ROM in a .zip.
