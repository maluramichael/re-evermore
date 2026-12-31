# The bug mazes: a tar skull defeated, Flash cast once, up to the boss door

Oracle checkpoints 150 to 201 of a second walk, recorded from the save state of checkpoint 149 (`alchemie-b`, inside the alchemy lesson). It differs from [dorf.md](dorf.md) and [treibsand.md](treibsand.md) in one button: the lesson leaves the formula Flash in the ring. From checkpoint 188 on it goes further than they do: over the quicksand of map 89 to the tar pits (map 103), where the boy defeats a tar skull, picks up one Wax and two Oil and casts Flash, and through the hive (maps 22 and 23) to the door of the boss.

Next to the checkpoints there are two recordings of every frame in the format `tests/probe_run.h` reads: the fight with the tar skull and the cast of Flash ([Files](#files)).

## Flash stays in the ring

After the lesson the boy knows Flash (`$2259` bit 7), but in the older recordings the second B of the lesson takes it out of the ring again, so the alchemy ring is empty (low byte of `$0ADA` is `$FF`). With `SOE_FLASH=1` the oracle leaves out that B: the low byte of `$0ADA` stays `$1E`, and Flash is offered.

Up to the shop the frames are the same as in the older recordings, then the random numbers differ. The shopkeeper wanders another way, so the boy leaves on the other side of the table. The part of [treibsand.md](treibsand.md) that shows an enemy being made again is left out here, there is no checkpoint `east-back`.

## Pokes

The boy has 30 HP and the first bone, an enemy here takes up to 17 per hit. So this walk is not played clean: the oracle writes into WRAM

- 250 HP and 250 maximum HP for boy and dog (`$0A35`, `$4EB3`, `$0A7F`, `$4F61`),
- 40 as the boy's attack (`$0A3F`, 17 at level 1, 19 at level 2),

right after checkpoint 188, on entering maps 103, 22 and 23, after checkpoint 190 and after checkpoint 198. It has to come again because a map change and a new level work these values out from the level. No poke lies inside the two recordings of every frame.

## Checkpoints

"Buttons" are the ones since the checkpoint before. Positions are map pixels, frames are PAL (50 per second), "pass" is the main loop counter `$0B19` at the end of the frame. Checkpoints 150 to 188 are the steps of [dorf.md](dorf.md) and [treibsand.md](treibsand.md) with other frame numbers.

| No. | Name | Frame | Pass | On screen | Buttons |
|---|---|---|---|---|---|
| 188 | `east-89` | 62721 | `$D7D9` | map 89 from the west, the boy at (56, 272) | as in treibsand.md, without the way back to spawner 1 |
| 189 | `tar-pits` | 65649 | `$E2C9` | map 103 from the north west, the boy at (88, 56) | over five strips of quicksand to the exit in the south of map 89 (map 103 from frame 65453) |
| 190 | `skull-defeated` | 67184 | `$E8C7` | "Boy reaches level 2", the tar skull at (104, 424) is gone | to (150, 424), B to the left every 60 frames until it is dead (frame 67124) |
| 191 | `wax` | 67447 | `$E9CC` | "Found some Wax" | to (176, 344), B to the right |
| 192 | `oil` | 67885 | `$EB80` | "Found some Oil" | to (88, 592), B downwards |
| 193 | `oil-2` | 68703 | `$EEAE` | "Found some Oil", the second | to (328, 856), B upwards |
| 194 | `flash-before` | 68901 | `$EF73` | the boy at (262, 730), a tar skull at (360, 680) out of its reach | to (264, 728) |
| 195 | `flash-ring` | 69026 | `$EF75` | the alchemy ring, "Flash x1" | Y, Down |
| 196 | `flash-target` | 69140 | `$EF75` | choice of the target, "Tar Skull" | B, Right |
| 197 | `flash-bright` | 69234 | `$EFD1` | the white ball at the head of the tar skull | B |
| 198 | `flash-over` | 69544 | `$F107` | the effect is gone, the tar skull has 30 of 50 HP left | none |
| 199 | `hive` | 71338 | `$F7DB` | map 22 from the south, the boy at (400, 1304) | through map 103 to the exit at (976, 970) (map 22 from frame 71216) |
| 200 | `hive-2` | 73654 | `$00D3` | map 23 from the south, the boy at (224, 680) | over the bridges of map 22 to the exit at (416, 124) (map 23 from frame 73556) |
| 201 | `boss-door` | 76498 | `$0B3F` | map 23, the boy at (234, 101) in front of the way out to map 24 | up the hive, twice over the bone bridges outside (map 103) |

On the way the oracle swings at every enemy in reach, with B in the direction of the enemy, at most once in 60 frames. What a maggot leaves behind lies in the way (0 HP, bit 6 in `+$68`) until B in front of it picks it up. Songs: 55 on map 89, 10 on maps 103, 22 and 23.

## The fight with enemy type `$0A`

Type `$0A` is the tar skull, a long neck of bones with a skull in the tar. Its character record is `$8ED4D2`: 50 HP, control type `$0E`; its defeat gave 22 experience and 17 talons. It stands in the tar at (104, 424) and never leaves its place, only the head comes over.

It is the figure in block `$3DE5`. "Attack" is `+$78` = 7, "standing" is `+$78` = 0.

| Frame | Pass | What happens |
|---|---|---|
| 65851 | `$E393` | it comes into view: slot `$58AF`, 50 HP, standing |
| 66014 | `$E436` | first attack, turned to the boy (`+$22` from `$D8` to `$D4`), until frame 66169; the dog is hit (66115, 11) |
| 66170 | `$E4D2` | hit: 48 HP, standing |
| 66290 | `$E54A` | second attack; the boy is hit (66302, 13) |
| 66346 | `$E582` | hit: 38 HP, standing |
| 66530 | `$E63A` | third attack; dog (66547, 17; 66833, 10; 66970, 11) and boy (66858, 13) are hit |
| 66972 | `$E7F4` | hit: 6 HP, standing |
| 67069 | `$E855` | fourth attack; the boy is hit (67089, 9) |
| 67124 | `$E88C` | hit: 0 HP, the boy reaches level 2 |
| 67155 | `$E8AA` | the figure is gone, the slot at `$58AF` is free |

The boy is also hit in frame 66488 (13), while the tar skull stands. `hits.csv` does not say who hits, maggots are near too, so the hits above are listed by time only.

The behaviour of control type `$0E`, read in `$8FD6BF`: the figure stands. In a pass in which its charge (`+$2E`) is at least `$0400` it draws a random byte. When that is below `+$15` of the record (4 of 256) and the controlled character (`$0F44`) is less than `+$13` (70) pixels away on both axes, it turns to the character (`$80ADEF`) and attacks (`$8FDBC7`). Otherwise it starts its walking action (`$90824B`), in which it stays where it is. The rest is in [kampf.md](kampf.md#the-tar-skull-control-type-0e).

Bit 0 in `+$07` of the record gives the figure a slot of its own when it comes into view (`$8FC458`): the first free of ten at `$58AF`, `$82` bytes each, right before the spawners at `$5DC3`. `$8FC4E9` clears it, its word `+$00` is then the address of the figure, and `+$86` of the figure the address of the slot. With all ten taken the figure is not shown.

`hits.csv` of the oracle lists a hit of 163 on the boy in frame 67124 and one of 205 on the dog in frame 68389. These are new levels, not hits: the game works out the maximum HP anew and that ends the poke.

## Flash

Flash takes one Wax and two Oil. The counters are bytes at `$22FF` plus the number of the ingredient: 0 Wax, 1 Water, 3 Roots, 4 Oil.

| Frame | Pass | What happens |
|---|---|---|
| 69140 | `$EF75` | the target is marked; the main loop stands still while the ring is open |
| 69142 | `$EF75` | B: the ring closes, one Wax and two Oil are taken off |
| 69176 | | the ball of fire starts at the boy and flies a bow to the tar skull |
| 69210 to 69224 | | `$0B4E` runs from `$0F00` down to 0 |
| 69223 | | the ball becomes a white explosion, gone after about 17 frames |
| 69233 | | the brightest picture (mean grey 43.7; checkpoint `flash-bright` is the frame after it, equally bright but for the water) |
| 69247 to 69276 | | the tar skull flickers yellow and red: colours 161 to 174 of CGRAM change every five frames |
| 69278 | `$EFFD` | the tar skull loses 20 HP: 50 to 30 |
| 69294 to 69401 | | the number 20 is on screen |

**The effect list `$6387` is not used by Flash.** Its 8 slots, still filled from earlier shots, and the ring pointer `$0EC4` keep the same value in every frame of `run-flash/`. The cast lives in the second kind of alchemy slot, the first one at `$3564`. The code behind it is in [ringmenue.md](ringmenue.md#casting-a-formula), and `attacks_flash_cast_matches_recording` compares the whole cast with this recording:

| Address | Value in the recording |
|---|---|
| `$3578` | place in the script of the cast (`$8756` at the start), moves on from frame 69175 to 69177 (the ball starts), in 69222 and 69223 (explosion), from 69241 on (flicker) and is 0 from frame 69277: the cast is over |
| `$3588` | counts from `$11` down to 0 from frame 69223 on, the length of the explosion |
| `$358C`, `$3592` | caster (`$4E89`, the boy) and target (`$41C7`, the tar skull) |
| `$35A4`, `$35A6`, `$35A8`, `$35AA` | speed of the ball, how far it is off its way, its direction, the direction to the target |
| `$35AC`, `$35AE` | its place: from (262, 730) to (353, 673) |
| `$35B8` | counts down from `$0078` while it flies, at 0 it is lost |

## The way

- **Quicksand (map 89).** The strip around a hole opens it (scripts at `$949CD8` and following): the current pulls for about 180 passes, then the hole closes again. On the sand itself (`$94A3FB` and following) the figure sinks after 25 passes in the same zone and is put down elsewhere. So the oracle steps onto the strip, waits 280 frames and walks straight across, 32 pixels.
- **Map 22.** Its bridges break when the boy steps on their zones (`$94C19C` to `$94C416`). The way chosen here touches only the zone from (576, 224) to (640, 240), that bridge breaks behind him.
- **Map 23.** From the south entry up the middle to the upper floor, out at the left (40, 250), over the bone bridge on map 103, in again on the middle floor, across it and out at the right (424, 400), over the next bridge, in on the lowest floor and up its left column to (232, 100). The bridge at the upper right is a dead end. The recording ends in front of the exit, the boss is on map 24.

## Files

Everything lies in `.local/fight/bugmuck/` and stays local:

| Folder | Content |
|---|---|
| `oracle/` | the checkpoint folders 149 (copied) and 150 to 201 with picture, VRAM, CGRAM, OAM, WRAM, APU and save state ([ablageformat.md](ablageformat.md)), `trace.csv` and `hits.csv` of the oracle |
| `run-fight/` | every frame from 65650 to 67184: the whole fight with the tar skull |
| `run-flash/` | every frame from 68902 to 69544: ring, target, cast; pictures of frames 69141 to 69340 as `shot_<frame>.rgb` |

The files of a run are those of [treibsand.md](treibsand.md#files), `figures.txt` (random state before the figures of every pass) and `search.txt` (how far the path search got) included, and `oam.bin`: per frame a u32 with the frame number and the `$220` bytes of OAM. `frames.bin` has the slots at `$58AF` and the spawners as an extra range: load it with `FightFrames::load(path, {{0x1400, 0x147F}, {0x58AF, 0x6186}})`. The hit points of a figure are `+$2A` of its block, the ingredients and the effect list `$6387` are in the common ranges.

The states are `state_67184_*` in `run-fight/` and in `run-flash/` `state_69026_*` (ring), `state_69140_*` (before the cast), `state_69233_*` (brightest frame), `state_69234_*` and `state_69544_*` (after it), each with WRAM, VRAM, CGRAM and OAM. Those of the frames 67184, 69026, 69140, 69234 and 69544 are byte for byte the ones of checkpoints 190, 195, 196, 197 and 198.

## Recording again

The steps are the section "Slice part 6" in `tools/mesen/slice_oracle.lua` of `secret-of-evermore-re`, they run with `SOE_FLASH=1`. In that folder, with ROM and Mesen as in [orakel-starten.md](orakel-starten.md):

1. Copy the folder `149-alchemie-b` from `.local/fight/village/oracle` to `.local/fight/bugmuck/oracle`.
2. The checkpoints (about nine minutes):

```
$env:SOE_FLASH = "1"
uv run python -m soe.slice boss-door --from 149 --out <re-evermore>/.local/fight/bugmuck/oracle --timeout 1500
```

3. Every frame of the fight and of the cast (about one minute together):

```
$bugmuck = "<re-evermore>/.local/fight/bugmuck"
uv run python <re-evermore>/tools/oracle/death_probe.py $bugmuck/run-fight $bugmuck/oracle 189-tar-pits 67184 DTH_REPLAY=67184 DTH_STATE=67184 DTH_OAM=1 DTH_EXTRA=58AF-6186 DTH_SHOT=67100-67184/4
uv run python <re-evermore>/tools/oracle/death_probe.py $bugmuck/run-flash $bugmuck/oracle 194-flash-before 69544 DTH_REPLAY=69544 DTH_STATE=69026,69140,69233,69234,69544 DTH_OAM=1 DTH_EXTRA=58AF-6186 DTH_SHOT=69141-69340/1
```

Two runs of each step gave the same files byte for byte (`diff -r`, `mesen.log` included).
