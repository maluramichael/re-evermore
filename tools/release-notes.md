> [!WARNING]
> **Brand new and barely tested.** We are pushing hard to get this playable, so expect bugs, crashes and things that feel wrong.
>
> **How far can you play?** From the intro through the first village, the quicksand, both bug mazes and the fight against Thraxx. You need your own ROM. [See the parts you can play](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md).
>
> **Testers and helpers wanted.** Play next to the original and tell us what feels different: movement, damage, timing, music or text. You need your own ROM, no code. [How to help with testing](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md), or come and say hi on [Discord](https://malura.de/go/discord?ref=re-evermore).

re-evermore 0.11.0, our fan engine for Secret of Evermore, covers the road from the first village to Thraxx. You need your own copy of the game.

## New since 0.10.0

**The road to Thraxx**
- Play through the quicksand and tar pits, cross both bug mazes and reach the door to Thraxx.
- Fight Thraxx and see the battle through to victory, including his Acid Rain spell and the Spider's Claw.
- Coleoptera can cast Flash and Storm, with their animated effects.

**Controls and launcher**
- The launcher now has the standard Game, Graphics and Controls pages.
- Rebind all twelve gamepad buttons in the F10 menu.
- Existing launcher setting names continue to load.

**Sound**
- A warning sound plays when health is low.

## Not there yet

- The game does not continue past the fight against Thraxx.
- Fights use the original random formulas, but their random sequence differs because the original depends on spare CPU time.
- Windows XP and Windows 7 have not been tested on real machines.

## What you need

- The English Europe release ROM. German, French and Spanish text is read from the matching ROM when it is beside the English one. The US release does not work yet.
- Windows XP SP3 or newer, or Linux with glibc 2.28 or newer. macOS users can build from [source](https://github.com/maluramichael/re-evermore/blob/master/docs/macos.md).

## Install

**Windows:** download `re-evermore-setup.exe`, run it, choose your ROM and start the game from the Start menu or desktop shortcut. The per-user setup needs no admin rights. It is not signed, so SmartScreen warns on first start.

**Linux:** unpack `re-evermore-linux-x86_64.tar.gz` and choose your ROM in the launcher. See [Linux requirements](https://github.com/maluramichael/re-evermore/blob/master/docs/linux.md).

## Portable

Unpack `re-evermore-0.11.0-portable.zip` and put your ROM beside the programs.
