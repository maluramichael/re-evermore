> [!WARNING]
> **Brand new and barely tested.** We are pushing hard to get this playable, so expect bugs, crashes and things that feel wrong.
>
> **How far can you play?** The opening: intro, first fight, escape pod, the jungle and the first village, where you can name the dog, rest and save at the inn, trade in the item shop and use what you bought. You can walk out of the east gate into the jungle behind it. That is where it ends for now, everything after it is not built yet.
>
> **Testers and helpers wanted.** Do you remember how Secret of Evermore felt? Play the opening next to the original and tell us what is off: how the boy and the dog move, damage and timing, the music, or the texts in your language. You need your own ROM of the game, no code. [How to help with testing](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md), or come and say hi on [Discord](https://malura.de/go/discord?ref=re-evermore).

All the games we are rebuilding: [games.devnetik.de](https://games.devnetik.de).

re-evermore 0.10.0 makes the first village work: its inn and item shop, healing items and the way out to the east. You play it from your own ROM (English Europe release).

![The item shop of the first village](https://raw.githubusercontent.com/maluramichael/re-evermore/v0.10.0/docs/images/shop.jpg)

## New since 0.9.0

**The village**
- The item shop buys and sells, with the ring menu of the original around the shopkeeper.
- The inn shows your purse and lets you sleep for the night.
- Petals, Nectar, Honey, Essence and Dog Biscuits can be used from the ring menu. Pixie Dust, Wings and Call Bead do not work yet and stay in the bag.
- Beyond the east gate, enemies come back in the jungle the way they do in the original.

**Title screen**
- Left alone, the title screen now plays the demo of the original. START leaves it.

**Sound**
- Master, music and effects volume: in the launcher, in the F10 menu and as start switches (`-mastervolume`, `-musicvolume`, `-sfxvolume`).

**Launcher**
- The choice of the save file moved to the Game page.

**Downloads**
- A portable zip for use without the setup.
- The setup lets you choose the install folder and updates an earlier version in place.
- A first download for Linux and Steam Deck (64-bit x86). Not tried on a real Steam Deck.

**Known limits:**
- Everything after the first village and the jungle east of it is not built yet, bosses and alchemy among it.
- Not tested on a real Windows XP machine, nor on Windows 7. Reports are welcome.

**Install on Windows:** download `re-evermore-setup.exe`, run it, choose your ROM, start re-evermore from the Start menu or desktop shortcut. Per-user install without admin rights; the setup is not signed, so Windows SmartScreen warns on first start. Without the setup: unpack `re-evermore-0.10.0-portable.zip` and put your ROM beside the programs.

**Linux:** unpack `re-evermore-linux-x86_64.tar.gz`, choose your ROM in the launcher ([what it needs](https://github.com/maluramichael/re-evermore/blob/master/docs/linux.md)).

**Where it runs:** Windows XP SP3 and later, 64 bit Windows 10 and 11 included, and Linux with glibc 2.28 or newer. There is no download for macOS: build from the source ([macOS](https://github.com/maluramichael/re-evermore/blob/master/docs/macos.md)).

**Which ROM:** the English Europe release. German, French and Spanish texts come from those releases' ROMs beside it, the US release does not work yet.

**Something wrong?** The log is `evermore.log` beside the program. [How to report a problem](https://github.com/maluramichael/re-evermore/blob/master/docs/testing.md).

Fights roll their random numbers with the original formulas but a different sequence: the original's random generator depends on spare CPU time, which cannot be reproduced without emulating the processor.
