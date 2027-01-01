# For coding agents

re-evermore is an unofficial fan-made engine for Secret of Evermore (Squaresoft, SNES, 1995), written from scratch in C++. The player names their own ROM; no emulator and no code from the ROM run. The goal is that the engine converts the ROM once, on first start, into its own data (maps, graphics, sprites, text, scripts, sound) and then works with that data only; today it still reads the ROM at every start. People read [CONTRIBUTING.md](CONTRIBUTING.md); this file is the short version for you, plus what you would otherwise search for.

## Hard limits

- Never add ROMs, game data, saves, memory dumps, original programs, Ghidra projects or archives (`*.gpr`, `*.rep`, `*.gar`) or decompiler output, also not renamed or translated line by line. Your user may analyze their own ROM and you may read the result to understand the behaviour. Then write down in words what it does, and write new code from that, in the structure of this engine. Name the address as the source, for example `$8FDBDE`.
- Never download the game or ask for a download. Without the ROM, work with the tests that need none.
- Do not invent how the original behaves. Look in `docs/`, measure, or ask your user. Mark a guess as a guess, in the code comment and in the pull request.
- Do not claim a test, a map or a screenshot you did not run. Say what is untested.
- Do not open issues or pull requests without your user having read them.

## Build and test

| System | Command |
|---|---|
| Windows | `uv run --no-project python -I tools/build.py [--filter <part of a test name>]`, the only way to build (no CMake by hand); `tools/xp_check.py` checks the setup for imports Windows XP lacks |
| macOS (arm64, native, SDL2 over `anvil::sdl`, no Wine) | `sh tools/build-mac.sh [-t [filter]]`, game data outside the repo, details in [docs/macos.md](docs/macos.md) |
| Linux (native, SDL2, the same parts as macOS) | `sh tools/build-linux.sh [-t [filter]]`, details in [docs/linux.md](docs/linux.md) |
| Before a pull request | Windows `uv run --no-project python -I tools/check.py`, macOS and Linux `tools/check.sh`; everywhere `uv run --no-project python -I tools/check_files.py` |

Tests that need the ROM skip themselves without it, so report the number of skipped cases. `uv run --no-project python -I tools/affected.py` lists the cases your change can break, each with its reason, `--run` builds and runs them (`--explain <case>`, `--full`; how it chooses: the head of [tools/affected.py](tools/affected.py)). A new file reader gets a case in `tests/test_broken_files.cpp`; the CI job `sanitizers` runs it under clang's address, leak and undefined behaviour checks on Linux ([docs/building.md](docs/building.md)). Git hooks live in `.githooks/`; switch them on in every clone with the absolute path of the main work tree: `git config core.hooksPath "<main tree>/.githooks"`.

Platform code belongs only in `*_sdl`, `*_posix`, `*_coretext`, `*_freetype` and `platform/os.h`. The Windows path stays as it is and has to be built on Windows after a change to shared code.

See a change without opening a window (needs the ROM):

```
evermore.exe -rom <file> -room 16 -shot map.bmp                                # a whole map
evermore.exe -rom <file> -keys @<key list> -shot frame.bmp -shot-at 3450       # the running game at frame 3450
evermore.exe -rom <file> -autopilot tests\playthrough -godmode on              # plays the built part, exit code 0 or 1
```

Look at the picture before you say it is right. More switches: [docs/building.md](docs/building.md).

## Where things are

| Folder | |
|---|---|
| `engine/` | the library; modules and layers in [docs/architecture.md](docs/architecture.md) |
| `app/`, `launcher/`, `setup/` | command line, launcher, installer |
| `tests/` | `test_<module>.cpp`; `tests/playthrough/` the autopilot routes |

How the game is built up and what is proven about it: [docs/slice.md](docs/slice.md), [docs/plan.md](docs/plan.md), [docs/loesungsweg.md](docs/loesungsweg.md) (German except plan.md). What works and what is missing: [docs/progress.md](docs/progress.md).

### Basis

- Base branch `master`, a straight history without merge commits. The one exception is a contributor's pull request: its commits keep their SHAs, and if `master` moved on, `master` is merged into the pull request's branch.
- Formats, compression, maps, sprites, text, script VM, RAM map, labels and ROM extraction: [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) (Python, `python -m soe`).
- The primary target is the Europe/PAL ROM, SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`.
- Platform: Windows XP SP3 and later, Win32 with toolset `v141_xp`, C++17. Details: [docs/plan.md](docs/plan.md).
- Shared code comes from [anvil](https://github.com/maluramichael/anvil), fetched by CMake on a fixed tag in `CMakeLists.txt`: never on `master`, never changed here. A local checkout: `-DFETCHCONTENT_SOURCE_DIR_ANVIL=<path>`.

## Code quality

Write simple, direct code that reads from top to bottom, and leave every place you work in a little cleaner than you found it. Read these two before larger work, they hold for all our game engines: [50 C++ mistakes and how to avoid them](https://github.com/maluramichael/anvil/blob/master/docs/cpp-rules.md) and [clean code](https://github.com/maluramichael/anvil/blob/master/docs/clean-code.md) (structure, managers, ECS, call chains, comments). What this file says about this project goes first.

- Search before you write: use or extend the helper that exists. The same logic or value in two places becomes one, when both change for the same reason.
- Do not let huge files and functions grow. Put new code into a file of its own and move out the part you work on, by topic.
- Every resource has one owner that frees it. No `new`, `delete` or `malloc`, a raw pointer never owns, every member has a value where it is declared.
- Game files, saves and network data are untrusted: check sizes, counts, offsets and nesting before you allocate, index or loop. Broken data throws an exception that names the file, it never crashes.
- No chains like `a->b()->c()->d()`: pass in what is needed. Name a class after what it does, not `Manager`, `Helper` or `Util`.
- A variable earns its line when it names something new, is used more than once or is expensive. No leftovers in the diff.
- A comment says only what the code cannot: a trap, a reason, the source of a fact, an oddity of the original. Never what the next line does. Comments get old, so read the code itself, and change or delete the comment together with the code.
- A clean-up changes no behaviour and gets its own commit. Anything larger or elsewhere: tell your user and suggest a pull request of its own.
- Changed a lot? Run the tests of the modules you changed and of those that use them, and compare with the state before. A test that passed before and fails now is yours to fix, not to adapt or skip. Try `uv run --no-project python -I tools/sauber.py` too, it lists long files, duplicates and wrong layers. It is a hint: old findings elsewhere can stay.
- Everything others see is in English: code, names, comments, commits, branches, issues, pull requests, reviews, messages to other developers and their agents. What you talk about with your own user is up to you.

## Conventions the compiler does not tell you

- All rules: [docs/conventions.md](docs/conventions.md). The original behaviour is the default or stays selectable, an improvement is an option.
- A new setting gets its control in `launcher/evermore_launcher.cpp` in the same commit. A switch for developers or test runs gets none, but a place in `kCommandLineOnly` of `tests/test_launcher.cpp` (which fails otherwise).
- Tests run unseen and silent. A test never opens a visible window.
- Only interactive play polls the controller. Keep background runs, `-keys` and the autopilot independent of connected devices. Test the mapping and input log with the `game_key` filter.
- Code comments, commit messages and new documentation in English. `docs/progress.*` and the status and gallery blocks in the README are generated, do not edit them.
- One topic per pull request. Clean-up of the code you touch belongs to it as its own commit, other clean-up does not ([Code quality](#code-quality)). Fill in the template, with screenshots when something can be seen.
