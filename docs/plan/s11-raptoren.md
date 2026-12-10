# S11: Aus dem Dschungel zur Karte der Raptoren (92)

Fertig, wenn: Bild gleich, Spieler steuert dort. Stand in Kurzform in [plan.md](../plan.md).

- Gebaut: L/R gehalten (Wittern, `$8FCFAD`), Ausgang und Kartenwechsel 56 nach 92 samt HUD des Laders (`$9092B1`), Eintrittsskript von 92 mit `$7A`, `$87`, `$86` und den Geldbefehlen `$7C`/`$84`
- E2E 124 bis 133 in Bild, Registern, VRAM, CGRAM und OAM gleich und Pflicht
- Im durchgehenden Ablauf alle 3855 Durchläufe der Karten 56 und 92 wie `passes.txt`, ab 128 für sich noch einmal 325 (`e2e_jungle_exit_matches_oracle`)
- Dafür nötig: der Kartenlader setzt `$23C5` auf `$2000` (`$908EEE`), sonst stand jede schwebende Figur mit Priorität 3 vor allem
- Die Prüfnaht setzt einmal den Zeitgeber `$0E9A` ([slice/takt.md](../slice/takt.md))
- Zutaten an den Fundstellen aufheben (B davor, Skripte `$93A44C`/`$93A482`) läuft und meldet den Fund, ist aber nicht gegen das Original verglichen
- Der Hinterhalt ist am Orakel ([slice/hinterhalt.md](../slice/hinterhalt.md))
- Dorf (Karte 37) und Hütte des Alchemisten (Karte `$51`) bis zum Ende des Unterrichts samt Speichern, Hundename und Alchemie-Seite ($63): Prüfpunkte 138 bis 152 am Orakel ([slice/speichern-laden.md](../slice/speichern-laden.md))
