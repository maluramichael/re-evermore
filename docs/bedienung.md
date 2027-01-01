# Developer keys, slots, exit codes

Switches, examples and game keys are in the [manual](manual.md#command-line), the full list comes from `evermore.exe -help` (`app/options.cpp`).

- `-room` opens the map view of that map directly, `-start` a checkpoint of the oracle (if no event script runs there, for example from `72-erste-spielbare-karte` on, the arrow keys steer the boy instead of the camera; development only; for this the loading of the Mesen dumps, `gfx/ppu_dump`, is part of the engine library and so of the exe, it is only needed with `.local/oracle`)
- Developer keys (`engine/debug/debug_keys.h`): F1 overlay with key help, P pause, period one frame, Tab fast forward, + and - speed 1x to 16x, F2/F3/F4/F6 BG1/BG2/BG3/characters off, 1 to 9 slot, F5 save, F9 load, F8 restart the scene, Ctrl+F11 performance display (small, detailed, off; `evermore.ini` `[display] performance_display`, `performance_corner`), Esc or F10 (changeable: `[keys] menu_key` in `evermore.ini`, `-menukey`, launcher page Controls) the internal menu. Its Saves tab has the nine slots with scene, map, frame, play time, save time and preview picture (up/down to choose, Enter to load, F5 or S to save, Del to delete)
- Slots are also files with a preview picture (format in `engine/game/devstate.h`). Where they are depends on where the program runs: inside a work tree of the repo (a folder above the exe with `.local` and `.git`) they are under `.local/devstates`, otherwise under `%LOCALAPPDATA%\re-evermore\devstates` (macOS `~/Library/Application Support/re-evermore/devstates`)
- A file is loaded by replaying the inputs, spread over several frames with a progress display, Esc cancels. F9 and `-load` check the scene, map and frame before accepting the replay. Version 1 lacks this information and cannot be verified. Even a matching replay can differ in position or health if you changed the starting save or engine.
- Exit codes: 0 ok, 1 error, 2 ROM unknown or not supported, 3 ROM missing
- The log is `evermore.log` beside the program.

## Setup

Silent setup: `re-evermore-setup.exe /S /game <file> [/desktop] [/force]` (`/rom` works too), `/S /uninstall`; exit codes 0 ok, 1 error, 2 ROM unknown or not supported, 3 ROM missing. The log is `%TEMP%\re-evermore-setup.log`. All switches: [installer.md](installer.md).
