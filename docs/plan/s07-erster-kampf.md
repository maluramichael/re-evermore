# S7: Erster Kampf: die beiden Roboter

Fertig, wenn: gleiche Treffer und Schäden bei gleichen Eingaben, besiegbar. Stand in Kurzform in [plan.md](../plan.md).

- Gleich bis zur Siegesszene: Angriff, Hieb, Trefferwurf, Schaden, Reaktion, Munition, Geschosse (`scene/fight`, `scene/effects`), Gegnerlogik (`scene/monster`, `$8FD2F5`), Werte nach Stufe und Waffe (`combat/party_values`, `$8F8388`), Todesskript, Erfahrung, Geld, Beute und Entfernen (`$8CD232`, `$8F827A`, `$8F8669`, `$8FB28F`), HP-Zahlen und Ladezeile (`$8F911A`, `$8F8ABA`), Schadenszahlen (`scene/numbers`, `$90D800`), Blinken und Klang der vollen Ladung (`scene/charge_glow`, `$8F950B`)
- E2E 93 bis 97 pixelgleich und Pflicht, an 93 und 94 die HUD-Zeilen byte-gleich (übriges VRAM und höchstens ein OAM-Byte weichen ab, ohne sichtbare Wirkung: dieselben Sprite-Zeichen in anderen Plätzen, unveränderte Zeichen der Titelkarte, vier Spalten in Zeile 3 der BG-Tilemaps)
- Ab Prüfpunkt 73 stimmen Lieder, Werte, Zähler, Figurenkette und Klänge je Durchlauf (`tests/e2e_fight.cpp`)
- `tests/test_fight.cpp` vergleicht jedes Bild 21239 bis 22289 und OAM, Sprite-Zeichen, HUD-Zeilen und OBJ-Farben an 7 Bildern
- Alles mit den Prüfnähten Zufall und Weite der Wegsuche (`$8F97C8`), beides hängt an der Rechenzeit des Originals
- Offen: im ersten Kampf nie erreicht und nicht nachgebaut: Stufenaufstieg (`$8F8310`), Meldung zum Geld (`$8F8692`), Warnklang bei wenig HP (`$8F8A55`), Ladestufen über `$400`
