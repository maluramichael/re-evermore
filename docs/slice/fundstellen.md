# Finds on the ground

Pressing B in front of a spot with a button trigger runs the script of the spot. It checks its "already searched" flag, puts the item into `$2391` (`$2258+$139`), the map object to change into `$2395` (`$2258+$13D`) and calls one of two shared scripts:

- `$93A44C` (`CALL_SUB $39`): ingredients. The boy bends down, the count goes up and the message appears about 20 frames after B.
- `$93A482` (`CALL_SUB $3A`): gourds and the like. No pose, the message appears at once.

Both call `$93A584` (`CALL_SUB $3E`), which adds the item and sets flag `$490` (`$22EA` bit 0) on success. Then the message is either "Found ..." (`$93B114`, `$3F`) or "Can't carry any more ..." (`$93BCDC`, `$41`). At 99 pieces the count stays and the flag of the spot is not set, so the spot stays full. Counts seen: roots `$2302`, oil `$2303`, petals `$2315`. B at a spot that has been searched is a normal attack.

`tests/test_finds.cpp` compares four recordings with the engine: every pass with all figures and the script variables `$2258` to `$2557`, whole pictures with the message, and the sound effects. All are equal.

| Case | From checkpoint | Entry | End | Spot | Result |
|---|---|---|---|---|---|
| `ingredient` | 123 | 27330 | 27850 | map 56, x 576, y 992 | "Found some Roots" |
| `full` | 123 | 27330 | 27850 | the same, 99 roots before | "Can't carry any more roots" |
| `gourd` | 123 | 27330 | 27900 | map 56, x 624, y 1008 | "Found a Petal" |
| `raptor` | 132 | 28954 | 29700 | map 92, x 80, y 112 | "Found some Oil", B again: attack |

The recordings are made in the folder `secret-of-evermore-re`, one call per case (`DTH_STATE`: the entry and the pictures listed in the test, `DTH_SHOT`: `<entry>-<end>/10`):

```
uv run python <re-evermore>/tools/oracle/death_probe.py <re-evermore>/.local/finds/<case> <re-evermore>/.local/oracle <checkpoint folder> <end> DTH_REPLAY=0 DTH_KEYS=... DTH_STATE=... DTH_SHOT=...
```

- `ingredient`: `DTH_KEYS=27329-27353:down;27354-27395:right;27396-27399:up;27400-27401:b`
- `full`: the same keys and `DTH_POKE=27340:2302:63`
- `gourd`: `DTH_KEYS=27330-27378:down;27379-27428:right;27429-27432:down;27433-27443:up;27444-27445:b`
- `raptor`: `DTH_KEYS=28953-28995:up;28996-29058:left;29059-29100:up;29101-29135:right;29136-29210:up;29211-29255:left;29256-29257:b;29500-29501:b`

The trigger lists of the maps hold `y0, x0, y1, x1` in cells, minus the offset in the first two bytes of the map header.

## Loot from monsters

The map entry routine at `$8CD28E` writes 1 to the shared prize quantity at `$2393` and to the three loot quantities
at `$23A7`, `$23A9` and `$23AB`, before it queues the enter script. The enter script can change these quantities.
The early jungle (map 56, `$94892D`) sets up Petal, Herbal Essence and talons. It sets the talon quantity to 5 and
leaves the two item quantities at 1.

On a successful loot roll, `$908580` copies the map's interaction words at `$0EA4` and `$0EAE` to the dead actor.
On map 56, pressing B at the corpse runs script `$172B` (`$93A4E1`). It chooses one of the three slots using the weights
at `$239B`, `$239D` and `$239F`, then copies the item from `$23A1`, `$23A3` or `$23A5` to `$2391` and its quantity
to `$2393`. It sets `$2461` to quantity minus one for the shared pickup at `$93A54C`. The latter waits for the pickup
pose, then calls `$93A584` to add the amount to the inventory. On success, `$93B114` copies the amount into the
numeric text word `$2539` and chooses the message. For Essence, a quantity of one uses text 18, “Found Herbal
Essence”. After pickup, `$93A543` clears `$2461` and `$93A547` restores `$2393` to 1. The item stays in `$2391`
until another find writes it. The corpse loses its interaction flag at `$93A565`.

In the Europe ROM, the first Essence pickup and one after Roots, a Petal and 15 talons both set `$2391` to
`$0805`, add one Essence at `$231A` and show text 18. The talon gourd leaves 15 in `$2393` and uses `$2537` for its
message. The corpse script replaces the quantity with its own. In a control recording with `$23A9` set to zero,
the original shows “Found 0 Essence” and the stock stays at zero. The same zero reached the old engine through
its missing map-entry defaults. The fix is shared by every map and applies to all three slots of the common
loot script. The regression test is `report_wimpy_flower_loot_amount_defaults_on_map_entry`.
