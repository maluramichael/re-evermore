# Was der Slice braucht

Karten (Debugnamen aus `assets/maps/map_names.json`; die Zuordnung Name zu Nummer ist laut `soe/maps.py` nicht verifiziert, passt hier aber zu den Bildern):

| Karte | Debugname | Szenen | Einstiegsskript (`soe.script.enter_script_addr`) |
|---|---|---|---|
| 97 | Secret of Evermore | Titel, Namenseingabe | `$93E48C` |
| 49 | intro | Podunk 1965 (Sepia) | `$93E812` |
| 2 | Alias Mansion b/w | Villa 1965 | `$93E97F` |
| 50 | Intro color | Kino und Straße 1995 | `$948119` |
| 3 | Alias Mansion color | Villa 1995 | `$9482D5` |
| 70 | METRO INTRO | Labor, Omnitopia, erste spielbare Karte, erster Kampf, Fluchtkapsel, Flug (`$0ADB` bleibt beim Flug 70) | `$9CE126` |
| 56 | LANDING | Dschungel nach dem Absturz | `$948902` |

Das Squaresoft-Logo ist keine Karte (`$0ADB` ist dort noch 0): drei Blöcke aus Bank `$C7` (`$C70100`, `$C713A0`, `$C7163B`, Codec 3, nach `$7F0000`) und Paletten per DMA aus `$C70000` und `$C71633`. Die Namenseingabe ist BG-Modus 4 auf Karte 97; ihre Grafik kommt per DMA direkt aus der ROM (`$C425B4`, 4096 Byte nach VRAM-Wort `$2000`, und `$C43634`, 1792 Byte nach VRAM-Wort `$0000`, Frame 2173). Der Flug ist BG-Modus 7 ohne HDMA; seine Daten kommen aus vier Blöcken in Bank `$C6` (`$C637DC`, `$C6555C` Codec 0, `$C65761`, `$C61800`, Frames 24236-24285). Karte 56 lädt aus `$9F80E9`, `$9F8267`, `$9F9976`.

Lieder (`$0E4D`, dieselben Nummern wie die `.spc`-Dateien aus `soe.soundcall`): 1 (Titel), 22 (Namenseingabe), 29 (Podunk 1965 und Omnitopia), 40 (Explosion, Teleport, Absturz), 38 (Podunk 1995), 23 (Labor, Omnitopia allein, erste spielbare Karte), 61 (Bazooka erhalten), 45 (erster Kampf), 26 (Sieg), 46 (zweite Welle, Fluchtkapsel), 39 (Flug), 9 (Dschungel). Dass `$0E4D` das aktuelle Lied ist, stammt aus der Disassemblierung (`secret-of-evermore-re/docs/audio.md`, `$8C8581`). Am APU-Inhalt geprüft ist nur: jeder Wechsel von `$0E4D` bis Prüfpunkt 73 fällt bis zum nächsten Prüfpunkt mit einem großen Umbau des ARAM zusammen (24 000 bis 40 000 geänderte Bytes, sonst rund 10 000 zwischen zwei Prüfpunkten); `$0E4D` wird vor dem Hochladen gesetzt. Dass die Lieddaten aus der ROM-Tabelle im ARAM stehen, ist nicht geprüft (die Einträge der Tabelle `$819903` zeigen auf Kopfdaten, deren Bytes im ARAM nicht direkt vorkommen). Die APU steht an jedem Prüfpunkt in `aram.bin`, `dsp.bin`, `iplrom.bin` und `state.json` (`spc`). Daraus lässt sich eine `.spc`-Datei bauen; ob sie abspielbar ist, ist nicht geprüft (`spc_rip.lua` wartet aus diesem Grund auf einen Hüllkurven-Höhepunkt, weil Abzüge zu festen Frames stumm sein können).

Event-Skripte: beobachtete Werte des Skript-Cursors (DP `$82`-`$84`), auf denen das Orakel wartet. Titel `$93E4AC`-`$93E753`, Podunk 1965 `$93E7D5`-`$93E97E`, Villa 1965 `$93E999`-`$93EA28`, Kino `$93EAD3`-`$93ECD3`, Villa 1995 `$948194`-`$948428`, Labor und Omnitopia `$9CE147`, `$9CC20D`-`$9CC907`, Bazooka bis Flug `$9CC965`-`$9CCC21`, Dschungel `$948A8F`, `$94879E`-`$9488BE`. Ohne laufendes Skript steht der Cursor auf `$000078` (Karte 70) bzw. `$0000F0` (Karte 56), im Kampf auf `$00001E`. DP `$82` wird auch anders genutzt; als Bedingung taugt er nur zusammen mit der Karte.

Grafik und Daten: `assets.csv` im Ablageordner listet jeden Aufruf des Dekompressors `$8C9C22` (Quelle, Ziel, Parameter, Codec) und jede DMA mit ROM-Quelle (Ziel-Register, Größe, VRAM-Wortadresse bzw. CGRAM-Index) mit Framezahl. Kachelsätze der Karten kommen über den Kartenlader aus dem WRAM-Puffer und stehen deshalb nicht als ROM-DMA in der Liste. Beim Öffnen und Schließen jeder Ringmenü-Seite lädt das Spiel die Anordnung von Karte 70 neu (`$A7EB9F` nach `$7FC300`).
