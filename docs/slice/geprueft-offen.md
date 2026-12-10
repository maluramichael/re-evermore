# Geprüft und offen

## Geprüft

- Reproduzierbarkeit: zwei ganze Läufe ergeben byte-gleiche VRAM-, CGRAM-, OAM-, WRAM-, ARAM-, DSP- und SRAM-Abzüge an allen 73 Prüfpunkten der Runde 1; mit `--snes.disableFrameSkipping=true` auch byte-gleiche Bilder (ein Lauf bis Prüfpunkt 30 gegen den ganzen Lauf: 240 Dateien gleich). In Runde 2 erreichten der Lauf ab dem Einschalten und die Läufe ab Spielständen (`--from erste-spielbare-karte-ruhe`, `--from roboter-welle-2`, `--from dschungel-landung-text`) dieselben Prüfpunkte bei denselben Frames.
- Einstieg über Spielstand: `--from 16` bis 20 ergibt dieselben Dateien wie der Lauf ab dem Einschalten (Bild und alle Speicher der Prüfpunkte 17 bis 20 byte-gleich).
- Bild und Register gehören zum selben Frame: in den Überblendungen (Prüfpunkte 17 und 23) erklären die CGRAM-Farben mit der Helligkeit desselben Frames alle Pixel, mit der des Nachbarframes nicht. Mesen rechnet die Helligkeit als `c5 * b / 15` (abgerundet).
- Farbkanäle: in allen 73 Bildern der Runde 1 hat jeder Kanalwert die Form `(c << 3) | (c >> 2)`.
- Register: `regs_check` ist an allen 123 Prüfpunkten leer. HDMA ist im ganzen Slice aus, auch im Mode-7-Flug und im Ringmenü; es gibt keine Registerwechsel mitten im Bild und keine IRQs.

## Offen

- **Laden:** nur der Platz aus dem Dorf (Karte 81) ist am Orakel geprüft. Wo das Original die Figuren nach dem Laden setzt, bestimmt das Kartenskript über das Flag `$4B0`; für andere Karten ist das ungemessen.
- **Rückfrage vor dem Überschreiben** im Speichermenü: eigene Anordnung, nicht gemessen.
- **Nach dem Speichern (143):** der Hund steht anders (kein Zufallsmitschnitt für Karte 81), und vier unbenutzte Sprite-Farbzeilen sind im Original gefüllt.
- **Stereo/Mono zurückschalten (Bild 84):** die Kachelplätze der Figur weichen ab ([ringmenue.md](ringmenue.md)).
- **Hund benennen:** nachgebaut, aber nicht aufgenommen ([speichern-laden.md](speichern-laden.md)).
- **HDMA-Zeilen:** der Dekoder (`decodeHdma`) ist eingebaut, aber ungeprüft, weil der Slice kein HDMA nutzt. "Ab Bildzeile `line`" ist eine Annahme.
- **Mitten-im-Bild-Schreibzugriffe** sind nur in Reihenfolge erfasst, ohne Zeile.
- **Zufall im Kampf:** die Rolle von `$0133`-`$0139` im Schaden ist nicht geprüft.
- Die Lua-API-Beschreibung stammt aus der Doku des Mesen2-Quellstands, nicht aus 2.1.1; die Feldnamen von `emu.getState` können sich mit Mesen-Versionen ändern.
