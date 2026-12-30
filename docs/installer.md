# Installer

`re-evermore-setup.exe` carries the engine as `re-evermore.exe`, the launcher and the license texts. It contains no game data.

The installer itself is `anvil::setup`, the same for all games of this family ([its documentation](https://github.com/maluramichael/anvil/blob/master/docs/setup.md)). `setup/setup.cpp` holds only what is special here: the names, the texts and the check of the ROM; `setup/CMakeLists.txt` lists the files it carries.

## What it installs

- For the current user only, without admin rights, to `%LOCALAPPDATA%\Programs\re-evermore` or the folder you choose. An update goes to the folder of the last installation. A copy of the setup goes there too, for uninstalling.
- A Start menu shortcut, and a desktop shortcut if you want one (checked by default in the window). Both open the launcher.
- An entry under Apps (`HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\re-evermore`). It remembers the install folder (`InstallLocation`) and the ROM path (`RomPath`), which the launcher and the setup window read.

## Portable zip

Each release and CI build also has `re-evermore-<version>-portable.zip` for use without the setup: one folder `re-evermore` with `re-evermore.exe`, `re-evermore-launcher.exe`, the four license texts and a `README.txt` (source: `setup/portable-readme.txt`). No game data. Build it with `python -I tools/build_setup.py --version <x.y.z> --portable`.

Unpack it into a folder you can write to, no admin rights needed. Put your ROM beside the programs, choose it in the launcher, or pass `re-evermore.exe -rom <file>`. Settings (`launcher.ini`, `evermore.ini`), the save file `evermore.srm`, the save state `slots` and `evermore.log` lie in that folder. Nothing is written to the registry. Delete the folder to remove it.

## Why it asks for a ROM file

The game is one file, so there is no game folder to point to. The setup checks it with the engine's own code (`engine/rom/rom_check`): the SHA-1 of the file, without the 512-byte copier header if there is one. Only Secret of Evermore (Europe) is accepted. The ROM is not copied or changed, only its path is stored.

An unknown version, also another release of the game, is installed only after a question in the window or with `/force`. The engine still does not play it: the launcher then says so and asks for another ROM.

## Command line

| Call | Effect |
|---|---|
| no switch | window: choose the ROM, install, uninstall |
| `/uninstall` | asks, then uninstalls |
| `/S /game <file> [/dir <folder>] [/desktop] [/force]` | installs without a window |
| `/S /uninstall` | uninstalls without a window |
| `-background -shot <png> -quit` | writes a picture of the window, which nobody sees |
| `/testroot <folder>` | everything goes below this folder, nothing into your profile (for tests) |

`/rom <file>` means the same as `/game <file>`, earlier versions knew only that name. If a call has both, `/rom` counts.

`/force` installs even if the ROM is unknown or not supported. Without `/desktop` no desktop shortcut is created, an existing one stays.

Exit codes of a silent run (`/S`):

| Code | Meaning |
|---|---|
| 0 | done |
| 1 | error, for example a program file cannot be written because the game is still running |
| 2 | ROM unknown or not supported (without `/force`) |
| 3 | no ROM given or the file cannot be read |

The log is `%TEMP%\re-evermore-setup.log`. It is appended to and contains the ROM path.

## Changed after 0.9.0

The installer moved to `anvil::setup`. It updates an installation of an earlier version in place, settings and saves stay. What is different:

- The install folder can be chosen, and the button says Update when re-evermore is installed already.
- `/game`, `/dir`, `/testroot`, `-background`, `-shot` and `-quit` are new.
- `/force` no longer installs without any ROM file (exit code 3), and it stores the path of an unknown ROM.
- An unknown ROM can be installed from the window after a question; before, the button stayed off.

## Uninstalling

Removed: the engine, the launcher, the copy of the setup, the license texts, `evermore.log`, both shortcuts and the Apps entry with the stored paths.

Kept: your ROM, and everything else in the install folder, such as the save file `evermore.srm` and the settings in `evermore.ini` and `launcher.ini`. The folder is removed only if it is empty. The save state slots in `%LOCALAPPDATA%\re-evermore\devstates` are not touched either.

## SmartScreen

The setup is not signed, so Windows SmartScreen warns on first start: "More info", then "Run anyway". The source of the setup does not show this, it is the same note as in the [manual](manual.md#install).
