# What is left after the slice

As of 2026-12-29. Counted with `tools/restumfang.py` (the call is in the head of the file): enter and trigger scripts of all 127 maps with everything they call, including the scripts started by `$AF`, against the commands the field runs today.

## Result

- 65583 commands are reachable, 136 distinct ones. 30 of those are missing at 1758 sites.
- 30 of 127 maps have no missing commands. 125 maps can be reached from the built part through map changes.
- `$C2` alone has 699 sites. It is built since 2026-12-30 ([treibsand.md](../slice/treibsand.md)), the tables below still count it.
- Flights (`$99`): eight kinds in ten calls are missing (1, 2, 5, 11, 20, 21, 22, 23). Only kind 4 (escape pod) is built.
- Alchemy: `CAST_SPELL` is missing (45 sites). Alchemy Setup (`$63`) is built; the alchemy page of the ring menu and the use of formulas and items are missing.

## Estimate in work steps

One step is one card of ticket size: build it and check it against the oracle. The numbers are estimates, not measurements.

| Block | Content | Steps |
|---|---|---|
| Unknown commands | decode and build `$C2`, `$62`, `$9C`, `$B9`, `$AB`, `$BB` | 6 |
| Other commands | calls with arguments (`$AF`, `$B0`, `$B2`, `$B4`), font, character switch, flags, picture effects | 4 |
| Money and shops | the remaining money commands, exchange, shop list, shop menu | 3 |
| Alchemy and damage | spells, damage commands, ingredients, formulas, menu page | 12 |
| Flights | eight kinds | 10 |
| Enemies and bosses | behaviour per enemy kind, boss fights | 30 and more |
| Playing through | map by map against the oracle, variants of existing commands | 25 and more |
| Total | | about 90, open upwards |

## What the count does not see

- Variants of an existing command that stop with a message. They show only when the map runs.
- Expression bytes are not counted. The shop expressions `$5A` and `$5B` (map 81 and others) are missing in `engine/script/expr.cpp`.
- Enemy behaviour, bosses and menus that live in the program code of the original and not in scripts.
- Scripts that only the program code starts (items, for example).
- The tool does not decode 17 scripts (counted per map) cleanly to the end, something can be missing there.
- The order: first the built part (maps 49, 2, 50, 3, 70, 56, 92, 81, 37, from the checkpoints and the routes in `tests/playthrough/`), then approximated by a breadth-first search over the map changes from the village. "Distance" counts the changes from there.
- Maps of the built part show missing commands although it runs (map 70: 8 kinds): they sit in branches and shared scripts that the part does not reach.
- Shared scripts count for every map that calls them. The rows per map overlap, only the upper table counts each site once.
- "new here" lists the commands that appear on no earlier row, "missing" all missing commands of the map.

## Missing commands

| Command | Name | Sites | Maps | first on map |
|---|---|---|---|---|
| `$C2` | ?OP_C2 | 699 | 35 | 91 |
| `$AF` | ?CALL_MULTI | 177 | 23 | 70 |
| `$89` | SHOP_ADD | 177 | 18 | 70 |
| `$B4` | CALL_MULTI_A24 | 140 | 25 | 70 |
| `$9A` | SET_FONT | 75 | 16 | 3 |
| `$62` | ?COPY_DATA | 70 | 7 | 8 |
| `$98` | SWITCH_CHAR | 52 | 16 | 1 |
| `$0E` | SETBIT_ARG | 43 | 9 | 55 |
| `$1E` | WRITE_ARGb | 43 | 8 | 16 |
| `$AC` | CAST_SPELL_ALIVE | 39 | 12 | 55 |
| `$92` | DAMAGE | 37 | 15 | 55 |
| `$9C` | ?DEC_SCRIPTS | 34 | 10 | 1 |
| `$B2` | CALL_MULTI_R8 | 34 | 14 | 54 |
| `$B9` | ? | 27 | 3 | 29 |
| `$93` | DAMAGE | 22 | 7 | 1 |
| `$85` | TAKE_MONEY_SUB | 14 | 4 | 10 |
| `$8E` | IF_MONEY_GE_SUB | 13 | 3 | 10 |
| `$7E` | EXCHANGE_MONEY | 12 | 10 | 70 |
| `$4E` | ATTACH_ENT | 10 | 4 | 55 |
| `$94` | DAMAGE | 10 | 6 | 55 |
| `$9E` | CAST_SPELL | 6 | 3 | 85 |
| `$B0` | CALL_MULTI_G8 | 5 | 8 | 3 |
| `$96` | TP_SCREENS | 5 | 1 | 27 |
| `$B6` | TILE_FLASH | 3 | 10 | 37 |
| `$88` | SHOP_CLEAR | 3 | 18 | 70 |
| `$AB` | ? | 2 | 16 | 3 |
| `$50` | SHOW_TEXT_UNWIN | 2 | 1 | 109 |
| `$BB` | ? | 2 | 1 | 116 |
| `$8F` | IF_MONEY_LT_SUB | 1 | 1 | 12 |
| `$54` | CLEAR_TEXT_VRAM | 1 | 1 | 109 |

## Per map, in game order

| Map | Distance | Commands | missing (sites/kinds) | Flights | Spells | Alchemy screen | new here | missing |
|---|---|---|---|---|---|---|---|---|
| 49  | 0 | 1182 | 0/0 | 0 | 0 | 0 |  |  |
| 2  | 0 | 84 | 0/0 | 0 | 0 | 0 |  |  |
| 50  | 0 | 1417 | 0/0 | 0 | 0 | 0 |  |  |
| 3  | 0 | 521 | 65/3 | 1 | 0 | 0 | `$9A` `$AB` `$B0` | `$9A` `$AB` `$B0` |
| 70  | 0 | 4173 | 178/8 | 3 | 0 | 3 | `$7E` `$88` `$89` `$AF` `$B4` | `$7E` `$88` `$89` `$9A` `$AB` `$AF` `$B0` `$B4` |
| 56  | 0 | 1667 | 17/2 | 0 | 0 | 0 |  | `$9A` `$AB` |
| 92  | 0 | 1691 | 0/0 | 0 | 0 | 0 |  |  |
| 81  | 0 | 3704 | 192/3 | 0 | 0 | 2 |  | `$7E` `$88` `$89` |
| 37  | 0 | 2747 | 84/5 | 1 | 0 | 0 | `$B6` | `$9A` `$AB` `$B0` `$B4` `$B6` |
| 91  | 1 | 1666 | 96/4 | 1 | 0 | 0 | `$C2` | `$9A` `$AB` `$B0` `$C2` |
| 8  | 1 | 2258 | 91/6 | 1 | 0 | 0 | `$62` | `$62` `$9A` `$AB` `$B0` `$B4` `$B6` |
| 17  | 1 | 1976 | 77/4 | 1 | 0 | 0 |  | `$9A` `$AB` `$B0` `$B4` |
| 55  | 1 | 2574 | 105/10 | 1 | 3 | 1 | `$0E` `$4E` `$92` `$94` `$AC` | `$0E` `$4E` `$92` `$94` `$9A` `$AB` `$AC` `$B0` `$B4` `$C2` |
| 99  | 1 | 1967 | 65/3 | 1 | 0 | 0 |  | `$9A` `$AB` `$B0` |
| 65  | 1 | 1342 | 0/0 | 0 | 0 | 0 |  |  |
| 38  | 1 | 1158 | 0/0 | 0 | 0 | 2 |  |  |
| 54  | 1 | 1526 | 21/3 | 4 | 0 | 0 | `$B2` | `$AF` `$B2` `$B6` |
| 1  | 1 | 1574 | 10/3 | 0 | 0 | 0 | `$93` `$98` `$9C` | `$93` `$98` `$9C` |
| 10  | 1 | 5517 | 66/10 | 0 | 0 | 1 | `$85` `$8E` | `$0E` `$62` `$7E` `$85` `$8E` `$92` `$94` `$9A` `$9C` `$AB` |
| 25  | 1 | 1542 | 25/2 | 0 | 0 | 0 |  | `$B4` `$C2` |
| 16  | 1 | 1383 | 26/3 | 0 | 0 | 0 | `$1E` | `$1E` `$9A` `$AB` |
| 84  | 1 | 2366 | 209/5 | 0 | 0 | 0 |  | `$7E` `$88` `$89` `$9A` `$AB` |
| 51  | 1 | 1082 | 0/0 | 0 | 0 | 0 |  |  |
| 89  | 2 | 2498 | 8/3 | 0 | 0 | 0 |  | `$B2` `$B4` `$B6` |
| 76  | 2 | 1240 | 0/0 | 0 | 0 | 0 |  |  |
| 12  | 2 | 1917 | 87/5 | 0 | 0 | 1 | `$8F` | `$7E` `$85` `$88` `$89` `$8F` |
| 58  | 2 | 1444 | 18/3 | 4 | 0 | 0 |  | `$AF` `$B4` `$B6` |
| 30  | 2 | 1526 | 1/1 | 0 | 0 | 0 |  | `$98` |
| 13  | 2 | 1478 | 0/0 | 0 | 0 | 0 |  |  |
| 57  | 2 | 2014 | 30/3 | 4 | 0 | 0 |  | `$AF` `$B4` `$B6` |
| 64  | 2 | 1239 | 14/4 | 0 | 0 | 0 |  | `$B2` `$B4` `$B6` `$C2` |
| 122  | 2 | 1372 | 0/0 | 0 | 0 | 0 |  |  |
| 98  | 2 | 1587 | 2/2 | 0 | 0 | 0 |  | `$98` `$B2` |
| 60  | 2 | 2114 | 98/4 | 0 | 0 | 2 |  | `$7E` `$88` `$89` `$C2` |
| 39  | 2 | 1770 | 12/3 | 0 | 0 | 2 |  | `$92` `$94` `$C2` |
| 4  | 2 | 1304 | 5/1 | 3 | 0 | 0 |  | `$AF` |
| 102  | 2 | 1257 | 0/0 | 0 | 0 | 0 |  |  |
| 101  | 2 | 1684 | 39/1 | 0 | 0 | 0 |  | `$C2` |
| 28  | 2 | 1683 | 0/0 | 0 | 0 | 0 |  |  |
| 9  | 2 | 1272 | 10/5 | 0 | 0 | 0 |  | `$4E` `$93` `$9C` `$AF` `$B4` |
| 27  | 2 | 2519 | 57/8 | 0 | 0 | 2 | `$96` | `$0E` `$1E` `$92` `$96` `$B2` `$B4` `$B6` `$C2` |
| 112  | 2 | 1227 | 8/2 | 0 | 0 | 0 |  | `$1E` `$AF` |
| 15  | 2 | 1214 | 16/2 | 0 | 0 | 2 |  | `$1E` `$C2` |
| 26  | 2 | 1540 | 131/5 | 0 | 0 | 2 |  | `$88` `$89` `$9A` `$AB` `$C2` |
| 20  | 2 | 2150 | 107/2 | 0 | 0 | 3 |  | `$88` `$89` |
| 72  | 2 | 1438 | 31/3 | 0 | 0 | 0 |  | `$0E` `$93` `$AF` |
| 52  | 2 | 1521 | 107/2 | 0 | 0 | 3 |  | `$88` `$89` |
| 103  | 3 | 1524 | 28/1 | 0 | 0 | 0 |  | `$C2` |
| 53  | 3 | 2445 | 192/3 | 0 | 0 | 5 |  | `$7E` `$88` `$89` |
| 90  | 3 | 1507 | 107/2 | 0 | 0 | 2 |  | `$88` `$89` |
| 105  | 3 | 2132 | 13/4 | 0 | 0 | 0 |  | `$62` `$B2` `$B4` `$B6` |
| 11  | 3 | 1481 | 11/3 | 0 | 0 | 0 |  | `$1E` `$92` `$98` |
| 29  | 3 | 1031 | 8/5 | 0 | 0 | 0 | `$B9` | `$0E` `$92` `$93` `$AF` `$B9` |
| 14  | 3 | 1100 | 0/0 | 0 | 0 | 0 |  |  |
| 94  | 3 | 1349 | 21/3 | 0 | 3 | 0 |  | `$AC` `$B4` `$C2` |
| 116  | 3 | 1909 | 17/5 | 0 | 0 | 0 | `$BB` | `$0E` `$93` `$98` `$B2` `$BB` |
| 19  | 3 | 1153 | 2/1 | 0 | 0 | 0 |  | `$B4` |
| 74  | 3 | 2316 | 70/10 | 1 | 2 | 0 |  | `$4E` `$62` `$93` `$94` `$9C` `$AC` `$AF` `$B2` `$B4` `$B9` |
| 121  | 3 | 1283 | 18/2 | 0 | 0 | 2 |  | `$92` `$C2` |
| 78  | 3 | 2258 | 12/5 | 0 | 0 | 0 |  | `$0E` `$85` `$8E` `$98` `$B2` |
| 59  | 3 | 1615 | 14/1 | 0 | 0 | 0 |  | `$C2` |
| 79  | 3 | 1692 | 107/2 | 0 | 0 | 1 |  | `$88` `$89` |
| 5  | 3 | 1676 | 14/4 | 0 | 0 | 0 |  | `$B2` `$B4` `$B6` `$C2` |
| 111  | 3 | 1682 | 7/2 | 0 | 0 | 0 |  | `$98` `$B2` |
| 113  | 3 | 2387 | 112/4 | 0 | 0 | 2 |  | `$88` `$89` `$98` `$B2` |
| 114  | 3 | 1489 | 3/2 | 0 | 0 | 0 |  | `$1E` `$B2` |
| 120  | 3 | 1567 | 0/0 | 0 | 0 | 0 |  |  |
| 33  | 3 | 1217 | 0/0 | 0 | 0 | 0 |  |  |
| 73  | 3 | 1517 | 13/2 | 0 | 0 | 3 |  | `$AF` `$C2` |
| 68  | 3 | 1306 | 3/2 | 0 | 0 | 0 |  | `$92` `$AF` |
| 67  | 3 | 1408 | 0/0 | 0 | 0 | 0 |  |  |
| 0  | 3 | 1586 | 0/0 | 0 | 0 | 0 |  |  |
| 71  | 3 | 1514 | 7/2 | 0 | 0 | 0 |  | `$AF` `$C2` |
| 126  | 3 | 1512 | 2/1 | 0 | 0 | 0 |  | `$C2` |
| 66  | 3 | 1515 | 4/1 | 0 | 0 | 0 |  | `$92` |
| 22  | 4 | 1830 | 58/5 | 0 | 0 | 0 |  | `$9A` `$AB` `$AF` `$B4` `$C2` |
| 23  | 4 | 1263 | 11/1 | 0 | 0 | 0 |  | `$C2` |
| 7  | 4 | 1370 | 0/0 | 0 | 0 | 0 |  |  |
| 82  | 4 | 1732 | 107/2 | 0 | 0 | 2 |  | `$88` `$89` |
| 77  | 4 | 351 | 1/1 | 0 | 0 | 1 |  | `$98` |
| 93  | 4 | 1147 | 11/1 | 0 | 0 | 0 |  | `$C2` |
| 96  | 4 | 1119 | 0/0 | 0 | 0 | 0 |  |  |
| 95  | 4 | 1146 | 35/2 | 0 | 0 | 0 |  | `$AF` `$C2` |
| 117  | 4 | 1077 | 0/0 | 0 | 0 | 0 |  |  |
| 18  | 4 | 1360 | 44/2 | 0 | 0 | 0 |  | `$B4` `$C2` |
| 123  | 4 | 2195 | 18/3 | 0 | 0 | 0 |  | `$7E` `$85` `$8E` |
| 32  | 4 | 1405 | 9/5 | 0 | 3 | 0 |  | `$0E` `$4E` `$92` `$AC` `$B4` |
| 110  | 4 | 1520 | 8/2 | 0 | 0 | 0 |  | `$98` `$AF` |
| 124  | 4 | 1487 | 0/0 | 0 | 0 | 0 |  |  |
| 62  | 4 | 1728 | 0/0 | 0 | 0 | 0 |  |  |
| 46  | 4 | 1620 | 107/2 | 0 | 0 | 2 |  | `$88` `$89` |
| 104  | 4 | 1827 | 1/1 | 0 | 0 | 0 |  | `$98` |
| 6  | 4 | 1788 | 48/3 | 0 | 0 | 0 |  | `$98` `$AF` `$C2` |
| 47  | 4 | 2206 | 107/2 | 0 | 0 | 3 |  | `$88` `$89` |
| 43  | 4 | 1245 | 10/1 | 0 | 0 | 0 |  | `$C2` |
| 115  | 4 | 285 | 2/2 | 0 | 0 | 0 |  | `$98` `$AF` |
| 119  | 4 | 1919 | 9/4 | 0 | 2 | 0 |  | `$92` `$94` `$9C` `$AC` |
| 34  | 4 | 2031 | 107/2 | 0 | 0 | 2 |  | `$88` `$89` |
| 69  | 4 | 1396 | 13/3 | 0 | 8 | 0 |  | `$AC` `$AF` `$B4` |
| 24  | 5 | 2050 | 88/9 | 0 | 3 | 0 |  | `$62` `$92` `$93` `$9A` `$9C` `$AB` `$AC` `$AF` `$B9` |
| 80  | 5 | 80 | 0/0 | 0 | 0 | 0 |  |  |
| 118  | 5 | 1311 | 20/1 | 0 | 0 | 0 |  | `$C2` |
| 125  | 5 | 3522 | 192/3 | 0 | 0 | 4 |  | `$7E` `$88` `$89` |
| 61  | 5 | 1293 | 0/0 | 0 | 0 | 0 |  |  |
| 63  | 5 | 1799 | 21/5 | 1 | 2 | 0 |  | `$62` `$94` `$9A` `$AB` `$AC` |
| 48  | 5 | 2177 | 85/3 | 0 | 0 | 0 |  | `$7E` `$88` `$89` |
| 100  | 5 | 1147 | 0/0 | 0 | 0 | 0 |  |  |
| 85  | 5 | 2271 | 55/3 | 0 | 2 | 0 | `$9E` | `$98` `$9E` `$C2` |
| 86  | 5 | 1515 | 46/2 | 0 | 0 | 0 |  | `$98` `$C2` |
| 88  | 5 | 1477 | 9/2 | 0 | 7 | 0 |  | `$AC` `$B4` |
| 107  | 5 | 1227 | 7/1 | 0 | 0 | 0 |  | `$AF` |
| 41  | 5 | 1607 | 19/1 | 0 | 0 | 0 |  | `$C2` |
| 31  | 5 | 1662 | 37/5 | 0 | 4 | 0 |  | `$9C` `$9E` `$AC` `$AF` `$B4` |
| 108  | 6 | 1690 | 0/0 | 0 | 0 | 0 |  |  |
| 83  | 6 | 1180 | 0/0 | 0 | 0 | 0 |  |  |
| 87  | 6 | 1809 | 44/5 | 0 | 0 | 0 |  | `$1E` `$98` `$9C` `$AF` `$C2` |
| 75  | 6 | 1853 | 51/1 | 0 | 0 | 0 |  | `$C2` |
| 36  | 6 | 1516 | 32/1 | 0 | 0 | 0 |  | `$C2` |
| 35  | 6 | 1259 | 9/1 | 0 | 0 | 0 |  | `$C2` |
| 44  | 6 | 1261 | 4/2 | 0 | 0 | 0 |  | `$92` `$B4` |
| 45  | 6 | 1748 | 23/1 | 0 | 0 | 2 |  | `$C2` |
| 42  | 6 | 1367 | 16/5 | 0 | 3 | 0 |  | `$0E` `$92` `$9E` `$AC` `$B4` |
| 106  | 7 | 1098 | 0/0 | 0 | 0 | 0 |  |  |
| 109  | 7 | 1572 | 18/8 | 0 | 3 | 0 | `$50` `$54` | `$1E` `$50` `$54` `$62` `$92` `$9C` `$AC` `$B2` |
| 40  | 7 | 1633 | 20/2 | 0 | 0 | 0 |  | `$9C` `$C2` |
| 21  | - | 0 | 0/0 | 0 | 0 | 0 |  |  |
| 97  | - | 171 | 0/0 | 0 | 0 | 0 |  |  |
