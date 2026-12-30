> [!WARNING]
> **Brand new and barely tested.** We are pushing hard to get this playable, so expect bugs, crashes and things that feel wrong.
>
> **How far can you play?** The opening: intro, first fight, escape pod, the jungle and into the first village, where you can save and name the dog. That is where it ends for now, most of the village and everything after it is not built yet.
>
> **Testers and helpers wanted.** Do you remember how Secret of Evermore felt? Play the opening next to the original and tell us what is off: how the boy and the dog move, damage and timing, the music, or the texts in your language. You need your own ROM of the game, no code. [How to help with testing](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md), or come and say hi on [Discord](https://malura.de/go/discord?ref=re-evermore).

All the games we are rebuilding: [games.devnetik.de](https://games.devnetik.de).

A new launcher. This build of re-evermore plays the start of Secret of Evermore from your own ROM (English Europe release): logo and title, name entry, the 1965 prologue, the first map in Omnitopia, the fight against the two guard robots, the escape pod flight, the crash into the jungle and the way from there through the raptor ambush to the village, where you can save.

![The new launcher](https://raw.githubusercontent.com/maluramichael/re-evermore/v0.8.0/docs/images/launcher.png)

**New since v0.7.0:**
- The launcher is new. The settings are on the pages Game, Picture, Controls and Workshop, with a search over all of them, and it works with mouse or keyboard alone. Your existing `launcher.ini` and `evermore.ini` are kept.
- All twelve pad buttons can be bound in the launcher.
- The key that opens the internal menu is one setting now: a key you choose in the game is no longer overridden by the launcher at the next start.
- Boy and dog level up, and the messages for money, weapon levels, dog and level appear.
- A script step that is not built yet no longer freezes the game: the window closes and you keep control.
- Widescreen: the picture width no longer jumps while scrolling, only the HUD moves to the screen edges, and sleeping runners and flyers no longer stand frozen in the side strips.
- The tabs of the internal menu stay inside the window.
- Started without arguments, the game takes the ROM from its own folder if no other is set.

**Known limits:**
- Most of the village behind the jungle is not built yet.
- The launcher has been tested on Windows 11, not yet on a real Windows XP or Windows 7 machine. Reports are welcome.

**Install:** download `re-evermore-setup.exe`, run it, choose your ROM, start re-evermore from the Start menu or desktop shortcut. Per-user install without admin rights; the setup is not signed, so Windows SmartScreen warns on first start.

**Where it runs:** Windows XP SP3 and later, 64 bit Windows 10 and 11 included. There is no download for Linux or macOS: build the game and the launcher from the source ([Linux](https://github.com/maluramichael/re-evermore/blob/master/docs/linux.md), [macOS](https://github.com/maluramichael/re-evermore/blob/master/docs/macos.md)).

**Which ROM:** the English Europe release. German, French and Spanish texts come from those releases' ROMs beside it, the US release does not work yet.

**Something wrong?** The log is `evermore.log` beside the program. [How to report a problem](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md).

Fights roll their random numbers with the original formulas but a different sequence: the original's random generator depends on spare CPU time, which cannot be reproduced without emulating the processor.
