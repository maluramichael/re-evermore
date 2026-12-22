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

The trigger lists of the maps hold `y0, x0, y1, x1` in cells, minus the offset in the first two bytes of the map header. `soe.maps` in `secret-of-evermore-re` names them `x1, y1, x2, y2`, so x and y are swapped there.
