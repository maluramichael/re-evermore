# Contributing

<!-- game:start -->
re-evermore is an unofficial fan project, and everyone who likes the game can help. You do not have to write code. Playing a part and telling us what is off is the most useful thing right now: [docs/testing.md](docs/testing.md).
<!-- game:end -->

<!-- game:start -->
**Play in your language.** The game exists in English, German, French and Spanish, and we cannot judge all of them. Missing text, cut off lines, broken accents, a name that stays English: tell us, or fix it in a pull request. Always say which language you played.
<!-- game:end -->

**Screenshots always help**, in every issue and every pull request. Best are two of the same spot: the original and ours. A short clip is even better for movement.

## The one rule

The code you bring is your own. How you find out what the original does is up to you: play it, measure it, watch it in an emulator's debugger, take your own ROM apart in Ghidra. Then write it for this engine yourself, in your own words and with its own structure. Pasted decompiler or disassembler output, also with nicer names, cannot be merged, and neither can game files, ROMs, saves or memory dumps.

## Before you start

- **Small fix:** just open a pull request.
- **Anything larger:** open an issue first and say what you plan. That saves you from building something that is already in progress.
- **Looking for something?** See the [open issues](https://github.com/maluramichael/re-evermore/issues) and the list of what works and what is missing in [docs/progress.md](docs/progress.md).

## What matters to us

1. It behaves like the original. Improvements are welcome as an option, and the original behaviour stays available.
<!-- game:start -->
2. We can see how you know. "The charge takes 2 seconds, counted in the video at 9:12" can be checked, "feels better" cannot.
<!-- game:end -->
3. One topic per pull request. Three small ones are merged sooner than one large one.

## How to build and test

[docs/building.md](docs/building.md) for Windows, [docs/macos.md](docs/macos.md) for the Mac, [docs/linux.md](docs/linux.md) for Linux. Tests that need the ROM skip themselves when you have none, and GitHub runs the others for you. We run the tests with the ROM before merging.

A bug fix or a new behaviour comes with a test when it can be tested. Code follows `.clang-format` and [docs/conventions.md](docs/conventions.md), code comments and commit messages are in English.

## What we need in a pull request

- what changes, and why
- how the original does it, and where you know that from
<!-- game:start -->
- what you tested: part of the game, language, system, release of your ROM
<!-- game:end -->
- screenshots before and after, or a clip, whenever something can be seen
- confirmation that you wrote the code yourself and no game files are in it

The template asks for these. If you do not know something, write that. We would rather help than guess.

## AI tools

Welcome. You are still the author: you have run it, you can explain it, and it is written for this engine, not decompiler output passed through. Tell us which parts you did not test. Coding agents find their short version in [AGENTS.md](AGENTS.md).

## What happens then

GitHub builds your change and checks that no game files are in it. Then someone reads it, plays the spot and either merges it or says exactly what is missing. Your work is released under the [Apache License 2.0](LICENSE), and you get a place with your avatar in the README if you like.
