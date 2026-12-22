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
