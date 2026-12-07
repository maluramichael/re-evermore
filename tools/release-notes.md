From power-on out of the southern jungle. This build of re-evermore plays the start of Secret of Evermore from your own ROM (English Europe release): logo and title, name entry, the 1965 prologue, the first map in Omnitopia, the fight against the two guard robots, the escape pod flight, the crash into the jungle and the way from there to the raptors' map.

**New since v0.5.0:**
- The north-east exit of the southern jungle works: the screen fades, the next map loads and the boy and the dog walk in, then you control them again.
- Hold L or R and the dog sniffs for a spot with something to find. Those spots can be searched with B and report what you found (not yet compared with the original).
- The attacks of the plants, the flying creatures and the dog are checked against recordings of the original. The sting of the flying creatures now does damage, and a kill gives the weapon practice.
- Flying creatures are drawn with the original's sprite priority; before, they were always in front of everything.
- In the autopilot window (`-showcase`) + and - change the speed from 1x to 128x and unlimited, and films run fast forwarded.
- The source code is now under the Apache License 2.0.

**Known limits:**
- Walking further north on the new map starts the raptor ambush, which is not built; the village behind it is not built either.
- Level-ups, the message for money drops and the message for a new weapon level are not built.

**Install:** download `re-evermore-setup.exe`, run it, choose your ROM, start re-evermore from the Start menu or desktop shortcut. Per-user install without admin rights; the setup is not signed, so Windows SmartScreen warns on first start.

Fights roll their random numbers with the original formulas but a different sequence: the original's random generator depends on spare CPU time, which cannot be reproduced without emulating the processor.
