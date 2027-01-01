# Takt

Aus `timeline.csv` (zusammenhängende Abschnitte) und `trace.csv`, Frames bei 50 Hz:

| Abschnitt | Frames | Dauer |
|---|---|---|
| Schwarz nach dem Einschalten (Austastung bis Frame 29) | 0-29 | 30 |
| Squaresoft-Logo: Einblenden in 4-Frame-Schritten 68-144, Ausblenden in 8-Frame-Schritten 146-298 | 30-309 | 280 |
| Austastung, Laden von Karte 97 (geladen ab 387), Lied 1 ab 422 | 310-506 | 197 |
| Titel: Einblenden 507-521 (Helligkeit +1 je Frame), Kameraschwenk bis 1545, Blitz ab 1635, Schriftzug 1795, Copyright 1884-2033, "Press START" ab 2121 | 507-2153 | 1647 |
| Titel ausblenden (Helligkeit -1 je Frame 2157-2170), Austastung 2171-2272, Lied 22 ab 2187 | 2154-2272 | 119 |
| Namenseingabe: Einblenden 2273-2287, Eingabe bis 2601, Ausblenden | 2273-2618 | 346 |
| Vorspann Podunk 1965 (Karte 49, Lied 29 ab 2647) | 2619-5117 | 2499 |
| Villa 1965 (Karte 2), Explosion mit Lied 40 ab 7305, "Thirty years later..." | 5118-7766 | 2649 |
| Kino und Straße 1995 (Karte 50, Lied 38 ab 7787) | 7767-9263 | 1497 |
| Villa 1995 (Karte 3) | 9264-12551 | 3288 |
| Labor (Karte 70, Lied 23 ab 12581), Teleport mit Lied 40 ab 14989 | 12552-15224 | 2673 |
| Omnitopia (Karte 70, Lied 29 ab 15225), allein mit Lied 23 ab 18964 | 15225-19181 | 3957 |
| erste spielbare Karte bis zum Behälter, Bazooka mit Lied 61 ab 19291 | 19182-19738 | 557 |
| Kampfmusik (Lied 45) ab 19739, Roboter, Kampf mit Ringmenü-Rundgang | 19739-22289 | 2551 |
| Sieg (Lied 26) | 22290-22607 | 318 |
| zweite Welle (Lied 46), Fluchtkapsel mit Textboxen | 22608-24180 | 1573 |
| Flug: Austastung und Aufbau 24181-24336 (Lied 39), sichtbar 24337-24832, Ausblenden bis 24845 | 24181-24845 | 665 |
| Absturz: Lied 40, Austastung, Karte 56 geladen ab 24941, Lied 9 ab 25002 | 24846-25080 | 235 |
| Dschungel (Karte 56): Einblenden ab 25081, Textboxen, Kontrolle ab 27236 | 25081-27328 | 2248 |

Den Flug selbst (jeder Durchlauf, DMA, Tonports, VRAM und WRAM in den Bildern 24181 bis 25090) hat ein eigener Mitschnitt ab Prüfpunkt 101 aufgezeichnet: `.local/field/flight/` (`run_trace.py`, `flight_trace.lua`). Die Flugschleife `$80C284` läuft ab Bild 24328 einmal je Bild, ohne HDMA: eine flache Mode-7-Ebene je Bild.

Die Helligkeitsrampen laufen über INIDISP (`ppu_regs.inidisp`), das Squaresoft-Logo dagegen über die Palette bei voller Helligkeit. Der Flug erreicht nur Helligkeit 14.

## Durchläufe der ersten Karte (Uhr von 72 bis 101)

Ab Prüfpunkt 72 verliert das Original Takte (Zähler `$0B19` gegen Bild): 76 Durchläufe nach dem Knopf am Behälter (Bild 19368, Skript mit Lied-Laden bei ausgeschaltetem NMI), dazu 1 bei 19386 und 19507, 2 bei 19652, 90 bei 19830 (Kampfmusik und Klappen), 2 bei 20141; danach große Lücken in den Seiten des Ringmenüs (eigene Schleife ohne Zähler: 144, 239, 117, 161, 162, 134 zwischen 20302 und 21239), 71 bei 22362 (Siegmusik) und 85 bei 22694. Die Uhr der Tests (`tests/test_e2e.cpp`, `PassClock`) liest den Mitschnitt der Durchläufe aus `.local/field/trace-map70/passes.txt`, erzeugt im Ordner `secret-of-evermore-re` mit:

```
$env:MESEN = "<Repo-Ordner>/.local/tools/mesen/Mesen.exe"
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-map70 <re-evermore>/.local/oracle 101 72-erste-spielbare-karte
```

(Das Orakel läuft ab dem Spielstand von Prüfpunkt 72 mit denselben Eingaben bis Prüfpunkt 101, den letzten auf Karte 70, eine Mesen-Instanz, gut eine Minute.) Derselbe Aufruf mit `trace-slice` als Ordner und `123` statt `101` zeichnet die Durchläufe bis in den Dschungel auf (gut zwei Minuten); die Tests nehmen `field/trace-slice`, wenn es sie gibt. Die Engine ruckelt nie: verglichen wird Durchlauf für Durchlauf über den Zähler `$0B19` beider Seiten (ein Skriptbefehl, der ein Bild wartet, bringt ein Bild ohne Durchlauf), Tasten und Prüfpunkte aus dem Bild F des Orakels gehören zu dem Durchlauf, der bis F begonnen hat (`tests/test_e2e.cpp`, `E2eRun::run_to_field`). Den Zufall vor den Figuren jedes Durchlaufs setzt der Vergleich aus `trace.csv` (`GameSetup::map_seam`). Ohne den Mitschnitt sind die Prüfpunkte ab 75 nur Bericht.

Bis auf Karte 92 (Prüfpunkt 133) heißt der Ordner `field/trace-s11`: derselbe Aufruf mit `raptor-schritte` statt `101`.

Im Dschungel (106 bis 133) braucht der Vergleich dazu aus `.local/fight/jungle-s11` den Zufall vor den Figuren (`rng.txt`), die Runden der Leerlaufschleife (`search.txt`, ohne sie sind 106 bis 133 nur Bericht und der Fall zählt als übersprungen) und die WRAM-Abzüge je Bild (`frames.bin`: einmal der Zeitgeber `$0E9A`, Halter des Jungen, geworfener Stock), im Ordner `secret-of-evermore-re` erzeugt mit:

```
uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/jungle-s11 <re-evermore>/.local/oracle 105-absturz raptor-schritte CMB_FROM=24939 CMB_TO=28982 CMB_DUMP=0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,4E89-50A6,6387-66FF,1460-146F
uv run python <re-evermore>/tools/oracle/search_count.py <re-evermore>/.local/fight/jungle-s11 <re-evermore>/.local/oracle 105-absturz raptor-schritte
```

Die Leerlaufschleife `$8F97C8` kommt im Dschungel bis zu 540 Runden je Bild weit. Mit weniger Runden steht in den Steuerblöcken etwas anderes, und DP `$4E` zeigt auf einen anderen Block: Gegner ohne eigenen Block fliegen dann anders heim (`$8FDAAD`). Gezählt wird je Aufruf der Schleife (`tools/oracle/idle_loop.lua`), nicht je Bild: ihre letzte Runde kann nach dem Bildende beginnen.

### Why the timer `$0E9A` needs a seam

`$8FDBDE` counts `$0E9A` down in every figure pass. When it runs out it draws twice: the new duration (`$3C` to `$13C`) and `$0E98`, a height. Only the animation opcode `$44` (`$9086D9`, birds and flying skulls) reads it: a figure at or above that height keeps its picture one frame longer. In the jungle no figure uses it, there the only effect of the timer is the two extra draws.

- **The original never stops it.** Checkpoints 97, 98 and 99 all show `$4F`, but the pass counter between 98 and 99 is 205 passes further. Starting from the random state in `trace.csv` (frame 23200), the timer runs out in pass `$4E6C`, draws `$CC` and `$02A0`, and is back at `$4F` at checkpoint 99 by chance.
- **The engine leaves it out in the title and the intro** (`ActorEngine::tick_standing`), so it is still 0 at checkpoint 72, where the original has `$D2`. Each new duration depends on how far the idle loop has turned the random state, which the engine does not reproduce. Counting it there anyway only moves other draws: one title frame gets a different OAM byte and the run up to the jungle fails 14 checks.
- **From the seam on it is the original's.** Set once in the first pass of the jungle, it matches `frames.bin` in all 3854 passes after it, every reload included.
