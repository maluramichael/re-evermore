# re-evermore

<!-- links:start -->
[![Support me on Ko-fi](https://malura.de/assets/badge/kofi.svg)](https://malura.de/go/kofi?ref=re-evermore)
[![Check out my page](https://malura.de/assets/badge/malura.svg)](https://malura.de/go/site?ref=re-evermore)
<!-- links:end -->

A new engine for Secret of Evermore (Squaresoft, SNES, 1995), written in C++ for Windows. It needs your own ROM of the game: on first start it converts the ROM once into its own data and then runs on that data alone. No emulator and no code from the ROM run at runtime. This repository contains no game data.

<!-- gallery:start -->
| | |
|---|---|
| ![Glass hall of the castle (map 16)](docs/images/glass-hall.jpg)<br>Glass hall of the castle (map 16) | ![Thraxx's arena (map 24)](docs/images/thraxx.jpg)<br>Thraxx's arena (map 24) |
| ![Jungle with the alchemist's hut (map 1)](docs/images/alchemist-hut.jpg)<br>Jungle with the alchemist's hut (map 1) | ![Lava paths (map 60)](docs/images/lava-paths.jpg)<br>Lava paths (map 60) |
<!-- gallery:end -->

## Status

<!-- status:start -->
**Features: 10 of 70 (14 %).** Foundation 6/7, Extraction 3/9, Graphics 1/11, Characters 0/7, World 0/6, Scripts 0/5, Combat 0/8, Menus 0/7, Sound 0/4, Game 0/6. As of 2026-12-05 20:58, details in [docs/progress.md](docs/progress.md).

![Progress](docs/progress.svg)
<!-- status:end -->

The engine recognizes all six retail releases of the game and accepts the English Europe release (SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`). It decodes all 127 maps from the ROM (graphics list, tile graphics, palettes, the compressed cell grid and the stamp dictionary) and draws a map from that data; the gallery above shows maps drawn this way. Characters, scripts, combat, menus and sound follow. The plan is in [docs/plan.md](docs/plan.md) (German).

## Trying it

There is no release yet. Once there is one, download `re-evermore-setup.exe` from the latest release, run it and choose your ROM file; the Start menu and desktop shortcuts open the launcher. It installs for your user only, without admin rights. The setup is not signed, so Windows SmartScreen warns on first start.

## Building

Windows 10 or later, Visual Studio 2022 with the C++ desktop workload, CMake 3.20 or later, PowerShell 7.

```
pwsh -File tools/build.ps1            # build into .local/bin and run the tests
pwsh -File tools/build-setup.ps1      # same as the CI: build with a version, test without a ROM
```

Tests that need the ROM look for `.local/roms/Secret of Evermore (Europe).sfc` and are skipped when it is missing.

## Running

```
re-evermore-launcher.exe              # choose the ROM and a map, then Play
evermore.exe -rom "Secret of Evermore (Europe).sfc" -room 16
evermore.exe -rom <file> -room 24 -shot thraxx.bmp   # save the whole map as an image and exit
evermore.exe -rom <file> -check       # check the ROM and exit
evermore.exe -background -quit 2      # unattended run: never takes focus
```

## Layout

```
engine/   engine library (core, rom, codec, world, gfx, platform)
app/      evermore.exe
launcher/ re-evermore-launcher.exe
setup/    re-evermore-setup.exe
tests/    evermore_test.exe
tools/    build, release and progress scripts
docs/     plan and research notes (German)
progress/ feature list for the status chart
```

## Credits and sources

The formats come from [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) and the community research listed there. The room format follows the documentation in [everscript-vscode](https://github.com/r-bin/everscript-vscode) by r.bin (MIT), checked against the Europe release. Other sources and their licenses are in [THIRD_PARTY.md](THIRD_PARTY.md) and [docs/exploration.md](docs/exploration.md).

Secret of Evermore is © 1995 Square Co., Ltd. This project is not affiliated with or endorsed by Square Enix.

## License

[MIT](LICENSE)
