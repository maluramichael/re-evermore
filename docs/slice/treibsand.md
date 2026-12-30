# East of the village: maps 91 and 89, enemies that come back

Oracle checkpoints 186 to 189, recorded from the save state of checkpoint 185 (`item-used`, the Petal in the jungle south of the village, [dorf.md](dorf.md)). The boy walks back north through the village (map 37) and out of its east gate onto map 91, defeats one enemy, walks away until another enemy is taken out of sight and back until it is made again, and goes on to map 89. Map 91 is the first map whose enter script uses the script command `$C2`: it sets up spawners, places that make enemies again. The engine builds them in `engine/scene/actors_spawner.cpp`; the test `attacks_east_spawners_match_recording` compares every pass on map 91 with the recording.

Next to the checkpoints there is a recording of every frame from 59211 (the frame after checkpoint 185) to 61800, in the format `tests/probe_run.h` reads, with the spawner list as an extra range ([Files](#files)).

## Checkpoints

"Buttons" are the ones since the checkpoint before. Positions are map pixels, frames are PAL (50 per second), "pass" is the main loop counter `$0B19` at the end of the frame. The boy has 30 of 30 HP at all four.

| No. | Name | Frame | Pass | On screen | Buttons |
|---|---|---|---|---|---|
| 186 | `east` | 59856 | `$CD28` | map 91 from the west, the boy at (56, 440), a flower below him | Up out of the jungle into the village (map 37 from frame 59256), up to y 806, right through the east gate (map 91 from frame 59662) |
| 187 | `east-kill` | 60520 | `$CFC0` | in the clearing south west, the figure of spawner 6 defeated (frame 60460) | to (120, 480), B at the flower below until it is defeated, along (152, 568) into the clearing, B at the figure of spawner 6 |
| 188 | `east-back` | 61126 | `$D21E` | the figure of spawner 1 is made again (frame 61096), just outside the left edge of the picture; a flying insect at the left | back out of the clearing and east along y 456 until the figure of spawner 1 is out of sight (frame 60847), back west to x 392 |
| 189 | `east-89` | 61779 | `$D42B` | map 89 from the west, the boy at (56, 272) | along y 456 to x 696, up to y 248, right through the exit at x 848 (map 89 from frame 61574) |

The flower below the entry and the one at (280, 472) are placed by the enter script itself, not by a spawner: the flower at the entry is in the way into the clearing, so the boy defeats it too. Songs: 6 in the village, 9 on map 91, 55 on map 89.

## Spawners

`$C2` (`$8CE0C4`) reads a type byte, takes the figure's script from the table `$8EB55A`, sets the flags to `$8000` and goes on at `$8CE102` in the code of `$3C`: x and y in tiles of 8 pixels, then with bit 15 of the flags `$8FDE42` instead of a figure. `$3C` and `$A2` make a spawner in the same way when bit 15 is set in their flags. `$0341` (the last figure made) stays as it is.

`$8FDE42` writes one entry of the spawner list, 60 entries of 16 bytes from `$5DC3`, at the pointer `$0EC2` and moves the pointer on. When the list is full it only leaves a note for the debug screen (`$8CC8E4`). `$8FDEBE` empties the list on a map change: `+$0C` of all entries 0, `$2431` = 600, `$2433` = 1. A script can set these two before `$C2`. The enter script of map 91 fills 14 of them in frame 59700. Read in `$8FDD65` and `$8FDEEB` and checked against the recording:

| Offset | Content |
|---|---|
| `+$00` | the figure's script; `$D5FA` for entries 0 to 9 (18 HP, flowers), `$D2CC` for 10 to 13 (30 HP, flying insects; the kinds are read off the pictures) |
| `+$02`, `+$04` | place, x and y in map pixels |
| `+$06` | flags for the new figure: those of the command without bit 15, passed on without bit 8 |
| `+$08` | waiting time before the next figure |
| `+$0A` | base of the waiting time, from `$2431`: `$0258` (600) in all 14 |
| `+$0C` | figures still to make, from `$2433`: 1 for entries 0 to 9, 2 for 10 to 13 |
| `+$0E` | copied to `+$40` (leash) of the new figure: `$23DD`, or `+$17` of the figure's type when that is negative; 0, or `$C8` for 10 to 13 |

- **Making a figure** (`$8FDD65`, called from the figure chain `$8FAF5F`): every pass looks at 10 entries in a ring, the pointer is `$0EC0`. An entry with `+$0C` = 0 is skipped. A running waiting time is lowered by `$6183`, the number of passes of the last lap through all 60 entries, so by about one per pass. Then the figure limits: `$1072` below `$1078` and `$1076` below `$2435`, which the map loader sets to 21 (`$908EE7`). The place must lie in the ring between 48 pixels outside and 16 pixels outside the picture: relative to the camera (`$59`, `$5B`) both coordinates in -48 to 303, and at least one of them outside -16 to 271. So a figure is never made in view, it appears at the edge. Then `+$0C` goes down by one, the waiting time becomes `(4 * ((rng & $7F) * w >> 8) + w) / 2` with `w = +$0A` (the carry of the second shift goes into the addition; measured 318 to 884), and `$8FB045` makes the figure with the entry's address in its `+$8C`. The pass ends there: one figure per pass at most.
- **Out of sight** (`$8FDEEB`, from the sight check `$8FC3A4`): a figure with `+$8C` set goes back to its entry, `+$08` = 0 and `+$0C` up by one, and is removed (`$8FB2CF`). With the waiting time 0 it is made again as soon as its place is in the ring. Spawner 1 (at (232, 360)): made in frame 60013, out of sight in 60847 (boy at (467, 454)), made again in 61096 (boy at (346, 445)), out of sight again in 61203.
- **Defeated:** nothing changes in the entry. Spawner 6 (at (280, 584)) made its figure in frame 59778 (`+$08` = 650, `+$0C` = 0); after its defeat in frame 60460 the entry stays like that until the map is left. A defeated figure does not come back during this visit. Whether the enter script makes it again on the next visit was not recorded (assumption: yes, because `$C2` writes the entry anew).
- **Leaving the map:** in frame 61574 (map 89 loaded) `+$0C` of every entry is 0.
- `hits.csv` of the oracle lists the figures taken out of sight as hits with the HP going to 0 (frames 60022, 60797, 60847, 61048, 61088, 61203, 61288, 61299, 61463, 61514). They are removals, not hits. The real hits: the flower (59927 and 59949), the figure of spawner 6 (60224 and 60460) and the dog (61381, 10 HP).

## A figure that only stands: control type 2

The enter script of map 89 places a figure with the character record `$BDB2` at (520, 320), in block `$45A9`. Its control type (`+$03` of the record) is 2: the table `$8FCB75` leads to `$8FD714`, a single jump to `$90828E`, which starts the standing animation (`+$32` of the record). It never turns, walks or attacks.

In the recording the script holds the figure (bit `$20` in `+$10`), and a held figure goes to `$90828E` at `$8FCC9A`, before its control type is looked up. The recording alone therefore does not reach the table. The test `fight_standing_enemy_matches_recording` compares the block after every pass on map 89 twice: as recorded, and with that bit taken off, so that the figure goes through the table.

## Files

Everything lies in `.local/fight/east/` and stays local:

| Folder | Content |
|---|---|
| `oracle/` | the checkpoint folders 185 (copied) and 186 to 189 with picture, VRAM, CGRAM, OAM, WRAM, APU and save state ([ablageformat.md](ablageformat.md)), `trace.csv` and `hits.csv` of the oracle |
| `run/` | every frame from 59211 to 61800 (`tools/oracle/death_watch.lua`): `trace.csv` (frame, buttons, boy, camera, random state, map, song, HP, pass in the last column), `frames.bin`, `cgram.bin`, `figures.txt` (random state before the figures of every pass), `search.txt` (the idle loop of every pass), `snd.txt`, `events.txt`, and the state of the four checkpoint frames as `state_<frame>_{wram,vram,cgram,oam}.bin` |

`frames.bin` has the ranges of `tests/fight_frames.h`, then `$1400-$147F` and the spawner list `$5DC3-$6186` (with the lap counters `$6183`, `$6185`): load it with `FightFrames::load(path, {{0x1400, 0x147F}, {0x5DC3, 0x6186}})`. The figure chain (`$3364-$4E88`, boy and dog `$4E89-$50A6`), the ring pointers `$0EC0`/`$0EC2` and the timers `$2431-$2433` are in the common ranges. The four `state_` files are byte for byte the WRAM, VRAM, CGRAM and OAM of the oracle checkpoints 186 to 189.

## Recording again

The steps are the section "Slice part 5" in `tools/mesen/slice_oracle.lua` of `secret-of-evermore-re`. In that folder, with ROM and Mesen as in [orakel-starten.md](orakel-starten.md):

1. Copy the folder `185-item-used` from `.local/fight/village-shop/oracle` to `.local/fight/east/oracle`.
2. The checkpoints (about 20 seconds):

```
$env:SOE_ORACLE_OUT = "<re-evermore>/.local/fight/east/oracle"
uv run python -m soe.slice east-89 --from 185
```

3. Every frame (about one minute):

```
uv run python <re-evermore>/tools/oracle/death_probe.py <re-evermore>/.local/fight/east/run <re-evermore>/.local/fight/east/oracle 185-item-used 61800 DTH_REPLAY=61800 DTH_STATE=59856,60520,61126,61779 DTH_EXTRA=5DC3-6186
```

Two runs of each step gave the same files byte for byte (`diff -r`, `mesen.log` included).

The ways on map 91 come from its collision cells in the WRAM of checkpoint 186 (`$7F0000`, low nibble of the attribute word 0 means free, `soe/mapdata.py`). The figures of spawners 0 and 3 stand in bushes the boy cannot reach, so the recording defeats the one of spawner 6.
