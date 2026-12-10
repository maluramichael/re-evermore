# Orakel starten

Im Ordner `secret-of-evermore-re`, mit `MESEN` auf die portable Mesen-Installation:

```
$env:MESEN = "<Repo-Ordner>/.local/tools/mesen/Mesen.exe"
uv run python -m soe.slice                 # ganzer Lauf ab dem Einschalten, ersetzt alle Prüfpunkt-Ordner
uv run python -m soe.slice 19              # bis einschließlich Prüfpunkt 19 (Nummer oder Name)
uv run python -m soe.slice 30 --from 19    # ab dem Spielstand von Prüfpunkt 19 weiter bis 30
uv run python -m soe.slice --shots 10      # zusätzlich alle 10 Frames ein Bild nach trace/ (Erkundung)
uv run python -m soe.slice --watch 9CCC3A  # Erkundung: jedes Lesen/Ausführen der Adresse nach watch.csv (Frame, Position, Karte)
```

Mesen läuft dabei nur über `soe.mesen.run`, das eine rechnerweite Sperre hält (nie zwei Emulatoren gleichzeitig) und Mesen ohne Fenster mit niedriger Priorität startet. Ein Lauf bis zur Namenseingabe dauert etwa eine Minute, der ganze Slice bis in den Dschungel etwa 15 Minuten (der Rechner arbeitet nebenher, Mesen läuft mit niedriger Priorität). Mesen beendet sich nach `--timeout` Sekunden selbst (Standard im Treiber 1800). Lua-Fehler landen in `error.txt` und beenden den Lauf, das Mesen-Protokoll steht in `mesen.log`.

Der Treiber setzt drei Mesen-Schalter, ohne die der Lauf nicht reproduzierbar ist (nur über die Kommandozeile, die portable `settings.json` bleibt unverändert):

- `--snes.ramPowerOnState=AllZeros`: Mesen füllt WRAM, VRAM, ARAM und SRAM beim Einschalten sonst mit Zufallswerten, und der Ablauf verschiebt sich dadurch von Lauf zu Lauf (gemessen: bei zwei Läufen mit Zufalls-RAM laufen Laden von Karte 97, Start von Lied 1 und die Titel-Einblendung ab Frame 390 um einen Frame versetzt; zwei Läufe mit Nullen sind in allen RAM-Spalten der Spur gleich).
- `--snes.port1.type=SnesController`: die portable `settings.json` hat keinen Controller an Port 1, dann wirkt `emu.setInput` nicht.
- `--snes.disableFrameSkipping=true`: bei Höchstgeschwindigkeit überspringt Mesens PPU das Zeichnen einzelner Frames nach einer Uhr (`SnesPpu`, `_frameSkipTimer`); im Bildpuffer steht dann noch ein älteres Bild. Gemessen: zwei Läufe mit gleichen Speicherabzügen hatten an 20 von 73 Prüfpunkten verschiedene Bilder; mit dem Schalter waren die Bilder der Prüfpunkte 1 bis 30 in zwei Läufen gleich (mehr wurde mit Schalter nicht doppelt gefahren).

Das SRAM wird beim ersten Befehl des Spiels (Reset-Vektor `$8020`) auf Nullen gesetzt, mit `--sram datei` stattdessen mit einem eigenen Abbild. Das ist nötig, weil Mesen das SRAM beim Beenden nach `.local/tools/mesen/Saves/` zurückschreibt und jeder Lauf sonst mit dem Stand des vorigen Laufs (auch anderer Werkzeuge) startet. Mit leerem SRAM geht START im Titel direkt zur Namenseingabe; das Titelmenü mit "Laden" braucht einen gültigen Spielstand (siehe [speichern-laden.md](speichern-laden.md)).

Mesen2 läuft unsichtbar mit `--testRunner --noAudio`, aber nur mit einer portablen `settings.json` neben `Mesen.exe` (sonst zeigt Mesen vor dem Testrunner den Einrichtungsassistenten) und `"Debug":{"ScriptWindow":{"AllowIoOsAccess":true}}` (sonst haben Lua-Skripte kein `io`/`os`). Liegt unter `.local/tools/mesen`.
