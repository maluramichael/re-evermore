# Eingaben

Alle Eingaben stehen in `STEPS` (`trace.csv`, Spalte `held`, zeigt sie je Frame). Bis zur ersten spielbaren Karte:

- Frame 2153-2154: START im Titel, 30 Frames nachdem "Press START" steht (Skript `$93E753`). Ohne Eingabe blendet der Titel ab Frame 2601 aus (schwarz ab 2615) und die Demo beginnt, siehe [Demo](#demo).
- Frame 2289-2590: Name "Boy" in der Namenseingabe. Das Raster hat 18 Spalten, der Cursor steht in `$7E03DB` (Zeile * 18 + Spalte, Start auf "Ok" = 71), der Name als ASCII ab `$7E2210`. Das Orakel tippt das Steuerkreuz 2 Frames an, bis der Cursor auf dem Buchstaben steht, dann B, bis der Buchstabe im Puffer steht. Ein leerer Name wird mit START nicht angenommen.
- Frame 2600-2601: START beendet die Namenseingabe.

Danach läuft der Vorspann ohne Eingabe, auch alle Textboxen. Ab der ersten spielbaren Karte (Runde 2):

- Frame 19235-19273: zum Behälter rechts der Plattform laufen (oben, dann rechts, `walkTo`), Frame 19275-19276 B: "Received Bazooka". Danach läuft ein Skript (Probeschuss "Cool!", Kampfmusik, Bodenklappen, zwei Guardbots, "This does not look good!") bis Frame 20154 ohne Eingabe.
- Frame 20157-21218: Ringmenü. Y öffnet den Ring, links/rechts drehen, unten wechselt zum Waffenring, B öffnet die Seite des Eintrags, R blättert in Weapon Skill, Y schließt. Das Orakel erkennt Ring und Seite am Menütitel `$7E05B1` (ASCII, zum Beispiel "Player Status", "Swords", "Guardbot", "Bazooka") und an DP `$09` (1, solange der Ring selbst offen ist); Seiten sind BG-Modus 4.
- Frame 21219-22228: Kampf. Das Orakel stellt sich in eine Linie mit dem Roboter (Abstand auf einer Achse höchstens 10 Pixel), schaut ihn an und schießt mit B höchstens alle 40 Frames.
- Ab Frame 22229 läuft wieder alles von selbst: Sieg, zweite Welle, Fluchtkapsel, Flug, Absturz, Dschungel bis zur ersten Textbox.
- Frame 25455-27232: B alle 148 Frames für die 13 Textboxen im Dschungel.
- Frame 27238-27328: die ersten zwei Wegpunkte der Route Richtung Ausgang (links, dann oben).
- Frame 27329-27490: L 100 Bilder halten, dann R 60 (der Hund wittert, kein anderer Effekt).
- Ab Frame 27510: zwölf Wegpunkte zum Ausgang im Nordosten (`walkTo`, die Punkte stehen in `STEPS`), dann nach oben, bis Karte 92 lädt. Die Punkte stammen aus einer Suche mit dem Bewegungscode der Engine, die die Pflanzen meidet. Unterwegs verliert der Junge einmal 6 HP; der Lauf kämpft nicht.
- Auf Karte 92 ohne Eingaben, bis die Skriptliste 30 Bilder leer ist, dann nach oben bis y 320.

## Demo

What the original does when nobody presses START on the title. Read in the ROM and recorded without input. The engine plays it (`engine/scene/intro.h`), `tests/test_demo.cpp` compares it with the recording pass by pass; Esc skips it like every film.

**From the title to the demo.** The title script sleeps 480 passes at `$93E753`, sets flag `$49A` ("demo"), fades picture and music out and sets flags `$494` and `$495`. With `$493`, which it set at its start, that ends the map loop (`$8EE514`). The main program tests `$49A` at `$808BED`: when it is set, there is no name entry and no load menu, `$808C70` starts a new game on the first map (word at `$938002`: 49). The enter script of map 49 (`$93E812`) tests the flag too and calls the start of the demo, `$93D35B`. Map 49 itself is never seen, the screen stays off.

**Prologue or recorded buttons? Neither.** The demo has scripts of its own, there is no list of buttons anywhere. `$93D35B` locks boy and dog (`$A9` with value `$12`), sets the scene counter `$2439` to 0, starts song 37, sets flags `$493` and `$494` and changes to map 24. In every map of the demo the ordinary enter script asks for flag `$49A` and then runs a branch that places boy and dog and walks them with script commands:

| Scene | Map | Demo branch |
|---|---|---|
| 1 | 24 | in the enter script, from `$94D759` |
| 2 | 10 | `$97BBC7` |
| 3 | 25, then 26 | `$9ADC6C`, which changes to map 26 itself; `$9ADF57` |
| 4 | 16 | `$9A867B` |
| 5 | 84 | `$9CA378` |

The branches of maps 10, 25, 26, 16 and 84 also write the variables `$2441` and `$2443` (assumption: weapon of the boy and shape of the dog; the shape fits the pictures).

**The order** is in the shared script `$93D381` (`CALL_SUB $59`), which every scene calls at its end. It fades out, adds 1 to `$2439`, shows a page of names (texts 418 to 433, 240 passes including the fade-in, `$93D323`) and changes the map: 1 to map 10, 2 to map 25, 3 to map 16, 4 to map 84. The enter scripts of maps 22, 56, 63 and 91 have a demo branch as well, but nothing in this chain leads there (assumption: left over).

**The end.** With `$2439` = 5 the last page of names follows, then the script lowers the music volume from 255 by 4 per pass on the black screen (`$93D437`) and runs opcode `$AB` (`$93D452`, handler `$8CECB2`): a jump to the soft reset `$8084C9`. The logo, the title and, without START, the demo run again. Unlike after switching on, any button but the cross skips the logo then (mask `$F0F0` in `$0E6B`, `$80B5B1`; read, not run).

**Buttons during the demo.** Only START does something: every pass of the main loop (`$8EE3FB`) sets flag `$495` when `$493` is set and START is newly pressed. `$494` is set as well, so the map loop ends after that pass. `$808C83` finds `$49A` set, clears it and goes on at `$808BB5`, the same way as after START on the title: name entry, or the load menu when the SRAM holds a save. Pressed on map 10 in frame 3609, the picture fades out and the name entry stands at full brightness in frame 3744 (recorded with an empty SRAM, `.local/demo-start`; the load menu is only read). All other buttons were tapped in turn from the title to map 25: the scenes change in the same frames and the boy takes the same steps. Villagers, enemies and the dog move differently, because the random numbers already run differently on the title then (compare the pictures of a scene only with the same inputs).

Checkpoints of the recording (`.local/demo`, local; steps 1 to 16 are the title as in the other runs):

| Checkpoint | Frame | Map | What |
|---|---|---|---|
| `17-demo-start` | 2786 | 24 | start of the demo: first pictures at full brightness (fade-in from 2771) |
| `18-demo-names-1` | 3194 | 24 | executive producer, producers |
| `19-demo-map-10` | 3608 | 10 | 100 frames after full brightness |
| `20-demo-names-2` | 3802 | 10 | programmers |
| `21-demo-map-25` | 4146 | 25 | 40 frames after full brightness |
| `22-demo-map-26` | 4358 | 26 | 100 frames after full brightness |
| `23-demo-names-3` | 4539 | 26 | artists |
| `24-demo-map-16` | 4905 | 16 | 100 frames after full brightness |
| `25-demo-names-4` | 5206 | 16 | composer |
| `26-demo-map-84` | 5590 | 84 | 100 frames after full brightness |
| `27-demo-end` | 5889 | 84 | end of the demo: the last page of names; black from 6128, soft reset at 6196 |
| `28-demo-logo` | 6226 | 0 | the logo again: screen on, letters still black |
| `29-demo-title` | 6644 | 97 | the title is back at full brightness, 6123 frames after the first time |

Record it again in the folder `secret-of-evermore-re` (about 10 minutes, see [orakel-starten.md](orakel-starten.md)); `$env:SOE_DEMO = "start"` presses START on map 10 instead:

```
$env:SOE_DEMO = "1"
uv run python -m soe.slice --out <re-evermore>/.local/demo
```

Two runs from power-on gave the same 355 files (`diff -r`), the dumps, pictures, savestates and `trace.csv`.
