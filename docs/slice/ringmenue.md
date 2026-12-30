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

`$8C89F6` tests every figure of the chain with the mode in `$05AD`: `$0004` also off the screen, `$0008` boy and dog, `$0010` enemies, `$0020` figures with state bit 1, `$0040` also held ones, `$0080` also without hit points, `$0400` only the dog, `$0800` only the boy, `$1000` only without hit points, `$0002` one target only. Without `$0002` "all" follows after the last figure, with `$0200` all are taken at once: both are not built, no built item needs them. The entry Targeting uses `$0012`. Only that entry also writes the target for the dog and for shots (`$1451`, `$1453`).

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
| `$1C` | blend the rows 1 to 7 of the background to or from another palette |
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
