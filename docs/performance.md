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
