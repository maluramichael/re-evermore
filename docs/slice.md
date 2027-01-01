# Slice 1: Orakel und Prüfpunkte

Das Orakel ist der Maßstab für Slice 1 (`docs/plan.md`, Schritt S0): ein Mesen2-Lauf ab dem Einschalten mit festen, frame-genauen Eingaben, der an benannten Prüfpunkten den kompletten Zustand der Maschine ablegt. Jeder Schritt S1 bis S11 gilt als fertig, wenn Bild und Zustand am Prüfpunkt gleich dem Orakel sind.

- Lua-Skript mit den Eingaben: `secret-of-evermore-re/tools/mesen/slice_oracle.lua` (Liste `STEPS` am Ende; bis Prüfpunkt `189-east-89`, auf Karte 89 östlich des Dorfs; mit `SOE_FLASH=1` bis `221-second-over`, nach Thraxx und dem zweiten Boss auf Karte 24)
- Treiber: `secret-of-evermore-re/soe/slice.py`
- Ablage: `re-evermore/.local/oracle/` (nicht im Repo, enthält Spieldaten)

## Dateien

| Datei | Abschnitte | Inhalt |
|---|---|---|
| [orakel-starten.md](slice/orakel-starten.md) | Orakel starten | Aufruf, Mesen-Schalter, SRAM |
| [ablageformat.md](slice/ablageformat.md) | Ablageformat | Dateien je Prüfpunkt, Frame, Bild, state.json |
| [pruefpunkte.md](slice/pruefpunkte.md) | Prüfpunkte | Tabelle aller Prüfpunkte mit Frame, Karte, Lied |
| [eingaben.md](slice/eingaben.md) | Eingaben | was das Orakel wann drückt |
| [takt.md](slice/takt.md) | Takt | Dauer der Abschnitte, Durchlaufmitschnitte je Karte |
| [kampf.md](slice/kampf.md) | Kampf, Angriffe im Dschungel | Treffer, Zufall, Mitschnitte der Angriffe |
| [charge.md](slice/charge.md) | Weapon charge under the HP | BG3 characters, thresholds and recordings for both figures |
| [tod.md](slice/tod.md) | Tod | Todesskript, Game Over, Neuversuch |
| [ringmenue.md](slice/ringmenue.md) | Ringmenü, Seite des Hundes, Seite Action, Stereo und Mono | Ringe, Seite des Hundes, Action, Stereo und Mono |
| [fundstellen.md](slice/fundstellen.md) | Finds on the ground | ingredients and gourds, B in front of the spot |
| [hinterhalt.md](slice/hinterhalt.md) | Der Hinterhalt | Raptoren auf Karte 92 |
| [speichern-laden.md](slice/speichern-laden.md) | Speicherpunkt und Hund, Laden | Speicherpunkt im Dorf, Hundename, Laden |
| [dorf.md](slice/dorf.md) | The village: inn, shop, healing item | purse window, buying, selling, too little money, one Petal used |
| [laden.md](slice/laden.md) | The rings of a shop | buying, selling, checks, prices, result for the script |
| [treibsand.md](slice/treibsand.md) | East of the village: maps 91 and 89, enemies that come back | spawners of `$C2`, one enemy defeated, one made again, every frame with the spawner list |
| [kaefernest.md](slice/kaefernest.md) | The bug mazes: a tar skull defeated, Flash cast once, up to the boss door | a fight with enemy type `$0A` and the formula Flash, every frame with OAM; the way over maps 89, 103, 22 and 23 |
| [thraxx.md](slice/thraxx.md) | Thraxx on map 24 from the entry to the Spider's Claw, then Coleoptera on the same map | every frame of both fights with OAM: each attack, the spells `$00`, `$02` and `$28`, larvae, the victory, tile animations of command `$62` |
| [karten-lieder.md](slice/karten-lieder.md) | Was der Slice braucht | Karten, Lieder, Skriptadressen, Grafik |
| [geprueft-offen.md](slice/geprueft-offen.md) | Geprüft, Offen | was am Orakel belegt ist, was fehlt |
