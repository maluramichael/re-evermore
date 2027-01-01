# Code rules

Set on 2026-12-06: the code is to be as clean as possible and follow the usual rules. These rules hold for every commit, for agents too. Where a tool checks a rule, it says so.

## Structure

- Dependencies go from top to bottom only ([architecture.md](architecture.md), "Layers"). No cycles, and `core`, `codec` and `world` never reach back to windows, graphics or scenes.
- Game logic, script VM, characters and menus hold state with meaning (map, camera, character at x/y with animation frame, window, cursor). Only the SNES output turns that into `PpuState` (VRAM, OAM, CGRAM, registers). Game logic never touches VRAM, OAM or registers ([plan.md](plan.md), "Path to an engine of its own").
- What only serves byte equality with the original (register leftovers, ring buffer remains, the order of writes) belongs to the SNES output and is commented as such there.
- The graphics layer can be exchanged: the scenes know only `Window::present`.
- Data at run time: no ROM code runs. VMs and scenes read bytecode (event scripts, animation scripts) and large tables (metasprites, songs) through a data view (today the checked ROM image in memory, later an own data file, M1b). This view is the only place that knows where the bytes come from. Small data (palettes, window patterns, fonts) is fetched into structures of our own by the extraction beforehand.
- One task per file and per function. Guide values: a function up to 60 lines, a file up to 800 lines. Whoever goes beyond them gives a reason or splits.
- No duplicate code: shared helpers (reading bytes, converting ROM addresses, BGR555) live once in `core` or `codec`.

## C++

- C++17 (builds with v143 and with v141, the compiler of v141_xp), `/W4 /WX`, `/permissive-` in the check builds (the SDK 7.1A of the XP build does not allow it), no warning switched off except in `third_party`.
- RAII for every resource (handles, COM through `re::ComPtr` of anvil (`re/com_ptr.h`), because the SDK 7.1A has no `wrl/client.h`), no raw `new`/`delete`, no `malloc`.
- Views as `evermore::span` (`core/span.h`) and `std::string_view`, texts with `evermore::format` (`core/format.h`, floating point only with `{:.Nf}`), ownership as a value, `std::vector` or `std::unique_ptr`.
- `const` wherever it works, `enum class` instead of loose numbers, `constexpr` for tables and constants.
- No mutable global variables. Macros only for test registration, resource IDs (.rc) and build switches.
- Errors: loading errors of the ROM and broken data throw at the extraction boundary (`std::runtime_error` with the address in the text). The game tick never throws.
- Names: types `PascalCase`, functions and variables `snake_case`, members with a trailing `_`, constants `kName`.
- ROM addresses as named constants with the SNES address in the name or a comment (`$92:8000`), no bare numbers in the code.

## Form

- Formatting: `.clang-format`. On Windows check with `uv run --no-project python -I tools/check.py --only format` and format with `--fix` (all files), always with the clang-format of Visual Studio 2022, never one from the PATH. On macOS and Linux `sh tools/check.sh` does the same with a fixed version through `uvx`. Format new and changed files before the commit.
- Check system: `uv run --no-project python -I tools/check.py` (format, clang-tidy over the files changed against `origin/master`, tests with AddressSanitizer without game data). On Windows it also builds the release for Windows XP (step `xp`). `--full` leaves that out, checks for leaks and runs the tests with game data, and CI runs that. The pre-push hook on Windows runs less: format, lint and the release build (`--only format,tidy,xp`), `tools/sauber.py --gate`, the autopilot tests (`tools/build.py --filter autopilot`) and the cases with game data that the pushed commits can break (`tools/affected.py --pre-push`). On macOS and Linux it runs `tools/check.sh` (format, lint, AddressSanitizer build and tests), `tools/sauber.py --gate` and `tools/affected.py --pre-push`. Shared code comes from anvil (FetchContent, fixed tag in `CMakeLists.txt`) and is never changed here.
- New comments, commit messages and new documentation in English (existing German texts are translated only when they are rewritten), no em dashes (U+2014). They say why something is so and where it comes from (address, dump, source), not what the next line does.
- `tools/check_names.py` checks for type names that appear twice between modules (runs in `build.py`).

## Tests

- Every piece of non-trivial logic has a test. Equality with the original is checked against oracle dumps. Without game data the case counts as skipped (`skip()`), never as passed.
- Tests run unseen in background mode and without sound.

## Review

- Every agent branch is checked against these rules and for bugs before the merge (review agent on the diff). Findings are fixed before the merge or recorded as a ticket.
