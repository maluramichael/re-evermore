# S10: Dschungel: rumlaufen

Fertig, wenn: Bild und Bewegung gleich. Stand in Kurzform in [plan.md](../plan.md).

- Gleich bis zum Ende des Orakellaufs: E2E 106 bis 123 in Bild, Registern, VRAM, CGRAM und OAM gleich und Pflicht, bis auf vier Wörter der BG1-Tilemap an 112 bis 122 (Rest im Spaltenpuffer `$0900`, unsichtbar, `kE2eAllowed`; Pflicht nur mit den Mitschnitten `field/trace-s11` und `fight/jungle-s11`)
- Gegner handeln nach Typ (`$8FCB75`: Läufer `$8FD2F5`, Pflanze `$8FD6A5`, Flieger `$8FD4A5`), Sichtprüfung `$8FDC4F`, gerahmte Fenster fahren auf und zu (`$8CB097`, `$8CB1AC`), geworfenes Geschoss (`$90DEBF`), Angriff des Hundes (`$8FD07F`)
- Je Durchlauf sind alle wie `passes.txt` (Pflicht)
- Die Ursachen der früheren Abweichungen:
  - Ein neu belegter Steuerblock steht auch in DP `$4E` (`$8F9846`, `$8F9884`), woraus ein Gegner ohne eigenen Block auf dem Heimweg liest (`$8FDAAD`)
  - Die Prüfnaht der Wegsuche lief zu wenige Runden (`search.txt`)
  - Gerahmte Fenster fuhren nicht auf, dadurch endete das Textskript fünf Durchläufe zu früh (`+$3E` des Jungen)
- `+$84` einer Figur ist der Sortierschlüssel der Anzeigeliste (`$8FC708` aus `$8FC5B3`), gelesen nur von den noch nicht gebauten Effektbildern in Bank `$91` (`$919BEC`, `$91A694`). Die Engine führt ihn nicht im Spielzustand, die Ausgabe sortiert selbst
- Angriff von Hund, Pflanze und Flieger sind gegen zwei Mitschnitte verglichen, jede Figur Wort für Wort (`tests/test_attacks.cpp`, [slice/kampf.md](../slice/kampf.md)), das geworfene Geschoss gegen den Stockwurf des Orakellaufs
- Dabei neu: der Stich der Flieger (Angriffsart `$0E`, `$8FB788`), die Waffenübung nach einem tödlichen Treffer (`$8F9714`, `$8F9787`) und die Ladung des Hundes aus dem laufenden Takt (`$8FD087`, vorher die vom Takt davor)
- Every figure of the chain is compared word by word after each of the 3855 passes of the run (`JungleCheck::blocks`, all but the sort key `+$84`), and the timer `$0E9A` from the seam on
- Thrown projectiles `$90:D9F9`, `DA11`, `DA59` and the messages the game builds itself (weapon level `$8F973A`, dog attack `$8F979D`, money `$8F8692`, level `$8F8344`/`$8F8519`) are compared with the code of the original: `tools/oracle/rom_run.py` runs the routines in a small 65816 interpreter, `tests/test_built_message.cpp` holds the results. No recording of the running game shows them yet
- Tod von Junge und Hund und Game Over gebaut ([slice/tod.md](../slice/tod.md)). Gegen vier Mitschnitte verglichen (Dschungel: Hund, Junge, beide; erster Kampf: Junge): Werte von Junge und Hund je Durchlauf, Blendstufen, Musikkommandos, einzelne Bilder (`tests/test_death.cpp`), alles übrige nur aus dem Code
- Nicht gebaut: Wiederbelebung und Zustände beim Tod (`$919759`, `$91BA16`, brauchen die Alchemie), Effekt des Stufenaufstiegs (`$8F911A`)
