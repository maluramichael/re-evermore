The first fight is playable. This build of re-evermore plays the whole opening of Secret of Evermore from your own ROM (English Europe release) up to the victory over the two guard robots.

**New since v0.1.0:**
- The dog follows, triggers and event scripts run on the playable map.
- The first fight: the guard robots move and shoot on their own, bazooka and melee hits, damage numbers, defeat and reward.
- The ring menu with the target selection and the status pages.
- "Skip the intro" setting, save slots, fast forward, jump to any frame (`-goto`, `-load`), launcher tabs for every setting.
- Sound now runs on the same clock as the game, so it stays in sync after skipping or loading.

**Known limit:** after the victory scene the game stops responding (a script command that is not built yet). Load a save slot or restart the scene (F8). The jet and the jungle come next.

**Install:** download `re-evermore-setup.exe`, run it, choose your ROM, start re-evermore from the Start menu or desktop shortcut. Per-user install without admin rights; the setup is not signed, so Windows SmartScreen warns on first start.

Fights roll their random numbers with the original formulas but a different sequence: the original's random generator depends on spare CPU time, which cannot be reproduced without emulating the processor.
