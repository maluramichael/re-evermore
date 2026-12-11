From power-on out of the southern jungle. This build of re-evermore plays the start of Secret of Evermore from your own ROM (English Europe release): logo and title, name entry, the 1965 prologue, the first map in Omnitopia, the fight against the two guard robots, the escape pod flight, the crash into the jungle and the way from there to the raptors' map.

**New since v0.6.0:**
- re-evermore now runs on Windows XP SP3 and every Windows after it, 32-bit and 64-bit. It is built as a 32-bit program with the v141_xp toolset; graphics use Direct3D 9 with a GDI fallback, sound uses DirectSound.
- The picture is unchanged: it is still composed in software and the windowed results are pixel-identical to the previous build, so the tests against the original recordings give the same results as before.
- The setup is checked in the CI against the list of functions Windows XP SP3 exports. It has not been run on a real Windows XP or Windows 7 machine yet, so reports from those are welcome.
- Settings and saves stay where they were, next to the program.
- New launcher choices: Graphics "Automatic (Direct3D 9)" or "Software (GDI)" (`-renderer auto|d3d9|gdi`).

**Known limits:**
- Walking further north on the new map starts the raptor ambush, which is not built; the village behind it is not built either.
- Level-ups, the message for money drops and the message for a new weapon level are not built.

**Install:** download `re-evermore-setup.exe`, run it, choose your ROM, start re-evermore from the Start menu or desktop shortcut. Per-user install without admin rights; the setup is not signed, so Windows SmartScreen warns on first start.

Fights roll their random numbers with the original formulas but a different sequence: the original's random generator depends on spare CPU time, which cannot be reproduced without emulating the processor.
