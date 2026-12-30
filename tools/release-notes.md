> [!WARNING]
> **Brand new and barely tested.** We are pushing hard to get this playable, so expect bugs, crashes and things that feel wrong.
>
> **How far can you play?** The opening: intro, first fight, escape pod, the jungle and into the first village, where you can save and name the dog. That is where it ends for now, most of the village and everything after it is not built yet.
>
> **Testers and helpers wanted.** Do you remember how Secret of Evermore felt? Play the opening next to the original and tell us what is off: how the boy and the dog move, damage and timing, the music, or the texts in your language. You need your own ROM of the game, no code. [How to help with testing](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md), or come and say hi on [Discord](https://malura.de/go/discord?ref=re-evermore).

All the games we are rebuilding: [games.devnetik.de](https://games.devnetik.de).

re-evermore 0.9.0 plays the start of Secret of Evermore from your own ROM (English Europe release), from the logo and title to the first village.

![The launcher](https://raw.githubusercontent.com/maluramichael/re-evermore/v0.9.0/docs/images/launcher.png)

## New since 0.8.0

**For testers**
- A teleporter into all 127 maps. Switch on "Cheats" in the launcher (page Game), press F10 and open the tab Cheats ([how it works](https://github.com/maluramichael/re-evermore/blob/master/docs/manual.md#cheats)). Many later maps are not finished, and their scripts stop early.
- `evermore.log` now names the version, your system, the ROM and the last step the game reached.

**Menu and launcher**
- Ctrl+F11 shows frames per second and frame time. It is off by default.
- The F10 menu has a tab Game with "Skip the intro" and the logic rate. Both apply from the next start with the launcher.
- The Graphics tab of the F10 menu names the renderer in use.
- A menu key set to F5, F9 or a digit now only opens and closes the menu.
- The launcher remembers its window size, comes up in front of other windows and has a new title picture.

**Saves, folders and ROMs**
- The save slots of F5, F9 and the menu now lie in the folder `slots` beside the program. Slots from an earlier version stay where they are and are still used.
- A folder with letters outside your Windows code page is now remembered by the launcher and reaches the game.
- A ROM the game cannot use gives one message that names the file and says what to do.

**Fixes**
- A title screen left without pressing START starts over at the logo instead of staying black.
- Sound: an effect waits for its song, and several cases where the music fell silent are fixed.
- A flight that is not built yet no longer stops the story script.
- Broken game files are tested more thoroughly, and a damaged checkpoint can no longer keep the start busy for hours.

**Linux and macOS**
- The game and the launcher now build and run on Linux, and the launcher also runs on macOS. There is no download for either, you build from the source.

**Known limits:**
- Most of the village behind the jungle is not built yet.
- Not tested on a real Windows XP machine, nor on Windows 7. Reports are welcome.

**Install:** download `re-evermore-setup.exe`, run it, choose your ROM, start re-evermore from the Start menu or desktop shortcut. Per-user install without admin rights; the setup is not signed, so Windows SmartScreen warns on first start.

**Where it runs:** Windows XP SP3 and later, 64 bit Windows 10 and 11 included. There is no download for Linux or macOS: build the game and the launcher from the source ([Linux](https://github.com/maluramichael/re-evermore/blob/master/docs/linux.md), [macOS](https://github.com/maluramichael/re-evermore/blob/master/docs/macos.md)).

**Which ROM:** the English Europe release. German, French and Spanish texts come from those releases' ROMs beside it, the US release does not work yet.

**Something wrong?** The log is `evermore.log` beside the program. [How to report a problem](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md).

Fights roll their random numbers with the original formulas but a different sequence: the original's random generator depends on spare CPU time, which cannot be reproduced without emulating the processor.
