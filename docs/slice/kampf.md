# Kampf und Angriffe

## Kampf

Der erste Kampf (Karte 70, Lied 45) beginnt bei Frame 20155, wenn das Skript endet (DP `$82` = `$1E`). Die beiden Guardbots liegen in den Monster-Slots 2 und 3 der Tabelle ab `$7E3DE5` (Einträge `$8E` = 142 Byte, Position X/Y bei +`$1A`/+`$1C`, HP bei +`$2A`, wie beim Jungen ab `$7E4E89`). Beide haben 30 HP, der Junge 30.

Treffer erkennt das Orakel daran, dass ein HP-Wert (Junge, Hund `$7E4F37`, Monster-Slots 0-29) gegenüber dem Vorframe sinkt. Jeder Treffer steht mit den vier Wörtern des Zufallsgenerators (`$0133`-`$0139`, Schrittroutine `$80859B`: Rotieren und Addieren, Bezeichnung in `labels.md` noch mit Fragezeichen) und der Zahl der Zufallsschritte im selben Frame in `hits.csv` und unter `hits` im nächsten Prüfpunkt. Im Lauf:

| Frame | Wer | HP vorher | HP nachher | Schaden | rng | Schritte |
|---|---|---|---|---|---|---|
| 21421 | Junge | 30 | 29 | 1 | `CBA1D764B0EFCE81` | 3 |
| 21581 | Roboter 1 (Slot 2) | 30 | 0 | 30 | `4194F52F603F68EE` | 5 |
| 21948 | Roboter 2 (Slot 3) | 30 | 26 | 4 | `BD70A1137A83E242` | 4 |
| 21988 | Roboter 2 | 26 | 23 | 3 | `7DF172877AF2AAC8` | 4 |
| 22028 | Roboter 2 | 23 | 18 | 5 | `B1010B3327FBE39D` | 4 |
| 22068 | Roboter 2 | 18 | 14 | 4 | `287AA2221ECD8A49` | 5 |
| 22148 | Roboter 2 | 14 | 6 | 8 | `E21CD724AB1FDF35` | 4 |
| 22188 | Roboter 2 | 6 | 2 | 4 | `4B8225CCD7F80E77` | 5 |
| 22228 | Roboter 2 | 2 | 0 | 2 | `4939CF9B2C638DBF` | 4 |

Der erste Schuss traf mit voller Ladeleiste; das Spiel zeigt dabei eine dreistellige Schadenszahl (in einem Erkundungslauf "156"), das HP-Feld fällt aber nur bis 0. Die übrigen Schüsse kamen alle 40 Frames bei halb voller Ladeleiste. `hits.csv` enthält außerdem Einträge mit `hp_before` 1 außerhalb des Kampfs (Frames 1751, 8790, 9375, 23686): Objekte der Zwischenszenen, die entfernt werden, keine Treffer. Während der Zwangsaustastung zählt das Orakel nicht (Kartenwechsel setzen die Slots zurück). Ob die vier Wörter wirklich der einzige Zufall im Schaden sind, ist nicht geprüft; geprüft ist nur, dass sie und die Zahl der Schritte bei gleichen Eingaben gleich bleiben.

## Angriffe im Dschungel

Der Orakellauf greift niemanden an. Zwei Mitschnitte ab Prüfpunkt 123 (`tools/oracle/death_probe.py`, Kommandos im Kopf von `tests/test_attacks.cpp`, Ablage `.local/attacks/<Fall>`):

- `plant`: der Junge steht neben der Pflanze. Sie trifft ihn (`$8FD6A5`), der Hund greift sie an (`$8FD07F`) und besiegt sie.
- `flyers`: dazu zwei Flieger, deren Lage und Leine das Lua-Skript so setzt, dass sie neben dem Jungen stehen (`$8FD4A5`). Ihr Stich ist die Angriffsart `$0E` (`$8FB788`): Schaden ohne Reaktion (`$8FC0D8`).

`tests/test_attacks.cpp` vergleicht je Durchlauf alle Figuren der Kette Wort für Wort (außer `+$84`), die belegten Geschossplätze, Erfahrung und Geld, dazu die Klänge. Das geworfene Geschoss (`$90DEBF`) ist der Stock, den der Junge im Orakellauf wirft; seine 58 Durchläufe vergleicht `tests/test_e2e.cpp`. Die anderen Wurfsätze (`$90:D9F9`, `$90:DA11`, `$90:DA59`) kommen bis dahin nicht vor; `tests/test_built_message.cpp` vergleicht sie mit den Routinen des Originals, die `tools/oracle/rom_run.py` ausführt (Tempo, Durchläufe, Scheitel, Ende, Stärke).

## The tar skull: control type `$0E`

Enemy type `$0A` (record `$8ED4D2`) stands on maps 103 and 22. It never leaves its place, only its head comes over on a neck of bones. Three things work together.

### The slot for its segments

Bit 0 in `+$07` of the character record asks for a slot when the figure comes into view (`$8FC458`): the first free of ten at `$58AF`, `$82` bytes each. The slot is cleared (`$8FC4E9`), its first word becomes the address of the figure, and `+$86` of the figure the address of the slot. When the figure leaves the display chain (out of view or defeated, `$8FC4A9`), the first word is 0 again and the slot is free.

With all ten taken the figure stays hidden and tries again at its next sight check. The two counts of shown and waiting figures (`$1072`, `$1074`) have moved by then and are not put back. The engine keeps that.

| Slot | |
|---|---|
| `+$00` | the figure, 0 = free |
| `+$02` | number of segments, the tar skull has eight |
| from `+$04` | `$0E` bytes per segment, the head first |

| Segment | |
|---|---|
| `+$00` | picture, 24 bit pointer to a metasprite |
| `+$03` | added to the sorting key of the figure, signed |
| `+$04`, `+$05` | steps left, x and y |
| `+$06`, `+$08` | place relative to the figure, x and y: a byte of fraction, a signed byte of pixels |
| `+$0A`, `+$0B` | speed, x and y |
| `+$0C`, `+$0D` | target, x and y |

### Its animation

Three commands of the animation scripts work on the slot, and nothing else moves the neck:

- `$57` (`$908872`, `$8FC997`): the number of segments, then runs of a length and a picture until all have one.
- `$59` (`$9088B3`, `$8FC873`): sends one segment to a target: its offset in the slot, sorting, steps for x and y, target.
- `$58` (`$908880`, `$8FC89A`): one step of all segments. With fewer than three steps left a segment is put on its target. Otherwise the count goes down by one, and the step is the way still to go times a factor plus the speed times another factor, both looked up by the steps left (`$8FCAAD`, `$8FC9E5`, in 1/256). The new speed is a sixteenth of the step, rounded. Then the place of the head goes to `+$42` and `+$44` of the figure: there it hits, and there it can be hit.

With drawing kind 4 (`+$82`) the segments are drawn in place of the figure's own picture (`$8FC6F6`, `$8FC801`), all with the attributes of the figure.

### Its behaviour

`$8FD6BF`, once per pass, unless a script or a running animation holds it:

1. With a charge (`+$2E`) below `$0400` it does not attack.
2. It draws a random byte. At `+$15` of the record (4) or more it does not attack.
3. It looks at the controlled figure only (`$0F44`). At `+$13` of the record (70) pixels or more on one of the axes it does not attack. It does not ask for the HP of its target.
4. It turns to the target, in eight directions: diagonal when neither axis is twice as long as the other (`$80ADEF`), and attacks (`$8FDBC7`, shared with the other enemies).

When it does not attack it starts its walking action (`$90824B`).

`tests/test_attacks.cpp` compares the whole fight of [kaefernest.md](kaefernest.md) pass by pass: every word of all figures in the chain (except `+$84`), the ten slots, experience, money, sounds, the sprites on screen, and the picture in the frames that have one. In that fight the tar skull only ever turns to the right, so the other directions are checked against the code alone.
