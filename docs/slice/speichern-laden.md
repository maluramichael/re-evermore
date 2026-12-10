# Speichern, Laden, Hund benennen

## Speicherpunkt und Hund

Bis zum Dschungel gibt es keinen Speicherpunkt, und der Hund bekommt keinen Namen (er heißt bis dahin "The Dog", siehe `secret-of-evermore-re/docs/save.md`). Aus den Skripten und Texten des Spiels:

- Karte 56 hat ihren Ausgang im Nordosten, Kartenpixel x 752 bis 815, y 80 bis 111 (Auslösereinträge sind {y0, x0, y1, x1}, minus den Versatz aus den Kopfbytes 0 und 1, `$8FAC7F`): Skript `$948429` wechselt zu Karte 92 ("Raptor"), wenn das Ereignis-Flag `$3E` nicht gesetzt ist, sonst zu Karte 37 ("FE VILLAGE"). Der zweite Ausgang am Westrand führt zur Hütte des Alchemisten (Karte 51).
- Karte 92: Eintritt unten bei (232, 408). Wer nach y 240 bis 255 läuft, löst den Hinterhalt der Raptoren aus (Skript `$948B88`: vier Raptoren, Kampf, danach Geld); der Ausgang oben setzt Flag `$3E` und führt ins Dorf. Stirbt der Junge im Hinterhalt, wechselt sein Todesskript (`$94941B`) auf Karte 81 statt ins Game Over.
- Speichern: Text 789 ("Well, now that you're both safe in our friendly village... you can save your game! OK? Sure. / No") steht bei `$95D877`, nach den Texten 783-788 ("Are you OK, kid? You took quite a beating out there!", "The raptors got you!", "That's my dog!"). Das ist das Dorf von Fire Eyes nach der Szene mit den Raptoren.
- Hund benennen: Texte 856-859 ("What's his name?", "His name? It's...", Name, "That's... original.") mit dem Befehl `NAME_INPUT` (`$7F`, Argument 3) direkt nach Text 857 bei `$95DD4F`, ebenfalls im Dorf.

Der Speicherpunkt ist aufgenommen (Orakel-Schritte 138 bis 143, Karte 81, lokal in `.local/fight/village` und `.local/field/trace-village`): Frage, Speichermenü (141), "Game Saved" (142), zurück auf der Karte (143). `e2e_ambush_matches_oracle` vergleicht 141 und 142 pixelgleich und den geschriebenen Platz Byte für Byte mit der SRAM des Originals. Das Titelmenü mit Spielstand ist mit einem künstlich geschriebenen Spielstand geprüft (`docs/save.md`, `engine/scene/load_menu.cpp`). Hund benennen ist nachgebaut (`engine/scene/script_map_naming.cpp`: `$7F` öffnet die Namenseingabe des Jungen auf der Karte, Puffer `$7E:2234`, Rückweg wie nach dem Speichermenü; Namenscodes `0x81`/`0x82` im Skripttext zeigen jetzt die Namen).

## Alchemie-Unterricht

Nach dem Namen öffnet `$63` ALCHEMY_SCREEN (Handler `$8CE376`, bei `$95DEAA`) die Seite "Alchemy Setup" (`engine/scene/page_alchemy.cpp`, Aufbau `$8DB58D`, Schleife `$8DB738`): gelernte Formeln mit Zutaten, B legt eine in einen der neun Ringplätze (`$7E:0AD2`) oder nimmt sie heraus, Y oder Start schließt. Die Mengen stehen an eigenen Tabstopps (`$7E:2000` = 104 und 136).

Aufgenommen sind die Schritte 144 bis 152 (aus der Hütte, Hundename, Alchemie, Ende des Unterrichts) in `.local/fight/village/oracle`. `e2e_ambush_matches_oracle` spielt sie nach dem Speichern weiter und vergleicht jeden pixelgleich, Takt für Takt über den Zähler `$0B19`. Die Dorfbewohner laufen auf gesuchten Wegen (`$6D`), und wie weit die Wegsuche der Leerlaufschleife je Bild kommt, hängt an der Rechenzeit des Originals: ohne die aufgenommenen Runden (`.local/fight/village/search.txt`) biegt eine Figur ab Schritt 144 anders ab, und die Hüttenszene verschiebt sich.

Neu aufnehmen immer ab `137-hinterhalt-ende`, im Ordner `secret-of-evermore-re`. `soe.slice --from` ersetzt die `trace.csv` des Zielordners, aus der der Test seine Eingaben liest. Deshalb den Ordner `137-hinterhalt-ende` aus `.local/fight/ambush/oracle` in einen Zwischenordner kopieren, dort aufnehmen und das Ergebnis nach `fight/village/oracle` übernehmen (ohne den Ordner 137):

```
uv run python -m soe.slice --from 137-hinterhalt-ende --out <zwischenordner>
$env:INTRO_FIRST = "42000"
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-village <re-evermore>/.local/fight/ambush/oracle 152-unterricht-kontrolle 137-hinterhalt-ende
uv run python <re-evermore>/tools/oracle/search_count.py <re-evermore>/.local/fight/village <re-evermore>/.local/fight/ambush/oracle 137-hinterhalt-ende unterricht-kontrolle
```

## Laden

Titel mit dem Platz aus dem Dorf (`.local/fight/load/village.srm`, die SRAM von Prüfpunkt 142), START, Lademenü, "Load this game?", "Yes", der Lader von Karte 81 und ihr Skript bis zur Steuerung (Orakel-Schritte 18 bis 25 in `.local/fight/load/oracle`). `e2e_load_matches_oracle` vergleicht Lademenü und Ladefrage (18 bis 21) und die volle Helligkeit (24) pixelgleich und prüft Lage und Steuerung (25). Aufnahme im Ordner `secret-of-evermore-re`:

```
$env:SOE_LOAD = "1"
uv run python -m soe.slice --sram <re-evermore>/.local/fight/load/village.srm --out <re-evermore>/.local/fight/load/oracle
$env:INTRO_FIRST = "2340"
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-load <re-evermore>/.local/fight/load/oracle 25-laden-kontrolle 20-laden-ausblenden-mitte
```

Gemessen: das Spiel kopiert die Felder des Platzes zurück in den Speicher (alle bis auf `$0B19` gleich), legt den Jungen und den Hund neu an und lädt die Karte; das Kartenskript setzt die Figuren (Flag `$4B0` Bit 0 gesetzt, sonst nähme es den Zweig des Kartenwechsels). Der Lader und der Lieder-Upload rechnen im Original rund 70 Bilder ohne Durchlauf, das baut die Engine nicht nach (docs/plan.md). Offen: das erste sichtbare Bild und die Mitte der Einblendung (die Engine blendet ein Bild früher auf), und die Wege des Hundes und des Mannes nach der Steuerung (Zufall).
