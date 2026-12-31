# Thraxx: the whole fight on map 24, and the other boss of that map

Oracle checkpoints 202 to 221, continued from checkpoint 201 of [kaefernest.md](kaefernest.md) (`boss-door`): the step from map 23 onto map 24, the fight against Thraxx up to his last heart hit, the scene after it with the Spider's Claw and Strong Heart, and a visit to Coleoptera, the boss that stands on the same map late in the game.

Next to the checkpoints there are three recordings of every frame in the format `tests/probe_run.h` reads: `run-fight`, `run-victory` and `run-second` ([Files](#files)).

## Two bosses, three spells

The scripts of map 24 cast three spells with command `$AC`, but **Thraxx casts only one of them**. The other two belong to Coleoptera, who is made by the enter script when the flags `$044` (Thraxx is beaten) and `$423` are set and `$486` is not. Her name and hit points are those of the monster lists of the game's guides.

| Spell | Name | Cast by | Strength | Start of the cast (frame, pass) | Checkpoint |
|---|---|---|---|---|---|
| `$00` | Acid Rain | Thraxx, script `$94CF7F` | 50 | 79861 `$1803` and 83047 `$246B` | 210 `thraxx-rain` |
| `$02` | Flash | Coleoptera, script `$94CFDC` | 200 | 92308 `$4652` | 219 `second-spell-02` |
| `$28` | Storm | Coleoptera, script `$94CFB0` | 200 | 90877 `$40C3` | 218 `second-spell-28` |

The targets are always boy and dog. The start is the frame in which the slot of the spell gets its script (`+$14`).

- `$00` and `$28` take one slot for both targets, `$40` bytes, the first one at `$3364` (`$919759`). `$02` and `$16` take the large slots, `$76` bytes from `$3564` (`$919777`), one per target: here `$3564` for the boy and `$35DA` for the dog. The choice is made in `$8CD4C9`.
- `+$28` is the caster (`$3F01`, the body), the targets follow from `+$2E` up to a 0, `+$2A` is the strength. `$91ACF7` makes it from the strength S of the command: `(S + S / 4) * 2 / (targets + 1)`, three quarters of it plus a random part.
- The spells do their damage right after their slot is free again:

| Spell | Slot is free | Damage |
|---|---|---|
| Acid Rain, first | 80168 | 80170: boy 31, dog 33 |
| Acid Rain, second | 83353 | 83355: boy 25, dog 26 |
| Storm | 90981 | 90982: boy 125, dog 126 |
| Flash | 92426 (dog), 92445 (boy) | 92427: dog 128, 92446: boy 127 |

The effect list `$6387` (up to `$64E6`) stays as it is during all three spells, it changes only during the lightning (93734 to 93865). The recorded range goes on behind it with the blend of the background, the target of each row from `$65D1` on and the blended colors: these change during Storm (90915 to 90951) and in the explosions after the victory (86981 to 87028, 87092 to 87137, 87956 to 87979). CGRAM: Storm changes colours 16 to 127 (90917 to 90952), Flash colours 240 to 255 (92391 to 92406) and 224 to 239 (92429 to 92444). Colour 190 changes in most of the fight, also without a spell: it is the one of the damage numbers (`$90D800`). Of the others from 176 to 191 only 177 to 181 change, once in 85949.

## The spell numbers and their routines

The spells that the scripts of map 24 (from `$94CB2A` on) cast, in rising order:

| Spell | Name | Command | Script offset | Routine |
|---|---|---|---|---|
| `$00` | Acid Rain | `$94CF7F` | `$02` | `$9186F0` |
| `$02` | Flash | `$94CFDC` | `$06` | `$918756` |
| `$28` | Storm | `$94CFB0` | `$48` | `$9181C0` |

- The number is a byte offset, not a formula of the ring menu (there Flash is `$1E`): the word at `$C505FD` + spell is the offset in the script table `$9180A6`, and the word there is the effect script in bank `$91`. `$91973E` puts it into the slot, at `+$12` and `+$14`. The word at `$C5062B` + spell points at the name in bank `$C5`, which appears as a message (`$8CC8E4`). These addresses are read from the ROM and the code, not compared with the recording.
- `$AC` (`$8CD4A8`) and `$9E` (`$8CD4B5`) share all of it: caster, spell, strength, then targets up to a 0. `$AC` looks at the dog's HP before it reads them and leaves a dog without HP out of the list. The cast happens also when no target is left.
- With no free slot nothing is cast. The original then reads caster, spell, strength and the list a second time from where the script stands (`$8CD5DF`), so it runs past the 0 into the commands behind it. This is read from the code, no recording has the case, and the engine does not do it.
- The engine reads both commands (`ScriptHost::cast_spell`) and casts the spells that are built (`engine/scene/script_spell.cpp`): Acid Rain, Flash and Storm. Any other one is reported as a gap with its number and the script goes on.

## Acid Rain

One slot of the first list for both targets, script `$9186F0`. It uses the commands of the ring menu's items ([ringmenue.md](ringmenue.md#effect-scripts)) plus `$52` and `$1E` of the formulas. The frames are those of the first cast, the second one has the same distances.

| Frame | Commands | What |
|---|---|---|
| 79861 | `$34` | the slot gets its script, the name of the spell goes into the message queue; the caster does not strike, one pass goes by |
| 79863 | `$52`, `$02` | who can throws the spell back (nobody here); animation `$5E7E` starts, without a picture yet |
| 79864 to 80103 | `$12`, `$2C`, `$20` | palette `$C1F0` in the shared sprite row 2, boy and dog are held, the animation plays at both: a cloud over the head and yellow drops at the feet, until it says it is over. The sounds come from the animation |
| 80104 | `$42`, `$14`, `$36`, `$18` | the glow of a charging weapon pauses, both targets get the palette `$C1F0`, sound `$5A`, a color cycle over 14 colors of that row |
| 80105 to 80165 | `$3E`, `$28` | wait 60 passes |
| 80166 | `$1A`, `$16` | the cycle stops, both get their own palette back |
| 80167 | `$44`, `$1E` | the glow goes on, the damage |
| 80168 | `$2E`, `$22` | the targets are free, the slot is free |

- **Strength** (`$91ACF7`): 50 makes (50 + 12) * 2 / 3 = 41, 31 of it are sure and up to 10 are luck. The first cast has 38, the second 32, the same for both targets.
- **Damage** (`$919C86`): for boy and dog the strength minus their resistance, here 31 and 33. It is entered in 80167 and leaves the hit points in 80170.
- **Row 6 for both:** command `$14` takes the row of the first target, the boy, for all of them. So the dog changes to row 6 as well, also its head in the HUD, one pass after the command: the main loop draws the heads and the figures (`$8FC5B3`) before the effect scripts.
- **Throwing back** (`$919C3E`): a target with bit 4 in `+$14` is let go and the caster takes its place. When exactly two do it, the caster is the only target left. Read from the code, no recording has it.
- **The name** is a pointer into bank `$C5` (`$C50E75`) and stays for 120 passes. The pass that opens or closes the message waits one frame (`$8CC7F9`) and sets its sprites only after that (`$8096BA`).

`attacks_acid_rain_cast_matches_recording` (`tests/test_attacks.cpp`) compares frames 79856 to 80240 with the recording, from the last throw before the cast until the damage numbers are gone: all figures, the slots, the sounds, every sprite, the colors and every pixel where there is a picture. Two things are left out. Colors and picture of the first pass, because the state of 79855 does not show what was on its way to the PPU. And the two text rows in the frame in which the message opens: the original has only set part of the letters by then, the engine sets the text at once.

## Flash

Script `$918756`, the one the formula Flash of the ring menu runs as well ([ringmenue.md](ringmenue.md#the-effect)). What is different is the cast, `$8CD4D6`:

- **A slot per target.** The first free slot of the second list takes the whole list of targets, then every target but the first moves to a slot of its own, as long as there is one. If only one slot is free, all targets stay in it. If the slots run out later, the targets left over get nothing: they stand in the first slot behind a 0, where nobody looks. Read from the code, no recording has it; the ring menu does the same (`$8E895F`).
- **The name once per slot.** With boy and dog as targets "Flash" stands on screen twice in a row, 120 passes each.
- **Strength** (`$91ACF7`, drawn once): 200 makes (200 + 50) * 2 / 3 = 166, 125 of it are sure and up to 41 are luck. Here it is 136 for both.
- **No target**, no cast: the original would send a ball at the target of the cast before, no script on map 24 asks for that.

| Boy, slot `$3564` | Dog, slot `$35DA` | Commands | What |
|---|---|---|---|
| 92308 | 92308 | `$34` | the slot gets its script |
| 92310 | 92310 | `$52`, `$04` | the ball starts at the caster, in a direction by chance that is not the same for both |
| 92311 | 92311 | `$06`, `$12`, `$36`, `$5C` | its palette `$C190`, sound `$98`, it flies, 120 passes at most |
| 92389 | 92371 | `$5C` | it has arrived |
| 92390 | 92372 | `$12`, `$00`, `$4A`, `$3E`, `$20` | palette `$BFF0`, the flash plays at the target for `$12` passes |
| 92408 | 92390 | `$2C`, `$42`, `$14`, `$18` | the target is held and gets the palette `$BFF0` with a color cycle over 14 colors, the flash plays to its end |
| 92426 | 92408 | `$3E`, `$28` | wait 15 passes |
| 92442 | 92423 | `$1A`, `$16` | the cycle stops, the own palette is back |
| 92443 | 92424 | `$44`, `$2E`, `$1E` | the target is free, the damage |
| 92445 | 92426 | `$24` | the slot is free, the ball gives its controller back |
| 92446 | 92427 | | the hit points go down: boy 127, dog 128 |

The brighter background of the ring menu's Flash (`$4A`) goes by the level of the boy's formula, also in this cast. His is 0 here, so there is none.

`attacks_spell_flash_cast_matches_recording` compares frames 92300 to 92560 with the recording, until damage numbers and both messages are gone: all figures, the slots, the sounds, every sprite, the colors and every pixel where there is a picture (up to 92549, then one every 60 frames). Left out is the same as for Acid Rain.

## Storm

One slot of the first list for both targets, script `$9181C0`. It is the shortest of the three: the animation `$5E82` does nearly everything, also the sound and the flash of the background.

| Frame | Commands | What |
|---|---|---|
| 90877 | `$34` | the slot gets its script |
| 90879 | `$52`, `$02` | who can throws the spell back (nobody here); animation `$5E82` starts, without a picture yet |
| 90880 to 90979 | `$12`, `$2C`, `$20` | palette `$C570` in the shared sprite row 2, boy and dog are held, the animation plays at both |
| 90980 | `$2E`, `$1E` | the targets are free, the damage |
| 90981 | `$22` | the slot is free |
| 90982 | | the hit points go down: boy 125, dog 126 |

The animation:

| Frame | What |
|---|---|
| 90880 to 90912 | a cloud grows over each target in three pictures of 7 passes each, then it stands |
| 90913, 90915 | the first lightning, at 90915 with sound `$57` and the background white |
| 90926, 90928 | the second one, the same |
| 90936, 90939 | the third one, the same |
| 90947 to 90979 | the cloud alone, then it shrinks the way it came |

- **The flash** is animation command `$3E` (`$908AAC`), the same blend as effect command `$1C` (`$90D42B`): rows 1 to 7 of the background go toward the 16 colors at `$90C870`, which are all white, starting at amount `$E0` and back to 0 in steps of `$1C`. That is nine passes; the next lightning starts it again.
- **Strength**: like Flash 125 sure and up to 41 by luck, here 134 for both.
- **The effect list** `$6387` stays as it is. No lightning of this spell is a bolt of command `$B5`, it is part of the picture.

`attacks_storm_cast_matches_recording` compares frames 90870 to 91120 with the recording, until the message and the damage numbers are gone: all figures, the slots, the sounds, every sprite, the colors and every pixel where there is a picture. Left out is the same as for Acid Rain.

## Coleoptera's colors

Map 24 has two sets of seven palette families for the background. The boss is drawn with row 3: red for Thraxx, blue-green for Coleoptera. Her enter script writes 7 to `$2437` (at `$94D701`), the number of families to leave out. The palette pass (`$90CBB8`) compares it with `$0F8C`, which holds what is loaded, and loads up to seven families from there on (`$90D043`). The map loader sets both to 0 (`$909083`). The enter scripts of other maps use the same word.

## Pokes

`pokes.csv` in `oracle/` lists all of them, the one of a run those of its frames, as `frame,address,value` (hexadecimal, a word of WRAM, written at the end of that frame). A test that plays a run has to repeat them.

| Frame | What | Why |
|---|---|---|
| 76672 | HP and maximum HP of boy and dog = 999 (`$4EB3`, `$0A35`, `$4F61`, `$0A7F`) | the boy has 48 HP, the heart needs 16 hits here |
| 82403 | the same | the dog reaches a new level, the game sets both values anew (54) |
| 89589 | flag `$423` (`$22DC` bit 3) | brings Coleoptera, on map 23 before the way back in |
| 89754 | HP and maximum HP = 999 | the map change worked them out again |

The HUD does not follow a poke, it keeps the old numbers until the game itself changes HP: up to checkpoint 208 it shows 239/250.

Attack, defence, the random numbers and the HP of the bosses are as the game makes them. Checkpoint 201 itself was reached with the pokes of [kaefernest.md](kaefernest.md#pokes).

## Checkpoints

Positions are map pixels, frames are PAL (50 per second), "pass" is the main loop counter `$0B19` at the end of the frame.

| No. | Name | Frame | Pass | On screen |
|---|---|---|---|---|
| 202 | `thraxx-entry` | 76671 | `$0B95` | map 24 from the south, the boy at (184, 456) (map 24 from frame 76542) |
| 203 | `thraxx-fight` | 77549 | `$0F03` | the scene at the start is over (from frame 76678), control again at (193, 301) |
| 204 | `thraxx-larvae` | 77569 | `$0F16` | the first four larvae |
| 205 | `thraxx-left-arm` | 77601 | `$0F36` | the arm on the left strikes |
| 206 | `thraxx-right-arm` | 77609 | `$0F3E` | the arm on the right strikes |
| 207 | `thraxx-open` | 77740 | `$0FBF` | third hit on the ribs, the heart is bare |
| 208 | `thraxx-throw` | 77871 | `$1042` | the boy is thrown back after his first hit on the heart |
| 209 | `thraxx-stamp` | 78226 | `$11A4` | Thraxx stamps |
| 210 | `thraxx-rain` | 79905 | `$182E` | Acid Rain, the clouds over boy and dog |
| 211 | `thraxx-dead` | 85948 | `$2FBB` | the body has 0 HP, the boy reaches a new level |
| 212 | `thraxx-burst` | 86761 | `$329C` | the explosions |
| 213 | `thraxx-claw` | 87606 | `$3515` | "Received a Spider's Claw" |
| 214 | `thraxx-over` | 87870 | `$35CF` | the scene is over, the cocoon hangs in the middle |
| 215 | `strong-heart` | 89213 | `$3AEC` | Strong Heart has talked, given 10 Wax and 10 Oil and is gone |
| 216 | `second-entry` | 89753 | `$3C5F` | map 24 again, now with Coleoptera |
| 217 | `second-fight` | 90629 | `$3FCB` | control at (193, 301) |
| 218 | `second-spell-28` | 90936 | `$40FB` | Storm |
| 219 | `second-spell-02` | 92367 | `$468C` | Flash |
| 220 | `second-lightning` | 93753 | `$4BF2` | the lightning at the boy |
| 221 | `second-over` | 94253 | `$4DB4` | nothing runs any more; the fight is not won here |

Songs: 2 in both fights, then 40 (from 86273), 26 (87168), 61 (87486, the claw) and 18 (87764).

The buttons are not a fixed list, the oracle reads them off the game: go to the place in front of the ribs, about (192, 211), and press B upwards. The buttons of every frame are the column `held` of `trace.csv`.

## The figures

| Block | Type | Character record | Control type | HP | Part |
|---|---|---|---|---|---|
| `$3DE5` | `$10` | `$8ED9BC` | 8 | 250 | the arm on the left, (152, 112) |
| `$3E73` | `$11` | `$8EDA06` | 8 | 250 | the arm on the right, (232, 112) |
| `$3F01` | `$14` | `$8ED894` | 2 | 600 | the body with the heart, (192, 152) |
| from `$3F8F` | `$1C` | `$8ED6D8` | 0 | 30 | larvae |

Control type 8 is the one of the plant in the jungle (`$8FD6A5`): it stands and strikes, `+$78` is 7 meanwhile. Coleoptera has the same three blocks with types `$85` (2250 HP), `$86` (2500) and `$84` (6000), and no larvae.

## How the fight goes

The script variables are words from `$2834` on. The loop `$94D7F0` makes one round in 60 passes.

- **Larvae** (`$94CC20`). `+$29` counts them. With fewer than two alive the loop fills the empty ones of four places (pointers `+$21` to `+$27`), each larva starts at one of eight spots by chance. This happens in frames 77562, 79327, 81339, 82455, 84406 and 85518. Each gives 4 of the money, Thraxx himself 750.
- **Ribs** (`$94D0D3`). B in front of them counts in `+$2D` and takes 3, 4 and 5 HP. The third hit opens them (`$94CE92`) for 120 passes, then `+$1F` goes up by one and they close (`$94CE9E`). With `+$1F` at 4 they do not close any more: here they stay open from 80578 on. They also open for the time of a stamp and of a throw.
- **Heart** (`$94CCCA`). The weapon hits the body itself, the script adds damage: `+$2F` counts the hits, the extra is `+$2F * ((random & 9) + 1)`, so 1, 2, 9 or 10 times the count. After 21 passes Thraxx stamps without damage (`$94CEC8`), 36 passes later he throws the boy back in seven steps (`+$09` counts them, `$94CD88`), at the end of it the boy loses 5 HP.
- **Attack** (`$94CF3B`), when `+$31` is above 25, so every 26 rounds: bit 2 of `$2834` clear is a stamp (5 HP for boy and dog) and sets the bit, bit 2 set is Acid Rain and clears it.
- **Victory** (`$94D45F`). Flag `$044` is set, boy and dog walk to their places, `$94D24E` makes the explosions, then comes the Spider's Claw. The four larvae that are left die in 86086, 86229 (two) and 87035: `$94D87A` takes 15000 HP from each with script command `$93` (`$8CE887`). That is the damage of `$92` without number, reaction and any question about the state of the figure; a figure without HP is left alone.

Coleoptera (`$94D8EA`) attacks every 18 rounds with `$94CF8E`, which goes round by three bits of `$2834`: bit 2 Storm, bit 3 Flash, bit 4 a lightning drawn by script command `$B5` (from the body, two for the boy, then two for the dog if it is alive, 70 HP each). Her ribs open for 20 passes in every round.

**Where to stand.** The heart can only be reached from inside the open ribs, at y about 164, nearly all hits of the recording are from there. When the ribs close around the boy he is shut in at y about 196; B at the triggers beside him opens them again.

**Compared with the recording** (`tests/test_attacks.cpp`): `attacks_thraxx_fight_matches_recording` runs from frame 77569 to the last hit on the heart in 85948, `attacks_thraxx_victory_matches_recording` from 85955 to 87840, shortly before the boy is under control again. All figures, sounds, sprites, colors and pictures are equal in 9885 passes. Seven passes are left out, the cases say which and why. The comparison found two errors of the engine: a script that starts in a resumed state took the place of the first one in the script list, so the boss loop stood still, and a beaten monster left the chain only after the pass, where the original takes it out in its own turn (`$9083F2`), so the next figure bumped into it once more.

Not compared: the entry before 77569, frames 85948 to 85955, everything after 87840 (the dog then picks its idle animation 4 passes later: a random draw that depends on how many frames the original lost before), and the run of the autopilot itself, which plays with other keys and other random numbers.

## Where each attack is

| Attack | Frames |
|---|---|
| The arm on the left strikes (`+$78` from 0 to 7) | 77594, 77699, 78522, 79145, 79402, 80373, 80646, 80977, 81383, 81910, 82730, 83809, 83890, 84401, 84847, 84936, 85188, 85273, 85572, 85751 |
| The arm on the right strikes | 77589, 77667, 78512, 78687, 79153, 80370, 80986, 81404, 81647, 81913, 82088, 82742, 83827, 84405, 84842, 84964, 85216, 85580, 85759, 85938 |
| Stamp, damage one frame later | 78215 (`$1199`), 81400 (`$1E01`), 84584 (`$2A69`) |
| Acid Rain, spell `$00` | 79861 (`$1803`), 83047 (`$246B`) |
| The throw starts (`+$09` is 1), 5 HP about 42 frames later | 77857, 78039, 78823, 78851, 79600, 79841, 80699, 81124, 81692, 82284, 82911, 83955, 84590, 84992, 85340 |
| A larva dies | 78195 (block `$40AB`, gone in 78235), 78385, 79279, 80296, 80886, 81337, 81575, 82109, 82403, 82468, 84295, 84351, 84500, 84775, 85510 (two) |
| Hits on the heart | 77800, 77982, 78765, 78799, 79543, 79784, 80642, 81067, 81635, 82227, 82854, 83898, 84533, 84935, 85283, 85948 |
| Storm, spell `$28` | 90877 (`$40C3`) |
| Flash, spell `$02` | 92308 (`$4652`) |
| Lightning, command `$B5` | 93734 (`$4BE1`, boy 70 HP), 93756 (dog 70 HP) |

The frames are those at whose end the value stands in WRAM. The boy's HP goes down in frame 85948 from 903 to 57 and the dog's from 907 to 63: that is a new level, not a hit. The same goes for the dog in frame 82403.

## Tile animations (command `$62`)

`$4FE6` (picture), `$5018` (timer) and `$504A` (changes left, `$FF` endless) are lists with one byte per animation. `$507D` holds the start of each group. Map 24 has four groups, `$62` (`$90A2A7`) starts a whole group.

The command has the number of the group as a byte and two words. The first word is the start: `$FF` goes on from the picture that stands there, 0 and 1 begin with the first picture, n with picture n - 1. The second word is the end: below the number of pictures it stops at that picture, `$FF` runs on without an end, from `$0100` on its low byte is the number of changes. Map 24 only uses the start `$FF` and a picture as the end. The passes after the command do the changes, at most ten each, so a group of 22 needs at least three (`$90A1B9`).

The groups:

| Group | Bytes | Pictures | What |
|---|---|---|---|
| 0 | 0 to 4 | 4 and 5 | runs by itself all the time |
| 1 | 5 to 26 | 2 | the ribs: picture 1 closed, 0 open |
| 2 | 27 to 37 | 2 | to picture 1 at the start of a stamp, a throw or the lightning, back to 0 at its end |
| 3 | 38 to 41 | 6 | from picture 0 to 5 in the same time, then back to 0 |

When larvae are made, and in Coleoptera's Storm and Flash, the scripts set groups 1 to 3 there and back within one pass: nothing of it is seen.

Changes to compare with, all in `run-fight`: group 1 opens in 77736 (byte 5 is done in 77754) and closes in 77855 (done in 77875), and again for the stamp in 78215 and 78314; group 2 starts in 77821 and 78215 (done in 78220) and goes back in 78314; group 3 starts in 77821 and 78215 and goes back in 78314, in the stamp its pictures change in 78250, 78252, 78254, 78262 and 78264. The case `field_tile_animation_by_number_matches_recording` (`tests/test_field.cpp`) compares them.

## Files

Everything lies in `.local/fight/thraxx/` and stays local:

| Folder | Content |
|---|---|
| `oracle/` | the checkpoint folders 201 (copied) and 202 to 221 ([ablageformat.md](ablageformat.md)), `trace.csv`, `hits.csv` and `pokes.csv` of the oracle |
| `run-fight/` | every frame from 76499 to 86000: the step onto map 24, the start, the whole fight |
| `run-victory/` | every frame from 85949 to 89213: explosions, claw, Strong Heart |
| `run-second/` | every frame from 89754 to 94253: Coleoptera with Storm, Flash and the lightning |

The files of a run are those of [treibsand.md](treibsand.md#files), with `oam.bin` and `pokes.csv`. All figure blocks (`$3DE5` to `$50A6`, which includes the three lists of the tile animations), the spell slots (`$3364` to `$3913`), the effect list and the script variables are in the common ranges: `Recording::load(dir)` of `tests/probe_run.h` needs no extra range. The random state before the figures is in `figures.txt`, how far the path search got in `search.txt`.

States (`state_<frame>_*`, WRAM, VRAM, CGRAM, OAM) are there for every checkpoint of a run except its first, and shortly before each big attack: 78210 (stamp), 79855 (Acid Rain), 90870 (Storm), 92300 (Flash), 93728 (lightning), and 85955, where every pass takes one frame again after the last hit. Pictures (`shot_<frame>.rgb`) of every frame are there for 78210 to 78329, 79855 to 80154, 90870 to 91169, 92300 to 92549 and 93728 to 93927, otherwise one every 60 frames.

## Recording again

The steps are the section "Slice part 7" in `tools/mesen/slice_oracle.lua` of `secret-of-evermore-re`, they run with `SOE_FLASH=1`. In that folder, with ROM and Mesen as in [orakel-starten.md](orakel-starten.md):

1. Copy the folder `201-boss-door` from `.local/fight/bugmuck/oracle` to `.local/fight/thraxx/oracle`.
2. The checkpoints (about five minutes):

```
$env:SOE_FLASH = "1"
uv run python -m soe.slice --from 201 --out <re-evermore>/.local/fight/thraxx/oracle --timeout 1500
```

3. Every frame (about five minutes together). `death_probe.py` repeats the pokes from `oracle/pokes.csv`:

```
$thraxx = "<re-evermore>/.local/fight/thraxx"
$probe = "<re-evermore>/tools/oracle/death_probe.py"
uv run python $probe $thraxx/run-fight $thraxx/oracle 201-boss-door 86000 DTH_REPLAY=86000 DTH_OAM=1 DTH_STATE=76671,77549,77569,77601,77609,77740,77871,78210,78226,79855,79905,85948 DTH_SHOT=78210-78329/1,79855-80154/1,76500-86000/60
uv run python $probe $thraxx/run-victory $thraxx/oracle 211-thraxx-dead 89213 DTH_REPLAY=89213 DTH_OAM=1 DTH_STATE=85948,85955,86761,87606,87870,89213 DTH_SHOT=85960-89213/60
uv run python $probe $thraxx/run-second $thraxx/oracle 216-second-entry 94253 DTH_REPLAY=94253 DTH_OAM=1 DTH_STATE=90629,90870,90936,92300,92367,93728,93753,94253 DTH_SHOT=90870-91169/1,92300-92549/1,93728-93927/1,89760-94253/60
```

Two runs of each step gave the same files byte for byte (`diff -r`), the states of the runs are byte for byte those of the checkpoints.
