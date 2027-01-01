# Manual

re-evermore is an unofficial fan-made engine for Secret of Evermore. It brings no game data, you play with your own ROM of the game.

## Install

Get `re-evermore-setup.exe` from the [latest release](https://github.com/maluramichael/re-evermore/releases/latest), run it and choose your ROM file. It installs for your user only, without admin rights; the Start menu and desktop shortcuts open the launcher. Without the setup, unpack the [portable zip](installer.md#portable-zip). The setup is not signed, so Windows SmartScreen warns on first start: "More info", then "Run anyway".

Playing needs Windows XP SP3 or later (32-bit and 64-bit Windows). Graphics use Direct3D 9 and fall back to GDI, sound uses DirectSound. The build is checked against the XP export lists in the CI; it has not been run on a real XP machine yet, so reports from XP and Windows 7 are welcome.

You need your own ROM of the game. The engine recognizes all six retail releases and plays the English Europe release (SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`). It reads the data from your ROM; no emulator and no code from the ROM run.

## Launcher

![The launcher: the title picture with Play, the groups of settings and your ROM](images/launcher.png)

`re-evermore-launcher.exe` shows the title picture with Play and one card for each group of settings (Game, Picture, Sound, Controls). It has a control for every setting and key. Switches for developers and test runs have none, see [building.md](building.md#developer-switches). Beside an open group of settings stands the spine of the game's case: a click on it, "Back" or Esc leads back.

The launcher remembers settings in `launcher.ini` (keys and the menu key are in `evermore.ini`, where the game reads them). They go beside the program when that folder is writable. Otherwise the game and launcher use the user's data folder on each platform.

- Windows `%APPDATA%\re-evermore`
- macOS `~/Library/Application Support/re-evermore`
- Linux `$XDG_CONFIG_HOME/re-evermore` (default `~/.config/re-evermore`)

The save file (`-sram`) is on the Game page and is remembered too. Values an older launcher stored for switches it no longer offers (a map to open, a checkpoint, a save slot and so on) stay in the file and start nothing.

The names are the same as in our other engines. In `evermore.ini`: `[display] window = windowed|borderless|fullscreen` (`fullscreen` is the exclusive mode) and `[keys] menu_key`. In `launcher.ini` `[launcher]`: `skip_intro`, `cheats` and `integer_scale` (`0` or `1`), `borders = blur|black`, `renderer = auto|gdi`. Names of earlier releases (`mode`, `menu`, `integer`, numbers for borders and renderer) are still read; the game or the launcher writes the new ones.

## Where your files are

The game and launcher need no registry entries, so a folder you copy elsewhere is a whole installation. New settings, the default save and the log go beside the program when it can be written. Otherwise they use the user's data folder described above. Existing settings and saves in the user folder are still used.

| File | What it holds |
|---|---|
| `launcher.ini` | the launcher's settings and the ROM you chose |
| `evermore.ini` | keys, display mode, settings changed in the game |
| `evermore.srm` | what you save inside the game |
| `slots` (folder) | the nine slots of F5, F9 and the internal menu |
| `evermore.log` | the log of the last start: version, system, ROM and the last step reached, in the user's data folder when the program folder cannot be written |

This holds with the setup (it installs to `%LOCALAPPDATA%\Programs\re-evermore`; uninstalling leaves settings and saves) and without it, in any folder you can write to. Umlauts, Cyrillic letters and spaces in folder and file names are fine.

Earlier versions kept the slots in `%LOCALAPPDATA%\re-evermore\devstates` (macOS `~/Library/Application Support/re-evermore/devstates`, Linux `~/.local/share/re-evermore/devstates`). If yours are there, they stay there and are used on.

In a folder without write rights, such as `C:\Program Files`, settings, saves and the log use `%APPDATA%\re-evermore`. The development slots remain in `%LOCALAPPDATA%\re-evermore\devstates`.

## Languages

German, French or Spanish: put that release's ROM into the same folder as the Europe ROM and pick the language in the internal menu (tab Game), in the launcher or with `-lang german`. Dialogue, menus, item and formula names switch; button labels drawn as graphics stay English.

## Keys

**Game pad** is on by default in the launcher's Controls page. Use the first XInput controller on Windows or an SDL2 game controller on macOS and Linux. You can use the keyboard at the same time.

| Controller | SNES button |
|---|---|
| D-pad or left stick | Directions |
| Bottom, right, top, left (Xbox A, B, Y, X) | B, A, X, Y |
| Left and right shoulders | L and R |
| Start and Back | Start and Select |

The layout is fixed. Clear **Game pad** to save `gamepad=0` under `[launcher]` in `launcher.ini`, or use `-gamepad on` or `-gamepad off` for one run. Background runs, the autopilot and `-keys` ignore the controller.

Arrows = D-pad, W = X, A = Y, S = B, D = A, Q/E = L/R, Enter = Start, Backspace = Select (changeable in the launcher, on the tab Controls of the internal menu or in `evermore.ini`). In the menu, Enter on a button waits for a key: a new one is added, one the button already has is removed, Esc cancels. A button never stays without a key, removing the last one brings the default back. The new keys apply when the menu closes.

F1 overlay, P pause, Tab fast forward, + and - speed, F5 save and F9 load into the selected slot (1 to 9). Esc or F10 (changeable: `[keys] menu_key` in `evermore.ini`, `-menukey`, launcher page Controls) opens the internal menu: a small panel with tabs (Saves with the nine slots and preview pictures, Game, Picture, Sound, Controls, and with cheats on Cheats and Developer). Settings apply at once, except Skip the intro and Logic rate on the tab Game: they apply from the next start with the launcher. Ctrl+F11 switches the performance display (frames per second and frame time): small, detailed, off. It is off by default; level and corner are also on the tab Picture, in the launcher (page Picture) and in `evermore.ini` (`[display] performance_display = off|small|detailed`, `performance_corner = top_left|top_right|bottom_left|bottom_right`). It is drawn on the window only, never into screenshots or recordings.

Volume: Master, Music and Effects, 0 to 100 in steps of 5, on the tab Sound (heard at once), on the launcher's page Sound and in `evermore.ini` (`[sound] master_volume`, `music_volume`, `sfx_volume`). Master scales the other two. `-mastervolume`, `-musicvolume` and `-sfxvolume <0..100>` set them for one start. Videos (`-showcase-record`) and watched autopilot runs ignore them.

## Cheats

Switch on "Cheats" on the launcher's Game page (or start with `-cheats on`). Then press F10, in the title menu or while playing, and go to the tab Cheats:

1. **Map:** type the number (0 to 126) and press Enter, or step with Left and Right. The picture below shows the map.
2. **Equipment:** "As carried" takes along what you have in the running game, "As in a new game" starts fresh, "Everything" gives every weapon, formula, ingredient, item and piece of gear, and money.
3. **Teleport:** press Enter.

Every map loads, but many are not finished: the engine is built in story order, so scripts on later maps stop early. That is known. A boy without a weapon gets the first one. The dog takes the shape of the act the map belongs to, and you earn and pay in the currency of that act. After a jump or a cheat that changes play, F5 reports `CANNOT SAVE THIS RUN`. F9 still loads the last successful save. Saving in the game itself works as usual.

**Walk through walls** lets you pass walls, objects, and other figures. You can still use doors, talk, and open chests. Turning it off inside a wall moves the party to nearby free ground. Saving in the game stores a free position without moving the party there until you load.

## Skipping the intro

The game starts with "Skip the intro" on: the logo and title build-up run to "Press START", and the prologue after the name entry runs to the first playable map (Esc skips a running film even with the setting off). The skipped frames are played exactly as the original plays them, just without waiting and drawing, so the game state is the same.

## Command line

```
re-evermore-launcher.exe                                       # choose the ROM, set options, then Play
evermore.exe -rom "Secret of Evermore (Europe).sfc"            # start at the logo, skips the intro by default
evermore.exe -rom <file> -skipintro off                        # play logos, title sequence and prologue as the original
evermore.exe -rom <file> -room 16                              # open one map
evermore.exe -rom <file> -room 24 -shot map.bmp                # save the whole map as a picture and exit
evermore.exe -rom <file> -check                                # check the ROM and exit
evermore.exe -help                                             # list every switch (in evermore.log)
```

More switches, for development and testing: [building.md](building.md).

## Problems

Open an [issue](https://github.com/maluramichael/re-evermore/issues/new/choose) or come to the [Discord](https://malura.de/go/discord?ref=re-evermore). The log is `evermore.log` beside the program, or in the user's data folder when that folder cannot be written.

If the game fails right after Play, the launcher shows the path and offers **Open the log**.
