# Building

How to build re-evermore, an unofficial fan-made engine for Secret of Evermore, from source.

## Requirements

Windows 10 or later, Visual Studio 2022 with the C++ desktop workload plus the components "C++ Windows XP Support for VS 2017 (v141) tools" (toolset `v141_xp`, with the Windows SDK 7.1A), CMake 3.20 or later, git, [uv](https://docs.astral.sh/uv/). The game builds as 32-bit (`-A Win32 -T v141_xp`); `tools/build.py` configures that, do not run CMake by hand.

```
uv run --no-project python -I tools/build.py          # build into .local/bin and run the tests
uv run --no-project python -I tools/build_setup.py    # same as the CI: build with a version, test without a ROM
```

macOS builds natively with `sh tools/build-mac.sh [-t [filter]]`: [macos.md](macos.md). Linux does the same with `sh tools/build-linux.sh [-t [filter]]`: [linux.md](linux.md).

`tools/build.py` runs the test cases in four processes at once, one process per case (`tools/test_parallel.py`): new cases first, then the quick ones, so a broken rule shows within seconds, then the slow ones longest first; `--jobs 1` runs them all in one process in their order, `--filter <part of a name>` only the matching ones.

Tests that need the ROM look for `.local/roms/Secret of Evermore (Europe).sfc` and are skipped when it is missing. Report the number of skipped cases: "passed" with many skipped cases says little about the game.

## Checks

```
uv run --no-project python -I tools/check.py --only format,tidy,xp   # what the pre-push hook runs of it on Windows
uv run --no-project python -I tools/check.py --full               # the whole check, as the CI does
uv run --no-project python -I tools/check_files.py        # no game files in the repository
uv run --no-project python -I tools/test_tools.py         # the tests of the tools themselves; CI runs these and tools/test_{progress,shots,xp_check}.py
```

On macOS and Linux `tools/check.sh` takes the place of `check.py`.

MSVC has no check for undefined behaviour. The job `sanitizers` in `.github/workflows/platforms.yml` builds with clang on Linux and runs the tests without game data under the address, leak and undefined behaviour sanitizers (`tests/lsan.supp` lists the leaks of system libraries). `tests/test_broken_files.cpp` damages every kind of file the engine reads, with a fixed seed; `EVERMORE_TEST_BROKEN_ROUNDS` sets how often, for long runs. A new file reader gets a case there.

Git hooks live in `.githooks/`. Switch them on in every clone, with the absolute path of the main work tree, so that other work trees have them too: `git config core.hooksPath "<main tree>/.githooks"`.

## Shared code

The launcher, the log and the test framework come from [anvil](https://github.com/maluramichael/anvil), fetched by CMake on a fixed tag. Changes to it are made there; to try a local checkout, configure with `-DFETCHCONTENT_SOURCE_DIR_ANVIL=<path>`. To raise the tag, run `uv run tools/anvil_bump.py --to <tag>` (or `latest`): it keeps the new tag only when the check of this system passes.

## Picture zoom

Choose **Zoom** in the Picture tab of the launcher or in the F10 menu. Use `-zoom auto|1x|2x|3x|4x` on the command
line. With widescreen off, selecting a fixed zoom sets the window to 256 × 224 pixels times that factor. You can
resize it afterwards. An explicit Window size in the launcher takes precedence at startup. Changing to a fixed
zoom with widescreen off returns Window size to Automatic. In fullscreen the picture is centred, with borders
where needed.

## Developer switches

These switches have no control in the launcher. Start `evermore.exe` with them, or hand them through the launcher, which stores nothing of it: `re-evermore-launcher.exe -set -room=16 -play` (`-set -<switch>` for one without a value). With `-autopilot` and the `-showcase` switches it leaves the remembered save file out.

Everything before the window opens runs headless: no waiting, no drawing, no sound.

```
evermore.exe -rom <file> -room 16                                        # start in map 16
evermore.exe -rom <file> -keys @docs\images\keys-boy.txt -goto 18500    # play to frame 18500, then continue in the window
evermore.exe -rom <file> -keys @<file> -shots 3450,8100,18500 -shot s.bmp  # one run, saves s-3450.bmp, s-8100.bmp, s-18500.bmp
evermore.exe -rom <file> -load 2                                          # start from developer save slot 2 (F5 saved it)
evermore.exe -rom <file> -load <path to slot file> -speed 8              # start from a slot file, 8 times the speed
evermore.exe -rom <file> -start 72-erste-spielbare-karte                  # start at a checkpoint of the oracle recordings
evermore.exe -background -quit 2                                          # unattended run: never takes focus
evermore.exe -rom <file> -cheats on                                       # F10 menu with the tabs Cheats and Developer
```

In background mode the F10 menu stays shut; a test opens it with the environment variable `EVERMORE_MENU_TEST` set.

In F10, **Game → Cheats** controls the Cheats and Developer tabs for this session. **Cheats → 999 damage** makes
successful hits by the boy and dog deal 999 damage, including projectiles and alchemy.
**Cheats → Widescreen spell targeting** lets alchemy target active enemies visible in the wider view.
Both switches start off and reset when Cheats is turned off. Teleporter equipment becomes part of the current
inventory. Load an older save to get the previous equipment back. Teleporting does not save the game.

- `-keys` takes `<frame>:<key>[:<frames>]` entries: the key goes down at the start of that frame and stays down for the given number of frames (default 1). With `@<file>` the engine reads the list from a file, where line breaks separate entries like commas do.
- `-goto <frame>` ends in the same state as playing there with the same keys. A film that contains the target is not skipped.
- `-shots` writes the same pictures as one `-shot-at` run per frame. Both never skip a film, whatever `-skipintro` says.
- A target before the starting point (after `-load`, `-goto` or `-start`) is an error.
- `-load` takes a slot (1 to 9) or a slot file and replays its inputs. Without `-room` and `-start` it uses the start the slot was saved from.
- `-speed 1|2|4|8|16` sets the initial fast forward step (the keys + and - change it).

To try a fresh build at a given spot: `uv run --no-project python -I tools/try.py [name]` (spots in `tools/try.txt`, for example `kampf` or `dschungel`). With `--background` the game runs hidden; a click on its taskbar button brings the window onto the main screen, the close button sends it back.

## Autopilot

The autopilot plays the part of the game that exists so far in one run, from power-on through the village (dog's name, item shop, inn), the quicksand and the bug mazes to the victory over Thraxx, using controller buttons only: no save states, no jumps, no changed game state. It fails when it does not arrive in time, when an event script stops or when the engine reports a path it has not implemented yet. A god mode (`-godmode on`, nobody dies) is allowed for this RPG and is switched on in the test. The run needs it only in the fight against Thraxx. Details in [durchspielen.md](durchspielen.md) (German).

```
evermore.exe -rom <file> -autopilot tests\playthrough -godmode on   # headless, silent, exit code 0 or 1
evermore.exe -rom <file> -showcase -showcase-speed 4       # watch the same run in a window that never takes focus; + and - change the speed, Esc ends it
evermore.exe -rom <file> -godmode on -showcase-record run.mp4   # the same run as a 1920x1080 video with sound, no window (needs ffmpeg in PATH)
```

## Gallery

`docs/images/shots.txt` lists the pictures of the README. Take them again with `uv run --no-project --with pillow python -I tools/shots.py` (needs your ROM and a build).

## Layout

| Folder | What is in it |
|---|---|
| `engine/` | the engine library, modules in [architecture.md](architecture.md) |
| `app/` | `evermore.exe`: command line, window, session |
| `launcher/` | what re-evermore adds to the launcher of anvil, and the launcher pictures |
| `setup/` | `re-evermore-setup.exe` |
| `tests/` | `evermore_test.exe`; `tests/playthrough/` the autopilot routes |
| `tools/` | build, checks, release, progress, gallery |
| `docs/` | notes on the game and the engine |
| `progress/` | feature list for the status chart |
