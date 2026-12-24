# Third-party sources

The shared engine code (logging, test framework, leak check, menu frame, launcher) comes from [anvil](https://github.com/maluramichael/anvil) (Apache-2.0, same author), fetched by CMake on a fixed tag (`FetchContent_Declare(anvil ...)` in `CMakeLists.txt`). With the launcher come the [Archivo](https://github.com/Omnibus-Type/Archivo) fonts (SIL Open Font License 1.1, installed as `LICENSE-font.txt`) and [stb_truetype](https://github.com/nothings/stb) (public domain). From its `third_party/backports` come, only in a C++14 build, [optional-lite](https://github.com/martinmoene/optional-lite) and [string-view-lite](https://github.com/martinmoene/string-view-lite) (Boost Software License 1.0) and [ghc::filesystem](https://github.com/gulrak/filesystem) (MIT, Copyright (c) 2018 Steffen Schümann).

Code taken from other projects lives under `third_party/`, each folder with its license file.

| Folder | Origin | License | In | Changes |
|---|---|---|---|---|
| `third_party/snes_dsp` | S-DSP written after [ares](https://github.com/ares-emulator/ares) `ares/sfc/dsp` (commit 99a40a4) by the ares team and Near; Gaussian table from [LakeSnes](https://github.com/angelo-wf/LakeSnes) `snes/dsp.c` by angelo_wf | ISC (ares), MIT (LakeSnes table) | `evermore.exe` and tests | rewritten without nall as a step machine (one step per SPC700 cycle), explicit integer widths, state laid out like Mesen2's debugger state so emulator dumps can be imported |
| `third_party/lakesnes` | [LakeSnes](https://github.com/angelo-wf/LakeSnes) `snes/spc.c`, `snes/spc.h` (commit 9db90b8) by angelo_wf | MIT | test program only (`evermore_test.exe`, reference SPC700 that runs the game's sound driver from Mesen2 dumps); never linked into `evermore.exe` | save-state handler removed |

Notes on `third_party/snes_dsp`: ISC is a permissive license equivalent to MIT/BSD. The ares DSP follows the cycle schedule from anomie's S-DSP document, the same schedule as blargg's SPC_DSP (LGPL); the ares sources carry no LGPL notice, and nothing was taken from SPC_DSP or from Mesen2 (GPL-3.0, read for reference only).

These projects are used as sources of knowledge, no code copied:

| Project | License | Used for |
|---|---|---|
| [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) | Apache-2.0 | ROM formats, codecs, script and animation VM, RAM map, sound driver notes (same author) |
| [everscript-vscode](https://github.com/r-bin/everscript-vscode) by r.bin (branch `develop`) | MIT | room format (docs/map-format/room-reference.md), tile and palette tables; knowledge only, no code copied (US release, checked against Europe) |
| [everscript](https://github.com/r-bin/everscript) by r.bin | MIT | event script opcode semantics |
| re-playbook templates (not public) | own | build, release, progress and icon scripts |

Read only, nothing taken (licenses that do not allow it, or no license): Mesen2 (GPL-3.0, timing of its SPC700 bus, timers and port latching read to make the test reference behave the same), snesrecomp-based ports (PolyForm Noncommercial), evermizer, SoETilesViewer, SoEScriptDumper and soerominfo (GPL-3.0), and the unlicensed projects listed in [docs/archiv/exploration.md](docs/archiv/exploration.md).
