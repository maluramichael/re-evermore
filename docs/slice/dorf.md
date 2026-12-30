# The village: inn, shop, healing item

Oracle checkpoints 153 to 185, recorded from the save state of checkpoint 152 (`unterricht-kontrolle`, the end of the alchemy lesson). They show the purse window of the inn, buying and selling in the item shop, a purchase without enough money, and one Petal used by the boy below full health. `tests/test_village.cpp` compares the engine with checkpoints 155 to 158 (the purse of the inn) and 166 to 172 (buying in the item shop, a refusal, closing the ring), 174 to 177 (selling) and 181 to 185 (the Petal, [ringmenue.md](ringmenue.md#using-an-item)): BG3 and the whole picture are equal, in the shop also the sprites, the money, the count of Petals and the sounds of the ring, with the Petal also the sprites and the hit points. The way between them is not compared.

At checkpoint 152 the purse is empty and the boy has 30 of 30 HP. So the way first takes 30 talons from a gourd, and after the shop it leads to a biting plant in the jungle south of the village.

## Checkpoints

"Buttons" are the ones since the checkpoint before. Positions are map pixels of the village (map 37). All frames are PAL, 50 per second.

| No. | Name | Frame | On screen | Buttons |
|---|---|---|---|---|
| 153 | `village-talons` | 51624 | "Found 30 talons": the right gourd of the hut at (656, 384) | out of the Fire Eyes hut (Down), walk to the hut, Up into it, B in front of the gourd |
| 154 | `inn` | 52194 | map 81, the inn, the innkeeper at the left | out of the hut, walk to the inn at (800, 448), Up into it |
| 155 | `inn-welcome` | 52411 | "Hello, friend. Welcome to my inn." | walk up to the innkeeper, B |
| 156 | `inn-purse-open` | 52542 | "Would you like to rest for 10 talons?", pointer on "Sure.", purse window open with 30 | B |
| 157 | `inn-purse-paid` | 52565 | text box gone, purse window with 20, the boy walks to the bed | B on "Sure." |
| 158 | `inn-purse-closed` | 52797 | purse window closed, boy and dog in bed | none |
| 159 | `inn-rested` | 53480 | "I hope you had a good rest." | none |
| 160 | `inn-save-question` | 53633 | "Would you like for me to record your progress?", pointer on "OK." | B |
| 161 | `inn-control` | 53819 | the player has control again, nothing saved | Down to "Not right now.", B, B |
| 162 | `inn-nectar` | 53971 | "Found some Nectar": the left pot of the inn | walk to the pot, Up, B |
| 163 | `shop` | 54866 | map 81, the item shop, the shopkeeper at the left | out of the inn, walk to the shop at (256, 480), Up into it |
| 164 | `shop-welcome` | 55211 | "Hello, traveler. I'm the source for goods in this village." | walk up to the shopkeeper, B |
| 165 | `shop-question` | 55364 | "What can I do for you?", pointer on "Buy items." | B |
| 166 | `shop-buy-ring` | 55517 | buy ring open: Petals x0, 15, purse 20 | B on "Buy items." |
| 167 | `shop-buy-ring-turned` | 55580 | after one turn of the ring: Pixie Dust x0, 150 | Right |
| 168 | `shop-buy-marked` | 55695 | back on Petals, the item is marked, nothing bought yet | Left, B |
| 169 | `shop-bought` | 55758 | one Petal bought: Petals x1, purse 5, the ring stays open | B again |
| 170 | `shop-too-poor` | 56013 | "I'm sorry. You don't have enough talons to purchase that item." | B, B on Petals (15) with 5 talons |
| 171 | `shop-buy-ring-again` | 56166 | the buy ring is open again | B |
| 172 | `shop-buy-closed` | 56240 | ring closed, the talk is over | Y |
| 173 | `shop-question-sell` | 56588 | "What can I do for you?", pointer on "Sell items." | B at the shopkeeper, B, Down |
| 174 | `shop-sell-ring` | 56741 | sell ring open: Petals x1, 7, purse 5 | B on "Sell items." |
| 175 | `shop-sell-ring-turned` | 56804 | after one turn of the ring: Nectar x1, 10 | Right |
| 176 | `shop-sold` | 56919 | the Nectar sold: purse 15, only the Petals left in the ring | B, B |
| 177 | `shop-sell-closed` | 56993 | ring closed, the talk is over | Y |
| 178 | `shop-left` | 57188 | map 37 in front of the shop, 15 talons and one Petal | Down, out of the hut |
| 179 | `jungle` | 58023 | map 56 at its north entry | walk to the south exit of the village at (712, 896), Down |
| 180 | `jungle-hit` | 58526 | a plant has bitten the boy: 21 of 30 HP, the dog has killed it | walk to the plant, Left into it until it bites |
| 181 | `item-ring-weapon` | 58769 | ring open on the weapons: Bone Crusher | walk back north, Y |
| 182 | `item-ring` | 58832 | ring open on items: Petals x1 | Down |
| 183 | `item-target` | 58915 | "Boy", pointer above the boy | B |
| 184 | `item-effect` | 59038 | the Petal at work: the boy is blue, a ring around him | B |
| 185 | `item-used` | 59210 | 30 of 30 HP, the number "40" below the boy | none |

## What the recording shows

- **Inn:** the night costs 10 talons. The money is gone in the frame of B on "Sure.", with the purse window still open. The script commands are `CURR_PREP` (`$9F`), `CURR_SHOW` (`$A0`) and `CURR_HIDE` (`$A1`, at `$95D728`). The coin beside the number is a sprite, not part of the window: `$9F` counts `$0CB5` up and starts an animation block at `$0DED`, and the main loop (`$8EE455`) draws it at (96, 162) as long as `$0CB5` is not 0. With bit 0 of `$05AB` set it draws a second one at (232, 20) (`$908D32`), beside the price in a shop ring ([laden.md](laden.md)). Right after `CURR_HIDE` the song changes to 27: the upload holds the main loop for 66 frames, and half of the purse window (the talon, not the number) stays on screen for that time. Checkpoint 158 comes after it.
- **Shop list:** `SHOP_CLEAR` (`$88`, `$8CE6AB`) writes `$FFFF` to `$0B97` and clears `$0E6E`. `SHOP_ADD` (`$89`, `$8CE6B6`, operands: item number, price) writes one byte per item from `$0B97` on, taken from the table `$8CE712` at the item number, puts `$FF` behind it, writes one price word each from `$0BC7` on and sets a bit in `$0E6E`: `$02` for item numbers below 8, `$04` below `$30`, `$08` above (items, gear, ingredients: [laden.md](laden.md)). The original never checks whether the list is full, item 48 puts its `$FF` into the first price; the engine does the same. This shop: Petals 15, Essence 15, Dog Biscuit 50, Pixie Dust 150. The list stays in memory after the talk. The engine fills it like the original (`village_shop_list_matches_oracle`); then the expression `$5A` opens the buy ring, `$5B` the sell ring (`village_shop_buying_matches_oracle`, `village_shop_selling_matches_oracle`).
- **Buying and selling take two B:** the first marks the item in front, the second one buys or sells it. The ring stays open afterwards.
- **Not enough money:** the ring closes for the text and opens again after it. `$05A9` changes to 16 with the second B and to 0 when B closes the text. Before that it is still `$8000`: this bit stays set after a ring has run (`docs/ring-menu.md` in `secret-of-evermore-re`), so it does not say that a ring is open.
- **Y ends the talk:** to sell after buying, the boy has to talk to the shopkeeper again.
- **The pass counter `$0B19` stands still while a shop ring is open.** A comparison pass by pass cannot step through the ring by this counter, `tests/test_village.cpp` goes frame by frame while the ring is open.
- **Prices for selling:** 7 for Petals (15 to buy), 10 for Nectar.
- **Healing:** the Petal shows the number 40 although only 9 HP were missing. The HP rise 233 frames after B on the target. For the ring of the boy `$05A9` is 2 for one frame after Y, then `$8000` until that B, then 0.

## Extra columns in the trace

`trace.csv` and `vars` in `state.json` have four more values at the end:

| Column | Address | Content |
|---|---|---|
| `pass` | `$0B19` | passes of the main loop. Several frames can share one pass |
| `money` | `$0AC6` | talons, 24 bits |
| `ring_request` | `$05A9` | request for a ring menu |
| `shop` | `$0B97`, `$0BC7` | shop list as `item:price` (item in hex), empty before the first shop |

## Recording again

The steps are the section "Slice part 4" in `tools/mesen/slice_oracle.lua` of `secret-of-evermore-re`. The recordings stay in `.local/fight/village-shop/oracle`, a folder of their own: every `--from` run replaces `trace.csv`, and the test of the ambush reads the one in `.local/fight/village/oracle`.

1. Copy the folder `152-unterricht-kontrolle` from `.local/fight/village/oracle` to `.local/fight/village-shop/oracle`.
2. In `secret-of-evermore-re` (about 2 minutes, ROM and Mesen as in [orakel-starten.md](orakel-starten.md)):

```
$env:SOE_ORACLE_OUT = "<re-evermore>/.local/fight/village-shop/oracle"
uv run python -m soe.slice 185 --from 152
```

3. The rounds of the idle loop (`search.txt`, about 1 minute): the original searches paths there, and the dog, the boy and the innkeeper walk by them. Without the file the test counts as skipped.

```
uv run python <re-evermore>/tools/oracle/search_count.py <re-evermore>/.local/fight/village-shop <re-evermore>/.local/fight/village-shop/oracle 154-inn item-used
```

Two runs give the same files byte for byte. A single part is quicker from a checkpoint in between, for example `item-used --from shop-left`. Address the checkpoints by name in tests, the numbers move when one is added before them.
