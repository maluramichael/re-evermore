# Help us test

re-evermore is an unofficial fan-made engine for Secret of Evermore, and it gets better with every fan who tries it. You need your own ROM of the game and an evening. No code, no tools. The best testers are people who remember how Secret of Evermore felt.

The automated tests know that the road from the opening through Thraxx can be played through. They do not know whether it feels right. That is what we ask you for.

## How it works

1. Install the [latest release](https://github.com/maluramichael/re-evermore/releases/latest) and choose your ROM ([manual](manual.md)). To see the intro, switch off "Skip the intro" on the Game page.
2. Play a part from the table next to the original: your cartridge or your emulator if you have one, otherwise the video.
3. [Open an issue](https://github.com/maluramichael/re-evermore/issues/new/choose) and tell us what differs. "Everything felt right" is a useful report too.

Ten minutes in one place, looked at closely, help more than a quick run through everything.

## What can be played

The video is a longplay of the US release without commentary; the engine plays the Europe release, so a few details can differ.

| Part | What happens | Video |
|---|---|---|
| Title and name | logos, title screen, name of the boy | [0:20](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=20s) |
| Intro, 1965 | Podunk, the experiment in the villa | [1:10](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=70s) |
| Intro, thirty years later | the cinema, the dog and the cat | [2:20](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=140s) |
| The villa and the machine | the garden, the lab, the teleporter | [2:40](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=160s) |
| Arrival in the space station | the butler, the professor | [4:20](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=260s) |
| First map and first fight | the bazooka, two guard robots, the ring menu | [5:20](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=320s) |
| The escape pod | the flight and the crash | [6:00](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=360s) |
| Jungle | the dog comes back changed, plants, finds, the way north-east | [6:40](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=400s) |
| Raptor ambush | the fight that leads to the village | [11:40](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=700s) |
| First village | waking up, naming the dog, the inn, the item shop, the east gate | [12:50](https://www.youtube.com/watch?v=B7zYt-q_7SU&t=770s) |

Everything after the fight against Thraxx is not built yet. The current release plays the same parts as the source code on `master`.

To see a later part of the game, switch on "Cheats" and use the [teleporter](manual.md#cheats) (F10). Reports from there are welcome too; say that you jumped.

## What to look at

**Feel.** Do the boy and the dog walk and run the way you remember? Does the camera follow the way it did? Do the attack and its charge bar react as quickly?

**Speed and timing.** How long does a walk from one landmark to the next take? How fast do text boxes, enemies and animations run?

**Health and damage.** What numbers appear on a hit, both ways? How much health and experience do you have after a fight? Read them off the screen, in the original and here.

**Mechanics.** The ring menu, weapons, sniffing with L or R, finding things, saving and loading, dying. Does anything work that should not, or the other way round?

**Enemies.** Are they in the same places, in the same number? When do they notice you, and what do they do then?

**The story.** Scenes, dialogue, music and sounds: at the right moment, in the right order?

**Languages.** English comes from the Europe ROM, German, French and Spanish when that release's ROM lies beside it. Play in yours: are all texts in the right language? Is anything cut off, missing, left in English, or are letters with accents broken?

## What a good report has

- the part and roughly where you were
- what happens here, and what the original does
- how you know: a cartridge (which release), an emulator, a video with the time, or your memory. Memory is fine, just say so
- a screenshot or a short clip if something can be seen
- the version of the engine (at the foot of the launcher) and your system
- the language you played in, and keyboard or gamepad

Numbers beat adjectives, but a feeling is a start. "The dog is too slow" is enough for us to go and measure it.

Please do not attach ROM files or saves of them. Screenshots and clips are fine.

Whoever sends a report that helps gets a place with their avatar in the [README](../README.md#contributors), if they like. Just say so in the issue.

## Also wanted

- Does it run on a real Windows XP or Windows 7 machine?
- Do saves of your cartridge or emulator (`.srm`) load?
- Does it run on a Mac ([macos.md](macos.md))?

## What of the original is in this repo

None of the game's program code and none of its files: no ROM, no saves, no memory dumps, no graphics, music or texts taken out of the ROM. The engine reads all of that from your ROM. The setup carries our two programs and licence texts, nothing else.

What you do find here: the screenshots and the launcher and banner art show the game, tests and notes quote a few names, short lines and numbers that they expect, and `engine/audio/apu.cpp` holds the 64-byte boot program of the SNES sound chip, which belongs to the console, not to the game.

The tools on the original's side (`tools/oracle/`, `tools/field/`, the Lua scripts of the emulator) run your own ROM, or single routines of it, record what happens and write the output to a folder you name, outside the repo. `tools/check_files.py` refuses ROMs, saves and programs in the repo.
