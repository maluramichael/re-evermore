# S9: Jet und Bruchlandung

Fertig, wenn: Bilder gleich. Stand in Kurzform in [plan.md](../plan.md).

- In Arbeit: das Siegesskript läuft durch (SPAWN_NPC `$A2`, UNLOAD_OBJ_IF `$5D`, `$17`, HIDE_TEXT `$81`, gerahmte Textfenster `$44`-`$46`, Warten auf einen Knopf im Text `$8CA605`/`$8CA66A`, Animationsbefehle `$3B`, `$3F`, `$40`, `$48`, `$4A`, Kamera auf der Figur nach dem Kartenwechsel `$9094B0`) bis zur Kontrolle im Dschungel (`tests/test_playthrough.cpp`)
- Der Flug der Fluchtkapsel `$80BC00` ist nachgebaut (`scene/flight`, `scene/flight_snes`, `scene/script_map_flight`): E2E 102 bis 104 in Bild, Registern, VRAM, CGRAM und OAM gleich und Pflicht (VRAM bis auf die benannten Reste von Karte 70), die Tonbefehle aller 512 Durchläufe wie im Original (`tests/test_flight.cpp`)
- 98 bis 101 und 105 (schwarzes Bild) pixelgleich und Pflicht
- Offen: die 147 Bilder Aufbau des Flugs baut die Engine nicht nach
- An 105 weicht der Speicher ab (die Engine ist einen Durchlauf weiter, weil das Original beim Löschen des VRAM ein Bild verliert)
- Die übrigen Arten von `$80BC00` (gesteuertes Flugzeug) sind nicht gebaut; Skripte rufen davon 21 (Karte 54) und 22 (Karte 58), beide fallen mit Meldung aus und das Skript läuft weiter
