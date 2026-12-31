# Ringmenü

## Ringmenü

Bisher gibt es zwei Ringe: den Statusring (Player Status, Weapon Skill, Targeting, Window Edit, Control Prefs) und den Waffenring mit der Bazooka. Jede Seite hat einen Prüfpunkt (`ring-*` für den Ring mit dem gewählten Eintrag, `ring-seite-*` für die Seite). Seiten sind BG-Modus 4 und werden in der Austastung aufgebaut; das Orakel wartet, bis Modus 4 und volle Helligkeit 20 Frames lang stehen. Weapon Skill hat drei Seiten (Swords, Axes, Spears, mit R), Player Status zeigt "R OTHER PLAYER" (die Seite des Hundes steht unten). Targeting ist keine eigene Seite, sondern ein Zielcursor auf dem Feld (Titel "Guardbot"). Die Roboter stehen, solange der Ring offen ist, und bewegen sich zwischen den Seiten weiter; HDMA, IRQs oder Registerwechsel mitten im Bild gibt es auch im Menü nicht.

## Seite des Hundes

Orakel-Schritte 81 bis 85 (`.local/ring-dog`): ab Prüfpunkt 80 (Player Status des Jungen) R, die Seite des Hundes, R zurück. Aufnahme im Ordner `secret-of-evermore-re` (der Ordner von Prüfpunkt 80 muss in `<out>/oracle` liegen, `--from` schreibt ab 81 dorthin):

```
$env:SOE_DOG = "1"
uv run python -m soe.slice --from 80 --out <re-evermore>/.local/ring-dog/oracle
```

`e2e_ring_dog_page_matches_oracle` läuft den ganzen Ablauf bis Prüfpunkt 80, gibt dann die Tasten des Mitschnitts und vergleicht 81, 82, 84 und 85 pixelgleich. Das erste Bild nach dem Aufbau (83) liegt in der Zeit, die das Original im Schwarzen rechnet (docs/plan.md) und wird nur gezeigt. Gemessen: Name `$2234`, Figurenblock `$4F37`, Werte `$0A89` ff., Erfahrung `$0A93`, Stufe `$0A9A`; rechts statt der Ausrüstung "Attack Skill:" (`$C5:2057`) mit Stufe und Prozent der Waffenübung `$0B07` ("1:0", wie im Weapon Skill).

## Seite Action

Orakel-Schritte 81 und 82 (`.local/ring-action`, gleiche Aufnahme wie bei der Seite des Hundes, Prüfpunkt 80 in `<out>/oracle`): Ring auf "Action", B, die Seite.

```
$env:SOE_ACTION = "1"
uv run python -m soe.slice --from 80 --out <re-evermore>/.local/ring-action/oracle
```

`e2e_ring_action_page_matches_oracle` vergleicht die Seite pixelgleich samt OAM. Die Figur des gewählten Felds blinkt (16 Durchgänge, sichtbar ab dem 6. Durchgang der Seite, Mitschnitt run4); wie lange das Original beim Öffnen im Schwarzen rechnet, baut die Engine nicht nach, der Test sucht darum die Phase innerhalb einer Periode. Zeichenfolge, Fenster und Paletten stammen aus dem Ring-Mitschnitt `run4` (`ring.txt`, Bild 20251): Rahmen (1,4 26x9), (1,13 26x9), (1,22 30x4), (27,4 4x9), (27,13 4x9), Ziffernspalten `$8D8578` ff., Figuren `$CB0165` und `$CC1867`, Klammern `$CD335A`, Leisten `$CD3F0A`. Ungemessen: die Tasten, die Grenzen der Spalten (`$0ADE + $0ABA`, `$0B08`) und welches Feld mit dem Ring des Hundes beginnt.

## Stereo und Mono

Orakel-Schritte 82 bis 84 (`.local/ring-stereo`, Prüfpunkt 80 in `<out>/oracle`): Ring auf "Control Prefs", B, dann zweimal Select.

```
$env:SOE_STEREO = "1"
uv run python -m soe.slice --from 80 --out <re-evermore>/.local/ring-stereo/oracle
```

Gemessen: Select kippt Bit 0 von `$306000` (1 Stereo mit Figur `$CD42D7`, 0 Mono mit `$CD42B8`, beide bei (234, 136); am `sram.bin` der Prüfpunkte 82 bis 84: 1, 0, 1) und sendet Befehl `$16` mit dem Y aus `$C5:0008`; die Engine schaltet `PageContext::sound_option` um (ScriptMap, bei Spielständen im Karten-SRAM und im Speicher des Speichermenüs) und gibt den Befehl an den Treiber. Der Start setzt die Tonart auf 1 (Stereo), wenn kein Platz gültig ist (`$808B87`, `GameData`). `e2e_ring_stereo_page_matches_oracle`: 82, 83 und 84 pixelgleich samt OAM, nur 81 (im Schwarzen) wird gezeigt. Nach Prüfpunkt 80 gibt es keine Durchläufe, die Tests zählen Bild für Bild wie die Tasten (`E2eRun::menu_frame_at`). Ob der Befehl `$16` im Treiber etwas hörbar ändert, ist nicht gemessen.

## Using an item

Read in the original and compared with the village recording ([dorf.md](dorf.md), checkpoints 181 to 185: one Petal for the boy). The engine's part is `scene/effect_script`, `scene/field_target` and `scene/script_map_ring`.

### From B to the effect

B on an item goes through the table at `$8EA873`: items 0 to 6 share one routine (`$8E8CA7`), item 7 is the Call Bead (`$8E8D05`), the pouch opens a page.

1. The routine looks for a free effect slot (`$919759`: eight slots of `$40` bytes from `$7E3364`). With none free the ring simply goes on.
2. The target is chosen in the ring, with the mode of the item (`$C500EA`, copied to `$05AD`). It starts at the figure that opened the ring. Y or no possible target goes back into the ring, the item stays in the bag.
3. With B on a target one piece leaves the bag (`$2315` + item), at once and before the effect.
4. The slot gets the caster, the target, the amount (`$C50106`) and its script (`$C500F8`, an offset into the script table `$9180A6`), and the ring closes at once (`$8EAD67`), also when more pieces are left. The effect runs on the map, not in the ring.

| Item | Target | Amount | What it does | In the engine |
|---|---|---|---|---|
| 0 Petals | boy or dog | 40 | gives hit points | yes |
| 1 Nectar | boy or dog | 120 | gives hit points | yes |
| 2 Honey | boy or dog | 300 | gives hit points | yes |
| 3 Dog Biscuit | the dog, only without hit points | none | the dog stands up with 100 hit points, at most his maximum | yes |
| 4 Wings | all | none | not looked into | gap |
| 5 Essence | boy or dog | none | takes away status effects of one kind | yes |
| 6 Pixie Dust | boy or dog | none | a status effect: nothing can hit the figure for 480 passes | gap, status effects are not built |
| 7 Call Bead | | | not looked into | gap |

A gap is reported (`FieldActors::note`), the ring goes on and the item stays in the bag.

- The hit points stop at the maximum, the number over the figure does not: 40 at 9 missing points. A bit of the game state (`$2262` bit 3) adds a quarter; what sets it is not known. The amount ends at 999.
- The item can be used at full health and is gone then.
- The number appears 233 frames after B on the target, together with the hit points. Until then the figure stands still (state bit `$1000`) and damage on the way to it is dropped.

### Who can be chosen

`$8C89F6` tests every figure of the chain with the mode in `$05AD`: `$0004` also off the screen, `$0008` boy and dog, `$0010` enemies, `$0020` figures with state bit 1, `$0040` also held ones, `$0080` also without hit points, `$0400` only the dog, `$0800` only the boy, `$1000` only without hit points, `$0002` one target only. Without `$0002` "all" stands between the last figure and the first one ([Several targets](#several-targets)). With `$0200` all are taken at once: not built, no built item needs it. The entry Targeting uses `$0012`. Only that entry also writes the target for the dog and for shots (`$1451`, `$1453`).

### Effect scripts

The main loop runs every used slot once per pass (`$9198EE`, called at `$8EE465`), after the display list of the figures, before the flying shots and the damage numbers. A script is a list of words in bank `$91`: a command (table `$918000`), then its operands. A command either goes on with the next one in the same pass or ends the pass. The commands the items need:

| Command | Meaning |
|---|---|
| `$02`, `$00` | the animation of the effect, played at the target |
| `$20` | play the animation, a number of passes or until it says it is over (animation command `$5D`) |
| `$28` | wait |
| `$34` | wait until the caster has finished its strike |
| `$36` | sound |
| `$12`, `$14`, `$16` | palette for the effect, palette for the target, own palette back |
| `$18`, `$1A` | start and stop a color cycle on the sprite row |
| `$1C` | blend the rows 1 to 7 of the background to or from another palette; an animation can do it too (animation command `$3E`, in the spell [Storm](thraxx.md#storm)) |
| `$0E`, `$60` | particles flying to the target, `$15CE` counts their passes |
| `$2C`, `$2E` | hold the target, let it go |
| `$42`, `$44` | pause the glow of a charging weapon, go on |
| `$48` | drop damage for the target, take it again |
| `$76`, `$78` | block the ring of the boy, free it |
| `$8A`, `$A4`, `$3C` | give the amount, wake the dog, take away status effects |
| `$3E` | write a word into the slot |

Oddity: the script of the Dog Biscuit ends with command `$3E` and offset `$15CE`. The command writes relative to the slot, so it hits an address `$15CE` behind it instead of the counter of the particles. Assumption: a mistake of the original without a visible effect.

### What is compared

- **Petal:** `village_healing_item_matches_oracle` compares checkpoints 181 to 185. Picture, sprites, tilemap, colors, hit points, state of the boy and the slot are equal.
- **Dog Biscuit:** compared once with a recording of its own, made from checkpoint `jungle-hit` with one Biscuit and a dog without hit points written into the memory. The particles, the bright picture, the dog standing up and his 36 of 36 HP are equal. Not equal was an insect of the map: it follows the random numbers, which already differed before the ring opened. There is no permanent test against that recording, `ring_item_wakes_the_dog` checks the values.
- **Nectar, Honey, Essence:** only read in the original. Nectar and Honey run the script of the Petal with another amount.

## Casting a formula

Read in the original for Flash and compared pass by pass with the cast on a tar skull ([kaefernest.md](kaefernest.md#flash)). The engine's part is `scene/formula` (ingredients, strength, practice), `scene/field_target`, `scene/effect_script` and `scene/effect_ball`.

### From B to the cast

B on a formula goes through the table at `$8EA777`, one routine per formula. Flash is number 15 (parameter `$1E`, twice the number) with the routine `$8E890C`:

1. The number of uses is worked out from the ingredients (`$91CD0B`, the number in the title). With 0 the ring simply goes on, without a sound (`$8EA6CD`).
2. The routine looks for a free slot of the second list (`$919777`: eight slots of `$76` bytes from `$7E3564`). With none free the ring comes back like after Y in the target choice.
3. The target is chosen in the ring with mode `$2010`: enemies, one or several. It starts at the last target (`$05AF`). Y goes back into the ring, nothing is used up.
4. With B on the target the strength is drawn, the practice goes up and the ingredients leave the pouch, in this order (`$91CBB7`).
5. The caster plays the action `$477E` and takes no keys until it is over (`$91CDD1`).
6. The slot gets the caster, the target, the strength and the script (number 6 in bytes of the table `$9180A6`), and the ring closes at once. Every further target gets a slot of its own with the same strength. If the first slot is the last free one, all targets share it; if the slots run out later, the targets left over get nothing (`$8E896D`).

Any other formula is a gap: it is reported (`FieldActors::note`), the ring goes on and nothing is used up.

### Strength, practice and ingredients

- Strength: the factor of the level (`$C5020B`: 2, 4, 7, 11, 15, 20, 26, 32, 39, 46) times the power of the formula (`$C504D1`, 27 for Flash), divided by the number of targets plus one. Half of it is sure, of the other half a random part is added.
- Every cast adds to the practice of the formula (`$2F52` + parameter): 10 percent on the first level, then 5, 4, 3, 2, 2, 1, 1 and 1 (`$C50202`). At 100 the level (`$2F98` + parameter, counted from 0) goes up, the practice starts again at 0 and "Flash now level 1" appears (the text shows the stored number); messages that still wait are dropped. On the last level the practice stands still.
- The two ingredients and their amounts are four bytes at `$C50685` + twice the parameter. The amounts leave the pouch (`$22FF` + ingredient) and are added to a count of everything used so far (`$2FDE` + ingredient).

### Several targets

`$8C8AB7` to `$8C8D7D`. Right of the last figure and left of the first one stand all of them together, with an arrow over each and "Multiple" in the title (`$C51F70`). At most eight are taken. With bit `$2000` in the mode, as for Flash, only the three nearest to the boy, nearest first. The distance is the sum of the halved squares of both axes, with a multiplier for one byte: more than 255 pixels away it is wrong, the engine keeps that. After a cast on several figures the next choice starts at the first one again.

### The effect

The slots of the second list run right after those of the first one. They have the same commands and more words, for a ball that flies. New commands:

| Command | Meaning |
|---|---|
| `$52` | throw the spell back, for figures that can ([thraxx.md](thraxx.md#acid-rain)); the boy's own spells skip it |
| `$04` | the ball starts at the caster: speed, two gains of its steering, its animation |
| `$06` | how many passes the ball may fly (120), and where the script goes on when it never arrives |
| `$5C` | the ball flies until it is at the target |
| `$4A` | the next commands only for some levels of a formula; Flash has a brighter blend of the background on each |
| `$1E` | the damage |
| `$24` | the end: the ball gives its controller back |

- **The ball** (`$919A94`, `$919823`) flies at the target with speed 3. It starts in a random direction and a small controller turns it back to the target, from this comes the bow. There are eight controllers of `$1A` bytes from `$7E3294` on. The animation of the ball moves and draws it (command `$5F`).
- **It arrives** (`$9197E5`) from 8 pixels left to 7 right and from 16 above to 15 below the target, counted with its height.
- **Damage** (`$919C86`): an enemy with resistance r (its value block `+$1D`) takes (64 - r) / 64 of the strength (r is negative for figures that are weak against alchemy, like the Bone Buzzard), boy and dog the strength minus r, at least 1 and at most 999. A blocking figure takes none, like from a blow. There is no pass of delay and no attacker is noted.
- **Palettes**: the display list of the figures is made before the scripts run, so a new palette of a figure shows one pass later.

Known differences: a map change during the flight frees the controller in the engine, in the original it stays taken for good.

### What is compared

- **Flash on a tar skull:** `attacks_flash_cast_matches_recording` opens the ring from checkpoint 194, chooses Flash and the target with the keys of the recording and compares the 402 passes after it: every figure, both lists of effect scripts, hit points, sprites, colors and sounds, and the pixels in all pictures the recording has (frames 69143 to 69340). Left out are the numbers of the sprite tiles: they depend on what the ring showed before the checkpoint.
- **Only read in the original:** a cast on several enemies, the next level with its message, a ball that never arrives, damage to boy and dog. `ring_formula_*`, `ring_targeting_takes_the_three_nearest`, `fight_spell_damage` and `built_messages_match_original_code` check the values.
