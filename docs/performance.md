# Performance

## Scaling and borders on the processor at 3840x2160

The time of one `compose` call (`engine/platform/display.cpp`): a new 3840x2160 window picture with the game picture scaled into it and blurred borders around it. The limit is 8 ms.

Release build (`-O3`), 300 calls per variant, two runs: the mean is the higher of the two, the worst is the slowest single call of all 600. Integer scaling without crop, the game's defaults: the normal picture becomes 2304x2016, the widescreen one 3834x2016. The overlay is a centred panel of half the width and height (alpha 192, the rest clear), so it stands for an open menu, not for a full screen one. Upload to the graphics card and the performance display are not included.

| System | Processor | Compiler | Date | Picture | Overlay | Mean ms | Worst ms | Within 8 ms |
|---|---|---|---|---|---|---|---|---|
| macOS 26.6, arm64 | Apple M5 Max | Apple clang 21.0.0 | 2026-12-30 | 256x224 | no | 4.54 | 6.87 | yes |
| macOS 26.6, arm64 | Apple M5 Max | Apple clang 21.0.0 | 2026-12-30 | 256x224 | yes | 7.67 | 22.47 | mean yes, worst no |
| macOS 26.6, arm64 | Apple M5 Max | Apple clang 21.0.0 | 2026-12-30 | 426x224 (widescreen) | no | 3.00 | 4.09 | yes |
| macOS 26.6, arm64 | Apple M5 Max | Apple clang 21.0.0 | 2026-12-30 | 426x224 (widescreen) | yes | 6.32 | 7.52 | yes |

The machine was in use, with a load average of 7 to 9 on 18 cores. The worst call of the other run of the 256x224 picture with overlay was 9.57 ms. A slower processor will take longer than these numbers.

On Windows the same calls take far longer than 8 ms. Release build as shipped (32 bit, toolset `v141_xp`), 300 calls per variant, four runs: the mean is the highest of the four, the worst is the slowest single call of all 1200. The measuring program was written again from the description above, so the content of the game picture may differ from the macOS one.

| System | Processor | Compiler | Date | Picture | Overlay | Mean ms | Worst ms | Within 8 ms |
|---|---|---|---|---|---|---|---|---|
| Windows 11 (26100), x86 build | AMD Ryzen 5 5600X | MSVC 19.16.27054 (`v141_xp`) | 2026-12-30 | 256x224 | no | 107.31 | 153.51 | no |
| Windows 11 (26100), x86 build | AMD Ryzen 5 5600X | MSVC 19.16.27054 (`v141_xp`) | 2026-12-30 | 256x224 | yes | 143.30 | 195.89 | no |
| Windows 11 (26100), x86 build | AMD Ryzen 5 5600X | MSVC 19.16.27054 (`v141_xp`) | 2026-12-30 | 426x224 (widescreen) | no | 29.86 | 46.97 | no |
| Windows 11 (26100), x86 build | AMD Ryzen 5 5600X | MSVC 19.16.27054 (`v141_xp`) | 2026-12-30 | 426x224 (widescreen) | yes | 54.50 | 83.58 | no |

The machine was in use, with a processor load of 50 to 100 percent. Runs at different loads gave similar means, so the load does not explain the gap.

## Decision

2026-12-31, from the two tables above:

- **macOS: scaling stays on the processor.** Every mean is within 8 ms. The single calls above it came with the menu open on a machine in use.
- **Windows: the graphics card scales.** Every mean is above 8 ms, from 30 to 143 ms. The game picture and the overlay go to the Direct3D 9 presenter of anvil as two textures. `compose` stays as the reference of the tests and as the path without Direct3D 9 (GDI). This is not built yet: until then Windows still uses `compose` for every picture.
- **Linux: not measured, so nothing changes.** It shares the path of macOS.
