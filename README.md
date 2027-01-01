<div align="center">

<img src="docs/images/banner.jpg" alt="Secret of Evermore, unofficial fan-made engine" width="100%">

# re-evermore

<!-- links:start -->
[![Support me on Ko-fi](https://malura.de/assets/badge/kofi.svg)](https://malura.de/go/kofi?ref=re-evermore) [![Check out my page](https://malura.de/assets/badge/malura.svg)](https://malura.de/go/site?ref=re-evermore) [![Join the Discord](https://malura.de/assets/badge/discord.svg)](https://malura.de/go/discord?ref=re-evermore) [![Listed on Decomp Buddy](https://decompbuddy.com/badge.svg)](https://decompbuddy.com/games/secret-of-evermore-re-evermore-snes)
<!-- links:end -->
[![License: Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

**An unofficial fan-made engine for Secret of Evermore (SNES, 1995), open source and written from scratch in C++.**

Built by fans of the game, with no connection to the original developers or publishers.

A boy, his dog and a world that turns out to be four.<br>
Bring your own ROM of the game, the engine does the rest.

**[Download](https://github.com/maluramichael/re-evermore/releases/latest)** · [Manual](docs/manual.md) · [Help test](docs/testing.md) · [Build it](docs/building.md) · [Progress](docs/progress.md) · [Roadmap](https://github.com/maluramichael/re-games) · [All our games](https://games.devnetik.de)

</div>

> [!NOTE]
> **This is an unofficial fan project.** It is not affiliated with or endorsed by the original developers or publishers. All game names and trademarks belong to their owners.
>
> The engine is new C++ code, written from scratch. This repository contains no game data: the engine reads your own ROM of the game.

> [!WARNING]
> **Brand new and barely tested.** We are pushing hard to get this playable, so expect bugs, crashes and things that feel wrong.
>
> **How far can you play?** From the intro through the first village, the quicksand, both bug mazes and the fight against Thraxx. You need your own ROM. [See the parts you can play](docs/testing.md).
>
> **Testers and helpers wanted.** Do you remember how Secret of Evermore felt? Play the opening next to the original and tell us what is off: how the boy and the dog move, damage and timing, the music, or the texts in your language. You need your own ROM of the game, no code. [How to help with testing](docs/testing.md), or come and say hi on [Discord](https://malura.de/go/discord?ref=re-evermore).

## What you get

- **The road to Thraxx, playable**: from the logo and title screen, through the first village and bug mazes, to Thraxx.
- **Faithful**: the intro up to the first playable map runs frame for frame like the original, checked against recordings of it.
- **Four languages**: English from the Europe ROM, German, French and Spanish when that release's ROM lies beside it.
- **Modern screens**: widescreen, window or fullscreen, sharp whole-number scaling.
- **Comfort**: nine save slots with preview, import of saves from the original, fast forward, every key can be changed.
- **A launcher** with a control for every setting. No admin rights needed, no emulator.

## Status

<!-- status:start -->
**49 of 79 known features tested.** As of 30 Dec 2026, details in [docs/progress.md](docs/progress.md).

<p align="center">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="docs/progress-dark.svg">
<img src="docs/progress.svg" alt="49 of 79 known features tested" width="100%">
</picture>
</p>
<!-- status:end -->

Take these numbers with a grain of salt. "Known" is our own list of what the game can do, and we have surely missed things. "Tested" means an automated test passes, not that it feels like the original. Found something that is not on the list? Tell us.

Still missing: everything after the fight against Thraxx, and alchemy. The engine draws all 127 maps of the game from your ROM.

## Your ideas wanted

This is our own engine, so we can build whatever we want. Tell us what you would love to see, on [Discord](https://malura.de/go/discord?ref=re-evermore) or as an [issue](https://github.com/maluramichael/re-evermore/issues/new/choose). No idea is too weird.

The goal: as close to the original as we can get, with cool extras you can switch on if you like, and everything open to extend. What we are aiming for:

- **Mods**: change and extend the game without touching the engine.
- **Modern systems**: today's screens, controls and hardware.
- **Quality of life**: the small things you always missed back then.
- **Runs everywhere**: from Windows XP up to current Windows, plus Linux and macOS.

## Screenshots

<!-- gallery:start -->
<table>
<tr>
<td width="50%"><img src="docs/images/title.jpg" alt="Title screen"><br>Title screen</td>
<td width="50%"><img src="docs/images/title-bolts.gif" alt="Title sequence with the lightning"><br>Title sequence with the lightning</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/name.jpg" alt="Name entry"><br>Name entry</td>
<td width="50%"><img src="docs/images/podunk.jpg" alt="Podunk, 1965: the intro runs on the game&#x27;s own scripts"><br>Podunk, 1965: the intro runs on the game&#x27;s own scripts</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/bijou.jpg" alt="Boy and dog in front of the Bijou, 1965"><br>Boy and dog in front of the Bijou, 1965</td>
<td width="50%"><img src="docs/images/professor.jpg" alt="The experiment, with the game&#x27;s own text engine"><br>The experiment, with the game&#x27;s own text engine</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/cinema.jpg" alt="Thirty years later"><br>Thirty years later</td>
<td width="50%"><img src="docs/images/garden.jpg" alt="Following the dog into the villa garden"><br>Following the dog into the villa garden</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/mummy.jpg" alt="Inside the villa"><br>Inside the villa</td>
<td width="50%"><img src="docs/images/lab.gif" alt="The lab: the teleporter powers up"><br>The lab: the teleporter powers up</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/omnitopia.jpg" alt="Arrival in Omnitopia"><br>Arrival in Omnitopia</td>
<td width="50%"><img src="docs/images/first-map.jpg" alt="The first playable map, handed over from the intro"><br>The first playable map, handed over from the intro</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/robots.jpg" alt="The first fight: the guard robots attack"><br>The first fight: the guard robots attack</td>
<td width="50%"><img src="docs/images/ring.jpg" alt="The ring menu"><br>The ring menu</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/flight.jpg" alt="The escape pod flies out of the fortress"><br>The escape pod flies out of the fortress</td>
<td width="50%"><img src="docs/images/jungle.jpg" alt="The jungle after the crash, with the dog"><br>The jungle after the crash, with the dog</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/shop.jpg" alt="Buying in the item shop of the first village"><br>Buying in the item shop of the first village</td>
<td width="50%"><img src="docs/images/inn.jpg" alt="A night at the inn"><br>A night at the inn</td>
</tr>
<tr>
<td width="50%"><img src="docs/images/glass-hall.jpg" alt="Glass hall of the castle, whole map drawn from the ROM data (map 16)"><br>Glass hall of the castle, whole map drawn from the ROM data (map 16)</td>
<td width="50%"><img src="docs/images/alchemist-hut.jpg" alt="Jungle with the alchemist&#x27;s hut, whole map (map 1)"><br>Jungle with the alchemist&#x27;s hut, whole map (map 1)</td>
</tr>
</table>
<!-- gallery:end -->

The pictures are from the engine itself and show data of the original game.

## Get started

1. Download `re-evermore-setup.exe` from the [latest release](https://github.com/maluramichael/re-evermore/releases/latest) and run it.
2. Choose your ROM file of the Europe release.
3. Start the launcher and press Play.

Without the setup, take the [portable zip](docs/installer.md#portable-zip). Linux and Steam Deck have their own download, `re-evermore-linux-x86_64.tar.gz` ([what it needs](docs/linux.md)). There is no download for macOS: build from the source with `sh tools/build-mac.sh` ([macOS](docs/macos.md)).

It is made for Windows XP SP3 and later, 64 bit Windows 10 and 11 work too; a real XP machine has not been tried yet. Windows SmartScreen may warn about the unsigned file: "More info", then "Run anyway". Everything else is in the [manual](docs/manual.md).

**Which ROM:** the English Europe release starts the game, with or without a copier header. The German, French and Spanish releases only add their texts when they lie beside it, the US release does not work yet.

**Something wrong?** The log is `evermore.log` beside the program (the setup installs to `%LOCALAPPDATA%\Programs\re-evermore`). [How to report a problem](docs/testing.md).

## Documentation

| Document | What is in it |
|---|---|
| [Manual](docs/manual.md) | setup, launcher, keys, languages, saves, command line |
| [Building](docs/building.md) | build, tests, developer switches, autopilot, folders |
| [Architecture](docs/architecture.md) | how the engine is built |
| [macOS](docs/macos.md) | native build on a Mac |
| [Conventions](docs/conventions.md) | how code and comments are written |
| [All documents](docs/README.md) | plan, research notes, the path through the game (mostly German) |

## Contributors

Playing a part and writing down what is off counts as much as code. Everyone who helps gets a place here.

AI tools are welcome, for code, texts and research. The same rules hold as without them: you have run it, you can explain it, and the code is written for this engine, not pasted from a decompiler. [How to contribute](CONTRIBUTING.md)

<!-- contributors: one <td> per person, GitHub login and what they did (code, testing, translation, research). Ask first. People without a GitHub account are listed by nickname, without a link, with the placeholder docs/images/contributor-placeholder.svg instead of a picture. -->
<table>
<tr>
<td align="center"><a href="https://github.com/maluramichael"><img src="https://github.com/maluramichael.png?size=96" width="72" height="72" alt="maluramichael"><br><sub><b>maluramichael</b></sub></a><br><sub>code</sub></td>
<td align="center"><img src="docs/images/contributor-placeholder.svg" width="72" height="72" alt="Bumpy"><br><sub><b>Bumpy</b></sub><br><sub>testing</sub></td>
<td align="center"><a href="docs/testing.md"><b>You?</b></a><br><sub>testing, code,<br>translation</sub></td>
</tr>
</table>

## More games

Secret of Evermore is one of the classics we write fan engines for. You can find all of them on [games.devnetik.de](https://games.devnetik.de). The [roadmap](https://github.com/maluramichael/re-games) shows what works in which game and what is planned.

## Legal

This repository contains no code from the original game and no game data; the banner, the launcher pictures and the screenshots show artwork of the original game. Secret of Evermore and its trademarks belong to their respective rights holders. This project is not affiliated with or endorsed by them.

Licensed under Apache-2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). Please credit Michael Malura (malura.de) when you use this code. Built on [anvil](https://github.com/maluramichael/anvil). The file formats come from [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re) and the community research listed there; the room format follows the documentation in [everscript-vscode](https://github.com/r-bin/everscript-vscode) by r.bin (MIT). All sources: [THIRD_PARTY.md](THIRD_PARTY.md).
