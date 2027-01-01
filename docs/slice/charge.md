# Weapon charge under the HP

The PAL HUD reads each visible figure's charge at +$2E once per pass ($8F89FA, $8F8ABA).
The attack code sets the limit. The display needs only the current value and which box it belongs to.

Up to $0400 the row shows a percentage. At zero percent it arms a 15-pass timer ($0B4D for
the boy, $0B4F for the dog). At exactly $0400 it writes 100% once, keeps it until the timer
expires and then writes eight $2BFF entries. A held attack can cross $0400 in one pass.
Above $0400 the HUD replaces the row every pass and leaves both timers alone.

## How the bar grows

$8F8BC4 selects four 8 by 8 BG3 characters per figure. The right half starts at the center.
The left half uses the same four characters in reverse order with horizontal flip set.
$8F9094 queues 64 bytes of 2bpp graphics followed by 16 bytes of tilemap at VRAM word
$0B41 plus the box column. The next NMI makes them visible.

| Figure | Character numbers | VRAM byte | Row words from left to right |
| --- | --- | --- | --- |
| Boy | $3E0 to $3E3 | $3E00 | $6FE3 $6FE2 $6FE1 $6FE0 $2FE0 $2FE1 $2FE2 $2FE3 |
| Dog | $3E4 to $3E7 | $3E40 | $6FE7 $6FE6 $6FE5 $6FE4 $2FE4 $2FE5 $2FE6 $2FE7 |

Within each interval the tip moves out one pixel on each side per $20 charge units.
Its zero-based column in the right half comes from bits 5 through 9
(`(charge >> 5) & 31`). Each half therefore has 32 positions. The tip starts in the
first column even at $0401. The masks at $8F90DA use palette 3, with color 2 at the
tip and along the outline, 1 behind the tip and 3 inside the previous tier.

| Charge | Rows within a character, numbered from zero | Source |
| --- | --- | --- |
| $0401 to $07FF | Rows 2 through 5 grow over an empty background | $8F8C50 |
| $0800 | Full width, outline on rows 2 and 5, interior changes to color 3 | $8F8BD3 |
| $0801 to $0BFF | Rows 1 through 6 grow over the completed four-row bar | $8F8DDE |
| $0C00 | Full width, outline on rows 1 and 6, interior changes to color 3 | $8F8D61 |
| $0C01 to $0FFF | All eight rows grow. The outer rim already covers tiles beyond the tip tile | $8F8FAF |
| $1000 and above in the normal positive range | Full height and width, outline on rows 0 and 7, interior color 3 | $8F8F00 |

At the weapon cap the full bar stays until the attack spends the charge. The percentage
then returns. The level 2 and 3 runs reach $0800 and $0C00 respectively. Values beyond
$0C00 were probed by setting charge at HUD entry. These runs give no evidence of a
fourth weapon level in play. The separate sound counters at $0B11 and $0B13 in the
first two growing intervals are outside the display change.

## Repeating the comparison

Use the Mesen and ROM settings in [the macOS guide](../macos.md). From the
`secret-of-evermore-re` checkout, with `EVERMORE_DATA` pointing to the folder containing
`oracle` and `roms`, run

```sh
uv run python ../re-evermore/tools/oracle/charge_probe.py \
  "$EVERMORE_DATA/oracle/121-dschungel-kontrolle/savestate.mss" "$EVERMORE_DATA/charge"
```

Run `evermore_test <rom folder> hud_charge` in the engine. Set `EVERMORE_CHARGE` for a
different recording folder. Each file has 170 bytes per frame in little-endian order.
The first five words are the controlled figure, both charges and both timers. Next
come the two 16-byte VRAM rows and 128 bytes of character data.

The probe sets weapon practice, charge limits and the partner's Action setting once.
Select switches to the dog in the dog runs. B starts after 25 frames. Both partners
charge automatically. The table gives peak charge of the controlled figure and the
first frame at zero after release, counted from the first frame after checkpoint 121.

| Level | Frames holding B | Boy peak | Boy reset | Dog peak | Dog reset |
| --- | ---: | --- | ---: | --- | ---: |
| 2 | 210 | $0645 | 259 | $05EA | 273 |
| 2 | 350 | $0800 | 400 | $0800 | 413 |
| 3 | 360 | $0A5F | 410 | $0A04 | 423 |
| 3 | 500 | $0C00 | 569 | $0C00 | 563 |

The recording test feeds the measured charges into both boxes. It compares counters
on the same frame and VRAM on the next one. It checks the character bytes whenever
the row points at them. The field test drives the boy with B, checks the partner,
restores a checkpoint during charge, opens and closes the ring and changes maps.
Regular SRAM slots omit both live charge words ($8DAF89, `engine/save/sram.cpp`).
