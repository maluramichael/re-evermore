# re-evermore

<!-- links:start -->
[![Support me on Ko-fi](https://malura.de/assets/badge/kofi.svg)](https://malura.de/go/kofi?ref=re-evermore)
[![Check out my page](https://malura.de/assets/badge/malura.svg)](https://malura.de/go/site?ref=re-evermore)
[![Join the Discord](https://malura.de/assets/badge/discord.svg)](https://malura.de/go/discord?ref=re-evermore)
<!-- links:end -->
[![License: Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

A new engine for Secret of Evermore (Squaresoft, SNES, 1995), written in C++ for Windows. It needs your own ROM of the game: on first start it converts the ROM once into its own data and then runs on that data alone. No emulator and no code from the ROM run at runtime. This repository contains no game data.

## Status

<!-- status:start -->
**Features: 29 of 71 (41 %).** Foundation 6/7, Extraction 6/9, Graphics 5/11, Characters 2/7, World 1/6, Scripts 2/5, Combat 0/8, Menus 4/8, Sound 3/4, Game 0/6. As of 2026-12-10 17:19, details in [docs/progress.md](docs/progress.md).

![Progress](docs/progress.svg)
<!-- status:end -->

<!-- gallery:start -->
| | |
|---|---|
| ![Title screen](docs/images/title.jpg)<br>Title screen | ![Title sequence with the lightning](docs/images/title-bolts.gif)<br>Title sequence with the lightning |
| ![Name entry](docs/images/name.jpg)<br>Name entry | ![Podunk, 1965: the intro runs on the game's own scripts](docs/images/podunk.jpg)<br>Podunk, 1965: the intro runs on the game's own scripts |
| ![Boy and dog in front of the Bijou, 1965](docs/images/bijou.jpg)<br>Boy and dog in front of the Bijou, 1965 | ![The experiment, with the game's own text engine](docs/images/professor.jpg)<br>The experiment, with the game's own text engine |
| ![Thirty years later](docs/images/cinema.jpg)<br>Thirty years later | ![Following the dog into the villa garden](docs/images/garden.jpg)<br>Following the dog into the villa garden |
| ![Inside the villa](docs/images/mummy.jpg)<br>Inside the villa | ![The lab: the teleporter powers up](docs/images/lab.gif)<br>The lab: the teleporter powers up |
| ![Arrival in Omnitopia](docs/images/omnitopia.jpg)<br>Arrival in Omnitopia | ![The first playable map, handed over from the intro](docs/images/first-map.jpg)<br>The first playable map, handed over from the intro |
| ![The first fight: the guard robots attack](docs/images/robots.jpg)<br>The first fight: the guard robots attack | ![The ring menu](docs/images/ring.jpg)<br>The ring menu |
| ![The escape pod flies out of the fortress](docs/images/flight.jpg)<br>The escape pod flies out of the fortress | ![The jungle after the crash, with the dog](docs/images/jungle.jpg)<br>The jungle after the crash, with the dog |
| ![Glass hall of the castle, whole map drawn from the ROM data (map 16)](docs/images/glass-hall.jpg)<br>Glass hall of the castle, whole map drawn from the ROM data (map 16) | ![Jungle with the alchemist's hut, whole map (map 1)](docs/images/alchemist-hut.jpg)<br>Jungle with the alchemist's hut, whole map (map 1) |
<!-- gallery:end -->

The engine recognizes all six retail releases of the game and accepts the English Europe release (SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`). It decodes all 127 maps from the ROM (graphics list, tile graphics, palettes, the compressed cell grid and the stamp dictionary) and draws a map from that data; the gallery above shows maps drawn this way. The intro from the logo to the first playable map runs frame for frame like the original, including the music driver. The first fight against the two guard robots plays to the victory scene, with damage numbers and rewards, and the ring menu with its status pages works. After the victory the escape runs on: the flight in the escape pod, the crash and the jungle with its creatures, where you walk around again. Boy and dog can die: a fallen dog lies down, and when the boy falls the game over follows the original (compared against recordings of deaths in the jungle and in the first fight). With L or R held the dog sniffs, and the way north-east leads out of the jungle to the next map, where you take control again. The raptor ambush there and saving in the village behind it match the original, and boy and dog level up; most of the village is not built yet. The plan is in [docs/plan.md](docs/plan.md) (German).

## Trying it

Playing needs Windows XP SP3 or later (32-bit and 64-bit Windows). Graphics use Direct3D 9 and fall back to GDI, sound uses DirectSound. The build is checked against the XP export lists in the CI; it has not been run on a real XP machine yet, so reports from XP and Windows 7 are welcome.

Download `re-evermore-setup.exe` from the [latest release](https://github.com/maluramichael/re-evermore/releases/latest), run it and choose your ROM file; the Start menu and desktop shortcuts open the launcher. It installs for your user only, without admin rights. The setup is not signed, so Windows SmartScreen warns on first start.

![The launcher: the box with a screenshot of the game, the settings pages and Play](docs/images/launcher.png)

Bugs, questions, ideas: come to the [Discord](https://malura.de/go/discord?ref=re-evermore).

## Building

Windows 10 or later, Visual Studio 2022 with the C++ desktop workload plus the components "C++ Windows XP Support for VS 2017 (v141) tools" (toolset `v141_xp`, with the Windows SDK 7.1A), CMake 3.20 or later, PowerShell 7. The game builds as 32-bit (`-A Win32 -T v141_xp`); `tools/build.ps1` configures that, do not run CMake by hand.

```
pwsh -File tools/build.ps1            # build into .local/bin and run the tests
pwsh -File tools/build-setup.ps1      # same as the CI: build with a version, test without a ROM
```

Tests that need the ROM look for `.local/roms/Secret of Evermore (Europe).sfc` and are skipped when it is missing.

## Running

```
re-evermore-launcher.exe              # choose the ROM, set options on the pages Game, Picture, Controls, Workshop, then Play
evermore.exe -rom "Secret of Evermore (Europe).sfc"            # start at the logo, skips the intro by default
evermore.exe -rom <file> -skipintro off                        # play logos, title sequence and prologue as the original
evermore.exe -rom <file> -room 16                              # open one map
evermore.exe -rom <file> -room 24 -shot map.bmp                # save the whole map as an image and exit
evermore.exe -rom <file> -shot frame.bmp -shot-at 3450         # picture of the running game at frame 3450 and exit
evermore.exe -rom <file> -check                                # check the ROM and exit
evermore.exe -background -quit 2                               # unattended run: never takes focus
evermore.exe -help                                             # list every switch (in evermore.log)
```

### Iterating quickly

These switches are for development. Everything before the window opens runs headless: no waiting, no drawing, no sound.

```
evermore.exe -rom <file> -keys @docs\images\keys-boy.txt -goto 18500    # play to frame 18500, then continue in the window
evermore.exe -rom <file> -keys @<file> -shots 3450,8100,18500 -shot s.bmp  # one run, saves s-3450.bmp, s-8100.bmp, s-18500.bmp
evermore.exe -rom <file> -load 2                                          # start from developer save slot 2 (F5 saved it)
evermore.exe -rom <file> -load <path to slot file> -speed 8              # start from a slot file, 8 times the speed
evermore.exe -rom <file> -start 72-erste-spielbare-karte                  # start at a checkpoint of the oracle recordings
```

- `-keys` takes `<frame>:<key>[:<frames>]` entries: the key goes down at the start of that frame and stays down for the given number of frames (default 1). With `@<file>` the engine reads the list from a file, where line breaks separate entries like commas do.
- `-goto <frame>` ends in the same state as playing there with the same keys. A film that contains the target is not skipped.
- `-shots` writes the same pictures as one `-shot-at` run per frame. Both never skip a film, whatever `-skipintro` says.
- A target before the starting point (after `-load`, `-goto` or `-start`) is an error.
- `-load` takes a slot (1 to 9) or a slot file and replays its inputs. Without `-room` and `-start` it uses the start the slot was saved from.
- `-speed 1|2|4|8|16` sets the initial fast forward step (the keys + and - change it).

The launcher offers every switch as a field or check box (the developer ones on its Workshop page), except `-check`, `-version` and `-help`. It remembers them in `launcher.ini` (keys and the menu key in `evermore.ini`, where the game reads them), except `-shot`, `-shot-at`, `-shots`, `-quit`, `-background`, `-autopilot` and the `-showcase` switches (including `-showcase-record`), which apply to one start only.

The game starts with "Skip the intro" on: the logo and title build-up run to "Press START", and the prologue after the name entry runs to the first playable map (Esc skips a running film even with the setting off). The skipped frames are played exactly as the original plays them, just without waiting and drawing, so the game state is the same.

German, French or Spanish: put that release's ROM into the same folder as the Europe ROM and pick the language in the internal menu (Language tab), in the launcher or with `-lang german`. Dialogue, menus, item and formula names switch; button labels drawn as graphics stay English.

Keys: arrows = D-pad, W = X, A = Y, S = B, D = A, Q/E = L/R, Enter = Start, Backspace = Select (changeable in `evermore.ini`). Developer keys for quick iteration: F1 overlay, P pause, Tab fast forward, + and - speed, F5 save and F9 load into the selected slot (1 to 9), Esc or F10 (changeable: `[keys] menu` in evermore.ini, `-menukey`, launcher page Controls) opens the internal menu: a small panel with tabs (Saves with the nine slots and preview image, Graphics with a grey read-only line naming the active renderer (Direct3D 9, GDI, or SDL2 on macOS and Linux), Controls, Language, and Developer when developer options are on), drawn in window resolution with a clean scaled font. Settings apply at once and are written to `launcher.ini` and `evermore.ini`.

To try a fresh build at a given spot: `pwsh -File tools/try.ps1 [name]` (spots in `tools/try.txt`, for example `kampf` or `dschungel`). With `-Background` the game runs hidden; a click on its taskbar button brings the window onto the main screen, the close button sends it back.

### Autopilot

The autopilot plays the part of the game that exists so far in one run, from power-on to the village, where the dog gets its name, using controller buttons only: no save states, no jumps, no changed game state. It fails when it does not arrive in time, when an event script stops or when the engine reports a path it has not rebuilt yet. Helps used: none. A god mode (`-godmode on`, nobody dies) is allowed for this RPG and is switched on in the test, but the run has not needed it. Details in [docs/durchspielen.md](docs/durchspielen.md) (German).

```
evermore.exe -rom <file> -autopilot tests\playthrough     # headless, silent, a few seconds, exit code 0 or 1
evermore.exe -rom <file> -showcase -showcase-speed 4       # watch the same run in a window that never takes focus, films fast-forwarded; click it, then + and - change the speed (1x to 128x, then max) and Esc ends it; closes after 10 s (-showcase-hold keeps it)
evermore.exe -rom <file> -godmode on -showcase-record run.mp4   # the same run as a 1920x1080 widescreen video with sound and the step caption, no window (needs ffmpeg in PATH)
```

The architecture (layers, modules, data flow) is described in [docs/architecture.md](docs/architecture.md). All documents are listed in [docs/README.md](docs/README.md) (German).

## Layout

```
engine/   engine library (see docs/architecture.md for the modules)
app/      evermore.exe
launcher/ re-evermore-launcher.exe
setup/    re-evermore-setup.exe
tests/    evermore_test.exe
tools/    build, release, progress and recording scripts
docs/     documentation, index in docs/README.md
progress/ feature list for the status chart
```

## Credits and sources

The formats come from [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) and the community research listed there. The room format follows the documentation in [everscript-vscode](https://github.com/r-bin/everscript-vscode) by r.bin (MIT), checked against the Europe release. Other sources and their licenses are in [THIRD_PARTY.md](THIRD_PARTY.md) and [docs/archiv/exploration.md](docs/archiv/exploration.md).

Secret of Evermore is © 1995 Square Co., Ltd. This project is not affiliated with or endorsed by Square Enix.

## License

[Apache License 2.0](LICENSE). Please credit Michael Malura (malura.de) when you use this code, see [NOTICE](NOTICE).

## More reverse engineering projects

| Project | Game | What it is |
|---|---|---|
| [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) | Secret of Evermore (SNES, 1995) | Reverse-engineering notes, labels and ROM extraction tools. |
| [re-sacredgold](https://github.com/maluramichael/re-sacredgold) | Sacred Gold (2004) | A from-scratch C++ engine that reads the original game data. |
| [re-gruntz](https://github.com/maluramichael/re-gruntz) | Gruntz (1999) | A from-scratch C++ engine that reads the original game data. |
| [re-silver](https://github.com/maluramichael/re-silver) | Silver (1999) | A from-scratch C++ engine that reads the original game data. |
| [re-nfsu](https://github.com/maluramichael/re-nfsu) | Need for Speed Underground (2003) | A from-scratch C++ engine that reads the original game data. |
| [re-stta](https://github.com/maluramichael/re-stta) | Starship Troopers: Terran Ascendancy (2000) | The game rebuilt function by function into a native executable. |
| [stta-community-patch](https://github.com/maluramichael/stta-community-patch) | Starship Troopers: Terran Ascendancy (2000) | Unofficial patch that restores missing menu texts and fixes the mouse and the startup crash. |
| [azeroth-survivors-re](https://github.com/maluramichael/azeroth-survivors-re) | World of Warcraft 1.12.1 | A survivors roguelite running on a from-scratch WoW 1.12.1 client engine (Rust + Bevy). |
| [dll-proxy-generator](https://github.com/maluramichael/dll-proxy-generator) | Any Windows game | A tool that creates a proxy DLL sitting between a game and the original DLL. |
