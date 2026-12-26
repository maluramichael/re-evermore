# For coding agents

re-evermore is a new engine in C++ for Secret of Evermore (Squaresoft, SNES, 1995). The player names their own ROM; no emulator and no code from the ROM run. The goal is that the engine converts the ROM once, on first start, into its own data (maps, graphics, sprites, text, scripts, sound) and then works with that data only; today it still reads the ROM at every start. People read [CONTRIBUTING.md](CONTRIBUTING.md); this file is the short version for you, plus what you would otherwise search for.

## Hard limits

- Never add ROMs, game data, saves, memory dumps, original programs, Ghidra projects or archives (`*.gpr`, `*.rep`, `*.gar`) or decompiler output, also not renamed or translated line by line. Your user may analyze their own ROM and you may read the result to understand the behaviour. Then write down in words what it does, and write new code from that, in the structure of this engine. Name the address as the source, for example `$8FDBDE`.
- Never download the game or ask for a download. Without the ROM, work with the tests that need none.
- Do not invent how the original behaves. Look in `docs/`, measure, or ask your user. Mark a guess as a guess, in the code comment and in the pull request.
- Do not claim a test, a map or a screenshot you did not run. Say what is untested.
- Do not open issues or pull requests without your user having read them.

## Basis

- Base branch `master`, a straight history without merge commits.
- Formats, compression, maps, sprites, text, script VM, RAM map, labels and ROM extraction: [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) (Python, `python -m soe`).
- The primary target is the Europe/PAL ROM, SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`.
- Platform: Windows XP SP3 and later, Win32 with toolset `v141_xp`, C++17. Details: [docs/plan.md](docs/plan.md) (German).
- Shared code comes from [anvil](https://github.com/maluramichael/anvil), fetched by CMake on a fixed tag in `CMakeLists.txt`: never on `master`, never changed here. A local checkout: `-DFETCHCONTENT_SOURCE_DIR_ANVIL=<path>`.

## Build and test

| System | Command |
|---|---|
| Windows | `pwsh -File tools/build.ps1 [-Filter <part of a test name>]`, the only way to build (no CMake by hand); `tools/xp_check.py` checks the setup for imports Windows XP lacks |
| macOS (arm64, native, SDL2 over `anvil::sdl`, no Wine) | `sh tools/build-mac.sh [-t [filter]]`, game data outside the repo, details in [docs/macos.md](docs/macos.md) |
| Before a pull request | Windows `pwsh -File tools/check.ps1`, macOS and Linux `tools/check.sh`; everywhere `uv run --no-project python -I tools/check_files.py` |

Tests that need the ROM skip themselves without it, so report the number of skipped cases. Git hooks live in `.githooks/`; switch them on in every clone with the absolute path of the main work tree: `git config core.hooksPath "<main tree>/.githooks"`.

Platform code belongs only in `*_sdl`, `*_posix`, `*_coretext`, `*_imageio`, `*_freetype`, `*_libpng` (Linux) and `platform/os.h`. The Windows path stays as it is and has to be built on Windows after a change to shared code.

See a change without opening a window (needs the ROM):

```
evermore.exe -rom <file> -room 16 -shot map.bmp                                # a whole map
evermore.exe -rom <file> -keys @<key list> -shot frame.bmp -shot-at 3450       # the running game at frame 3450
evermore.exe -rom <file> -autopilot tests\playthrough                          # plays the built part, exit code 0 or 1
```

Look at the picture before you say it is right. More switches: [docs/building.md](docs/building.md).

## Where things are

| Folder | |
|---|---|
| `engine/` | the library; modules and layers in [docs/architecture.md](docs/architecture.md) |
| `app/`, `launcher/`, `setup/` | command line, launcher, installer |
| `tests/` | `test_<module>.cpp`; `tests/playthrough/` the autopilot routes |

How the game is built up and what is proven about it: [docs/slice.md](docs/slice.md), [docs/plan.md](docs/plan.md), [docs/loesungsweg.md](docs/loesungsweg.md) (German). What works and what is missing: [docs/progress.md](docs/progress.md).

## Conventions the compiler does not tell you

- All rules: [docs/conventions.md](docs/conventions.md). The original behaviour is the default or stays selectable, an improvement is an option.
- A new switch or setting gets its control in `launcher/evermore_launcher.cpp` in the same commit (`tests/test_launcher.cpp` fails otherwise).
- Tests run unseen and silent. A test never opens a visible window.
- Code comments, commit messages and new documentation in English. `docs/progress.*` and the status and gallery blocks in the README are generated, do not edit them.
- One topic per pull request, no unrelated clean-up. Fill in the template, with screenshots when something can be seen.
