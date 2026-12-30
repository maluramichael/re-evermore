# The rings of a shop

How the original buys and sells. A script opens the ring with an expression: `$5A` (`$8CF3A3`, routine `$8E9FA8`) is the buy ring, `$5B` (`$8CF3E7`, routine `$8E9EBE`) is the sell ring. Both join the loop of the normal ring at `$8EA0DE`, so geometry, turning, sounds and fly-in are those of `engine/menu/ring.h`. Europe ROM, read in the program and compared with recordings.

The column "Seen" says what confirms a statement:

- a checkpoint name from [dorf.md](dorf.md), without its number: the recording of the item shop, with its trace
- **run A**: the inputs of that recording again, from `shop-question` to `shop-sell-closed`, with a log of sounds, texts, windows and sprites
- **run B**: own runs from `shop-question` and `shop-question-sell` with memory set by hand (table at the end). They show what the code does in that state, not that the game gets there
- **code**: read only, never seen running

## The script around it

| What | Address | Seen |
|---|---|---|
| Three shared scripts: buy items or gear `$93C1CD`, buy ingredients `$93C22E`, sell `$93C294`. Each clears the list (`$88`), fills it (`$89`) by the shop number (`$2457`, ingredients `$2459`) and evaluates the expression | listed | `shop-buy-ring`, `shop-sell-ring`; ingredients: code |
| The operand of the expression is the shopkeeper (`$2455`). It goes to `$05A7`, the owner of the ring | `$8CF3A5`, `$8CF3E9` | `shop-buy-ring` (`$05A7` = `$3DE5`) |
| The result goes to `$23B9` (`$2258+$161`) | `$93C1D4`, `$93C235`, `$93C297` | run B |
| After a refusal while buying the script shows a text and starts again: list cleared and filled, ring opened. After selling it ends in every case | `$93C22B`, `$93C291` | `shop-buy-ring-again`; ends: `shop-sell-closed`, run B |
| Script command `$8A` opens the buy ring too and drops the result. No reachable script uses it | `$8CE758` | code |

## Value of the expression

The rings leave bits in `$05A9`, the expression turns them into a number. The high word is 0.

| `$05A9` | Buy ring `$5A` | Sell ring `$5B` | Seen |
|---|---|---|---|
| none | 0: closed with Y, or no ring | 0: closed with Y, or no ring | `shop-buy-closed`, `shop-sell-closed` |
| `$10` | 2: not enough money | 1: the last piece is sold | `shop-too-poor`; sell: run B |
| `$20` | 1: no room for more | 2: nothing to sell, no ring opened | run B, both |
| `$40` | | 3: the piece is worn | run B |

- The buy ring clears `$30` at the start (`$8E9FD7`), the sell ring `$70` (`$8E9EBE`).
- **0 does not mean that nothing was bought.** A purchase or a sale leaves no bit, the ring stays open and the player ends it with Y.
- Texts: too poor 242 or 244, no room 241 or 246, nothing to sell 247, worn 248. Between 242 and 243 the script puts the name of the currency.

## What it reads

| Address | Content | Used for | Seen |
|---|---|---|---|
| `$0E6E` | kind bits of the list: 2 items (number below 8), 4 gear (below `$30`), 8 ingredients | ring kind, by the tables `$8CE77C` (buy) and `$8CF438` (sell) | `shop-buy-ring` (2), run B (4 and 8) |
| `$0B97` | shop list, one byte per entry, bit 7 ends it. Items 0 to 7, gear `$02` to `$50` in steps of 2, ingredients 0 to 21 (from the script number by table `$8CE712`) | entries of the buy ring; in the sell ring: does this shop sell the thing itself | `shop-buy-ring` |
| `$0BC7` | one price word per entry, same order | price by the place in the ring | `shop-buy-ring`, `-turned` |
| `$2348` | currency as an offset 0, 3, 6 or 9 | which purse, which coin picture | 0 in `shop-buy-ring`, others: code |
| `$0AC6` + offset | money, 24 bits | check, number in the purse window | `shop-bought`, `shop-sold` |
| `$2315` + n | count of item n | title, room, sell list | `shop-bought` |
| `$231D` + n | count of gear, n = parameter / 2 - 1 | the same | run B |
| `$22FF` + n | count of ingredient n | title, room | run B |
| `$0ABE`, `$0AC0`, `$0AC2`, `$0AC4` | records of the worn gear | mark and refusal in the sell ring | run B |

- No list in the scripts mixes kinds. The tables hold 0 for a mix of items and gear, then no ring opens and the value is 0 (code).
- Ingredients cannot be sold. The sell table has no entry for kind 8 (it would read past its end), and no script asks for it (code).

## Rings and entries

All five kinds use the same list in memory, `$0BA3` (count, selection, entry ids). Each stands alone in its stack, so up and down do nothing.

| Kind | Stack | Ring | Entry ids from | List / title / second B | Flags | Seen |
|---|---|---|---|---|---|---|
| `$0C` | `$8E999C` | buy items | `$C50114` | `$8E9BF4` / `$8EA9AB` / `$8E8E39` | 3 | `shop-buy-ring` |
| `$0E` | `$8E99A0` | buy gear | `$C50124` | `$8E9BC1` / `$8EAA6A` / `$8E8F06` | 3 | run B |
| `$20` | `$8E99AC` | buy ingredients | `$C50176` | `$8E9C28` / `$8EA8DC` / `$8E8D6C` | 3 | run B |
| `$10` | `$8E99A4` | sell items | `$C50114` | `$8E9C68` / `$8EAB2A` / `$8E90CA` | 3 | `shop-sell-ring` |
| `$12` | `$8E99A8` | sell gear | `$C50124` | `$8E9CA1` / `$8EAC0B` / `$8E8FD0` | `$0B` | run B |

- **Buy rings** show the shop list in its order, also what the player cannot pay or carry.
- **Sell rings** show what the player owns, in the order of memory: items 0 to 7, gear from the first armour on. The kind follows the shop, a shop for gear buys no items. The gear list ends at 16 entries and never reaches the last piece, Spot's Collar (`$8E9CA1`, code).
- **Selection:** `$0BA5` stays when it still fits the new list, else it becomes 0. As the list is shared, a sell ring can open on the place the buy ring was left at (code). After a refusal the ring opens on the same place (code, the recording was on place 0).
- **Icon offset:** the ingredient ring moves all icons by (-5, -5) through `$0BFD` and `$0BFF` (`$8E9C5B`), not the cursor. Closing sets both to 0. Run B.

## Title and price

The title window is that of the normal ring (row 2, column 2, 28 x 2 tiles). Left: name, space, `×`, count owned, also `×0`. Right: the price, right-aligned with 16 pixels kept free for the coin (flag `$20` in `$035F`, `$8EA9AB` and the other title routines). `shop-buy-ring`: "Petals ×0" and "15".

| Ring | Price on the right | Address | Seen |
|---|---|---|---|
| buy items, buy gear | word from `$0BC7` | `$8EAA1A`, `$8EAADA` | `shop-buy-ring`, run B |
| buy ingredients | `5@` and the word from `$0BC7`: this is the price for five | `$8EA944` | run B: "Water ×90", "5@30" |
| sell items | the shop sells it: half of its price, rounded down. Else word n of `$C501A2` | `$8EAB92` | `shop-sell-ring` (Petals 15, so 7), `-turned` (Nectar 10) |
| sell gear | the same with the word at `$C501B0` + parameter | `$8EAC74` | run B (Grass Vest 120, so 60; Shell Plate 50 from the table) |

The title routine of a sell ring keeps its price in `$0BF7`, the sale adds exactly that word.

**Purse window:** a second window (`$03DD`: row 20, column 13, 8 x 2 tiles, no frame, empty pattern `$1F64`) shows the money at the left edge. It opens before the ring flies in and is written again after each purchase and sale, in the frame of the B (`$8E9FFF` to `$8EA08E`). Numbers get a comma for thousands (`$80B21F`; run B: "1,000").

**Coins:** three sprites per frame, by two animation blocks (`$0DED` with script `$5D26`, palette `$90AAD0`; `$0DDD` with script `$5D2A`, palette `$90AAF0`):

1. the coin beside the purse at (96, 162)
2. the same coin beside the price at (232, 20), command `$63` (`$908D32`), only with bit 0 of `$05AB`
3. behind it a piece of the window pattern `$0B15` at (224, 16), command `$62` (`$908CF3`). The window itself has a hole there: its tiles in columns 28 and 29 are cleared (`$8EA1BD`)

Run A: they appear with the title window (frame 55395), not while the ring flies in, and stay until the ring has flown out. The two coin palettes take the first two of the three icon palettes (`$81`, `$91`), the icons of all entries share the third (`$A1`).

## Buying

No amount is chosen anywhere. The first B marks the entry (`$0BFB`), the second B on it buys: one item, one piece of gear, or **five** of an ingredient. Then the entry has to be marked again. Order of the second B (`$8E8E39`, `$8E8F06`, `$8E8D6C`):

1. **Money** smaller than the price: `$10`, the ring closes at once.
2. **Room:** an item or a piece of gear when the count is already 6, an ingredient when count + 5 is above 99: `$20`, the ring closes at once. 94 ingredients take five more, 95 do not (limit: code; run B: 90 to 95, then refused).
3. Count up, price off the money (24 bits), sound `$43`, purse window. Gear is not put on.
4. The title is written in the next frame with the new count. The ring does not move.

Seen: `shop-buy-marked` (marked, nothing paid), `shop-bought` (frame 55697: B, money, sound and purse in one frame), `shop-too-poor` (frame 55812). When both fail, money wins (code).

## Selling

The first B marks, the second B sells **one** piece (`$8E90CA`, `$8E8FD0`):

1. Gear only: the piece is worn and there is just one: `$40`, the ring closes at once. With two of them one can be sold (run B: ×2, sold, then refused).
2. `$0BF7` is added to the money without an upper limit, sound `$43`, purse window, count down.
3. Pieces left: only the title is new (run B).
4. The last one of its kind: the list is built again, the selection goes to 0, the palettes and icons are loaded again and the ring comes back with the short reload (`$8EB232`, three frames, no sound). `shop-sold`, run A frames 56858 to 56861.
5. Nothing left at all: `$05A9` = `$10`, the ring closes at once (run B).

Call Bead (item 7) is worth 0 in `$C501A2`. It can be sold for nothing (code).

## Sounds

| Sound | When | Seen (run A, frame) |
|---|---|---|
| `$01` | ring opens | 55372, 56022, 56596 |
| `$03` | turned by one place | 55535, 55598, 56775 |
| `$43` | bought or sold | 55697, 56858 |
| `$02` | closed with Y | 56168, 56921 |

The first B (55644), a refusal (55812) and the reload (56858) make no sound of their own. The closing after the last sale has none either (code).

## Tables the engine reads

`menu::RingRom` reads them, `build_buy_ring`, `build_sell_ring` and `shop_entry` (`engine/menu/ring_lists.h`) make the entries and prices from them, `shop_title` (`ring_title.h`) the title line. `tests/test_ring.cpp` compares them with the checkpoints `shop-buy-ring` to `shop-sold` and with run B.

## In the engine

The expressions `$5A` and `$5B` ask their host for the ring (`ScriptHost::open_shop_ring`) and stop the script; the value comes with `Vm::answer` when the ring is shut. With nothing to sell no ring opens and the host answers 2 at once. `scene/field_ring` opens the ring from the shop list or the inventory and does the purchase or the sale (`menu::Ring::restock_sell` builds the sell list anew after the last piece of a kind), `scene/ring_snes` adds the two coins and the piece of window pattern, `scene/script_map_shop` opens and closes the windows. `tests/test_ring_field.cpp` checks purchase, limits and refusals of all three kinds and selling items and worn gear from the code, `tests/test_village.cpp` compares the item shop with the checkpoints `shop-buy-ring` to `shop-buy-closed` and `shop-sell-ring` to `shop-sell-closed`: windows, colors, sprites, picture, money, counts and sounds are equal.

- After a ring was shut the original has more sprite colors loaded than the engine: it copies colors `$81` to `$FF` from its palette buffer (`$7E6289`, `$90CC8C`), with rows that earlier maps left there. No figure uses them, the picture is the same.
- Not copied: the write into the next figure record after a refusal (below).
- Not built: script command `$8A`, which no reachable script uses. An empty shop list opens no ring and gives 0 (assumption, no script opens one).

| Table | Content |
|---|---|
| `$8CE77C`, `$8CF438` | stack by kind bits for buying (2, 4, 8) and selling (2, 4) |
| `$8E999C`, `$8E99A0`, `$8E99A4`, `$8E99A8`, `$8E99AC` | the five stacks of one ring each |
| `$C50176` | 22 ring entries by ingredient number |
| `$C501A2` | 8 selling prices of items |
| `$C501B0` | selling prices of gear, word at the parameter `$02` to `$50` |

`$8CE712` (script number to list byte) belongs to the command `$89`, not to the ring. The coin sprites come from the animation scripts `$5D26` and `$5D2A`.

## Differences to the normal ring

| | Normal ring | Shop ring | Address | Seen |
|---|---|---|---|---|
| Opened by | Y or X through `$05A9`, only with brightness 8 or more | script expression, no such check | `$8EA091` | code |
| Centre | boy or dog | shopkeeper, 13 pixels above the feet. The camera follows | `$8EA0E4` | `shop-buy-ring` |
| Lists | all rings of the figure | one, from the shop or the inventory | `$8E9FA8` | `shop-buy-ring` |
| Up, down | next ring | nothing | `$8EADE3` | code |
| X | ring of the other figure | nothing (bit 0) | `$8EAE59` | code |
| B | one, or two for weapons and gear | always two (bit 1) | `$8EAE0B` | `shop-buy-marked` |
| Y | back or close | takes the mark back, else closes | `$8EAE2C` | `shop-buy-closed`; mark: code |
| After B | ring closes, a page opens or the gear changes | stays open, also with a new list | `$8EA29D` | `shop-sold` |
| Mark of worn gear | bit 3 | only when selling gear (bit 3) | `$8EB486` | run B |
| Price, purse, coins | none | bit 0 | `$8EA1B5`, `$8EAE85` | `shop-buy-ring` |
| Enemies | turn grey | keep their colours, the map gets dark as usual | `$8EA0C8`, `$8E9FD3` | code |
| Message window | closed before, waiting messages held back until the ring is shut | not touched | `$8CC906`, `$8CC920` | code |
| Remembered ring | kept per figure | not kept, only the selection in `$0BA5` | `$8EA3CE` | `shop-buy-closed` |

The main loop stands still in both. Run A: pass 49638 lasts from frame 55371 to 55814, with all purchases in it. Y closes with the usual 21 frames, a refusal in one frame with no animation (`$8EAD67`).

**A fault of the original, not to be copied:** bit 15 of `$05A9` stays set after a normal ring. The first refusal then writes the remembered ring of the owner (+`$90`), but a shopkeeper has no such field: the word lands in the next figure record (`$8EAD72`). Run B: `$3E75` changes from `$E2C9` to 0.

## Not found, not used

- Text 240 (no room for ingredients) is in the item script behind flag `$04B1` (`$93C1EF`). The flag is only set around calls of the ingredient script, which does not test it: no reachable script shows the text (code).
- What bit `$4000` of `$0F86` means. A close at once clears it (`$8EADAA`).

## Memory set in run B

Mesen from the save state of the checkpoint, set before the first B unless noted.

| From | Set | Shows |
|---|---|---|
| `shop-question` | `$2315` = 5, 1000 talons | sixth Petal bought, seventh refused |
| the same run, during the refusal text | `$2457` = 1 | the gear list; one Grass Vest bought, then 0 talons: refused |
| `shop-question` | at `$8CF3A3`: `$0B97` = 01 00 04 03 FF, prices 30 80 60 60, `$0E6E` = 8, 90 Water | ingredient ring, 95 after buying, then refused |
| `shop-question-sell` | `$2457` = 1, `$231D` = 2, `$231E` = 1, `$0AC0` = `$4142` (Grass Vest worn) | sell ring for gear, spare vest sold, worn vest refused |
| `shop-question-sell` | `$2457` = 1, `$231D` = 1 | last piece sold |
| `shop-question-sell` | `$2315` and `$2316` = 0 | nothing to sell |
