# Plan und Technik

Eigene Engine für Secret of Evermore (Squaresoft, SNES, 1995). Herleitung, Quellen und Entscheidungen stehen in [archiv/exploration.md](archiv/exploration.md); hier steht, wie gebaut wird und wie weit es ist. Ersetzt `docs/xp-build.md` der anderen re-Projekte, weil es kein XP-Ziel gibt.

## Ziel

`evermore.exe` bekommt die eigene ROM des Spielers (Secret of Evermore (Europe)), setzt sie beim ersten Start einmalig in eigene Daten um und läuft danach nur mit diesen Daten. Kein Emulator und kein ROM-Code zur Laufzeit. Skripte und Animationen kommen als Bytecode aus der ROM und laufen in eigenen Interpretern, Grafik und Ton sind eigener Code, die übrige Spiellogik ist nachgebaut. Am Ende ist das ganze Spiel vom Titel bis zum Abspann spielbar.

## Technik

- **Plattform:** Windows XP SP3 (32 Bit) und alles danach (Karte #3944, vorher nur Windows 10 x64). Visual Studio 2022 mit Toolset v141_xp, Win32, C++17, statische Runtime, CMake ab 3.20, wie im Playbook (HANDBUCH.md Abschnitt 1). Grafik Direct3D 9 mit GDI als Rückfall, Ton DirectSound, kein Import, den XP nicht exportiert (`tools/xp_check.py` in der CI). Gebaut wird nur mit `tools/build.py` (`-A Win32 -T v141_xp`, Ordner `.local/build-xp`); die Prüf-Builds von `tools/check.py` (Format, Tidy, ASan) laufen weiter mit v143 und x64. Ob es auf echtem XP und Windows 7 läuft, prüft ein externer Tester; bis dahin gilt die Importprüfung.
- **Bauen:** `uv run --no-project python -I tools/build.py` (höchstens 4 parallele Jobs, Test im Hintergrundmodus gegen `.local/roms`). `tools/build_setup.py [--version x.y.z]` baut wie die CI und testet ohne ROM.
- **Compiler-Optionen:** `/W4 /WX /utf-8 /EHsc /permissive- /Zc:__cplusplus /MP4`, Definitionen `WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE`.
- **Grafik (ab M2):** Die Grafikschicht ist austauschbar (Vorgabe vom 06.12.2026: später etwa OpenGL oder Vulkan): `Presenter` ist eine schmale Schnittstelle mit Fabrik nach Name, Direct3D 9 (ab Windows XP) und GDI die Umsetzungen (seit #3944, vorher Direct3D 11 mit WARP). Das Bild entsteht immer mit der Software-Referenz (`compose`), Direct3D 9 zeigt es nur an (Bildwechsel, exklusives Vollbild); damit sind beide pixelgleich, und Bildtests laufen in der CI ohne Grafikgerät mit GDI. Virtuelle Fläche 256x224, ganzzahlig skaliert nach HANDBUCH.md Abschnitt 5, mehr Karte auf breiten Schirmen, Status-Streifen am unteren Rand verankert.
- **Ton (ab S2):** Sequenzer des Square-Treibers und ein S-DSP (BRR, ADSR, Gauß-Interpolation, Echo) als eigener Code oder LakeSnes-DSP (MIT), Ausgabe über DirectSound oder WASAPI. Kein SPC700 zur Laufzeit.
- **Takt:** Spiellogik mit festen 60 Hz wie die US-Fassung, Tempo der Europa-Daten angepasst; Anzeige frei. Die Logik ist auch die Uhr des Tons (docs/architecture.md, "One time source"): jedes Logikbild treibt den Tonchip um eine Taktlänge, Lied- und Klangstarts gelten ab ihrem Logikbild, ohne Logikbild (Pause, Menü, Laden) ist es still. Bei 60 Hz ist die Taktlänge ein Sechzigstel Sekunde, die Musik behält so das Tempo ihrer Timer im Tonchip.
- **Fehler des Originals:** treu nachgebaut, jede Behebung als eigene Option.
- **ROM:** Erkennung über SHA1 der kopflosen Datei, alle sechs Verkaufsfassungen mit Namen, angenommen nur Europa (US folgt früh). Daten aus der ROM landen später in einer eigenen Datendatei unter `%LOCALAPPDATA%\re-evermore` (Formatversion und ROM-Hash im Kopf).
- **Orakel:** Mesen2 mit Lua als Werkzeug für die Entwicklung (Dumps von VRAM, CGRAM, OAM, WRAM), nie Teil der Engine. Tests mit ROM-Daten laufen lokal und auf GitHub als übersprungen.

## Aufbau

Schichten, Module und Datenfluss: [architecture.md](architecture.md).

## Meilensteine: Slice 1 in Spielreihenfolge

Vorgabe vom 06.12.2026: ein sauberer Slice von Anfang an, in Spielreihenfolge: Menü und Musik, Spielstände anlegen, laden und speichern, Intro, das erste Level, die ersten beiden Gegner, das Ringmenü, der Jet, die Bruchlandung und der Dschungel. Nichts außer der Reihe, alles von Anfang an korrekt.

Daraus folgt: Gebaut wird in der Reihenfolge, in der das Spiel abläuft, und jeder Schritt ist erst fertig, wenn er gleich dem Original ist. "Gleich" heißt: Bild und Zustand am Prüfpunkt des Orakels stimmen (Bild pixelgleich im 256x224-Ausschnitt, bei Musik die Ausgabe gegen den APU-Abzug desselben Moments). `evermore.exe` startet wie das Spiel beim Einschalten; die Kartenwahl im Launcher bleibt ein Entwicklerwerkzeug.

**Orakel:** ein Mesen2-Lauf ab dem Einschalten mit festen Eingaben (`secret-of-evermore-re/tools/mesen/slice_oracle.lua`), der an jedem Prüfpunkt Bild, VRAM, CGRAM, OAM, WRAM, PPU-Register und APU-Zustand ablegt und Spielstände für den Einstieg mitten im Slice speichert. Er legt auch fest, welche Karten, Skripte, Lieder und Grafiken der Slice braucht (`docs/slice.md`). Mesen läuft nur über `soe.mesen.run` (eine Instanz je Rechner).

| Nr | Schritt (Namen aus der Erinnerung, das Orakel bestätigt sie) | Fertig, wenn | Stand |
|---|---|---|---|
| S0 | Orakel ab dem Einschalten, Prüfpunkte, `docs/slice.md` | alle Prüfpunkte bis zur ersten spielbaren Karte reproduzierbar abgelegt | fertig: Prüfpunkte vom Einschalten bis zum Hinterhalt, zwei Läufe byte-gleich ([slice.md](slice.md)) |
| S1 | Einschalten: Logos, Vorspann bis zum Titel | jedes Bild gleich dem Orakel, gleicher Takt | in Arbeit: Logo Bilder 1 bis 386 ganz gleich; Titelszene Register bis 2300, VRAM, CGRAM, OAM bis zum Blitz (1636); offen: Blitz, Titelschrift, Sprites, Kamera aus dem Skript |
| S2 | Titelbild mit Titelmusik | Bild gleich, Musik gleich dem APU-Abzug | in Arbeit: Titellied (Lied 1) 30 s bit-gleich zum echten Treiber, nur aus der ROM; Bild wie S1 |
| S3 | Titelmenü: neues Spiel, laden | Bilder und Ablauf gleich | in Arbeit: Lademenü und Ladefrage pixelgleich (`e2e_load_matches_oracle`) |
| S4 | Namen eingeben, Spielstände anlegen, speichern, laden (SRAM-Format, Import echter Spielstände) | Spielstand des Originals lädt, eigener Spielstand lädt im Emulator | in Arbeit: Speichern byte-gleich zum SRAM des Originals, Laden des Platzes aus dem Dorf gleich; Hund benennen nicht aufgenommen |
| S5 | Vorspann (Podunk 1965) aus den Skripten des Spiels | jedes Bild am Prüfpunkt gleich | in Arbeit: Vorspann Takt für Takt gleich; offen HUD am Ende und einige Prüfpunkte ([Stand](plan/s05-vorspann.md)) |
| S6 | Erste spielbare Karte: laufen, Kamera, Kollision, Hund | Bild gleich, Bewegung gleich bei gleichen Eingaben | in Arbeit: Laufen, Kamera, Auslöser und Hund gleich; offen Rennen und Kampfzweige ([Stand](plan/s06-erste-karte.md)) |
| S7 | Erster Kampf: die beiden Roboter | gleiche Treffer und Schäden bei gleichen Eingaben, besiegbar | gleich bis zur Siegesszene (E2E 93 bis 97 Pflicht) ([Stand](plan/s07-erster-kampf.md)) |
| S8 | Ringmenü mit allen Menüpunkten | jedes Menübild gleich | in Arbeit: Ringe und Seiten gleich; offen Alchemie, Gegenstände und Formeln ([Stand](plan/s08-ringmenue.md)) |
| S9 | Jet und Bruchlandung | Bilder gleich | in Arbeit: Siegesskript und Flug gleich; offen Aufbau des Flugs ([Stand](plan/s09-flug.md)) |
| S10 | Dschungel: rumlaufen | Bild und Bewegung gleich | gleich bis zum Ende des Orakellaufs (E2E 106 bis 123), Tod und Game Over gebaut ([Stand](plan/s10-dschungel.md)) |
| S11 | Aus dem Dschungel zur Karte der Raptoren (92) | Bild gleich, Spieler steuert dort | Weg nach Karte 92, Hinterhalt, Dorf und Hütte bis zum Alchemie-Unterricht gleich (`e2e_ambush_matches_oracle`) ([Stand](plan/s11-raptoren.md)) |

**Weg zur eigenen Engine ohne SNES-Grenzen** (Vorgabe vom 06.12.2026: erst im SNES-Format, aber mit eigenem Zustand für eine spätere Ausgabe ohne SNES): Vorerst bauen die Szenen den Bildzustand im SNES-Format (`PpuState`), weil sich nur so jedes Bild byte-genau gegen das Orakel beweisen lässt. Ziel ist danach eine eigene Ausgabe ohne SNES-Grenzen (breiter, mehr Karte, keine Sprite-Grenzen, HUD am Rand). Deshalb gilt schon jetzt:
- Jede Szene hält ihren Zustand mit Bedeutung (Karte, Kamera, Figuren mit Position und Animation, Textfenster, Paletten, Menücursor) getrennt von dem Teil, der daraus VRAM, OAM und Register macht. Spiellogik liest und schreibt nie VRAM oder Register.
- Was nur für die Gleichheit mit dem Original nötig ist (Reste in Registern, Ringpuffer-Altlasten, Reihenfolge von Schreibzugriffen), bleibt in der SNES-Ausgabe und ist dort als solches kommentiert.
- Logo und Titel sind feste Bildfolgen und dürfen ganz auf der SNES-Ebene bleiben.
Später kommt eine zweite Ausgabe, die denselben Zustand direkt zeichnet; die SNES-Ausgabe bleibt als Prüfwerkzeug.

Grundlagen, die der Slice unterwegs braucht (frühere Meilensteine, Karten 3369 bis 3372):

| Nr | Inhalt | Stand |
|---|---|---|
| M0 | Gerüst, ROM-Prüfung, Hintergrundmodus, Icon, Setup, CI | fertig (#3369) |
| M1a | Formatlücken: Karten | alle 127 Karten in Raster und Stempeln byte-genau gleich dem Lader des Spiels (`secret-of-evermore-re/tools/verify_rooms.py`, Commit 047144c); offen: CHR und Paletten genau beim Rücksprung des Laders, Europa-Dialoge (#3370) |
| M1b | Extraktion in C++, eigene Datendatei | Codecs und Raumparser in C++; Datendatei fehlt (#3371) |
| M2 | Zeichnen | Software-Zeichnen, D3D11 mit WARP (seit #3944 Direct3D 9 und GDI), Prioritäten, Parallaxe, Animation, Kamera, Anzeige-Tests, `-shot`, Galerie; alle 127 Karten gegen die Abzüge des Laders (`field_all_maps_match_loader_dumps`, Referenzen `secret-of-evermore-re/assets/dumps/snescall`): Zeichen gleich bis auf Karte 41 (Slot 160), Farben gleich bis auf 2 Karten (99 eine Palettenzeile, 100 mitten in einer Farbüberblendung) und den Grafikslot 160 auf Karte 41; offen sind diese 3 (`kOpen` in tests/test_field.cpp), beim Einstieg steht ein Farbzyklus nur dann eine Drehung zurück, wenn sein Upload noch in der CGRAM-Warteschlange wartet ($1292 bis $1290, $8085FA) (#3372); Breitbild im Fenster (`-wide`, `-hud`, `-uiscale`, `scene/wide_view`, #3726): mehr Karte links und rechts samt Figuren, HUD am Rand, Mitte genau das Bild des Originals |

Ton rückt nach vorn (S2 statt M8), weil schon das Titelbild Musik hat. Der Musiktreiber ist als C++-Nachbau des Square-Treibers gebaut (bit-genau, kein SPC700 zur Laufzeit), so auch öffentlich (Entscheidung vom 06.12.2026).

Verlorene Takte: Wo das Original unter CPU-Last Hauptschleifen-Durchläufe verliert (z. B. Titel ab dem Blitz), prüfen die Tests Takt für Takt (Bild F des Orakels gegen den Szenenstand nach so vielen Takten, wie das Original bis F geschafft hat). Entscheidung vom 06.12.2026: Ruckler und verlorene Takte des Originals werden nie nachgebaut, auch nicht als Option (alles verbessern); die Engine läuft immer flüssig. Vorhersagen ließen sie sich nur mit einem CPU-Zeitmodell. Folge, die so gewollt ist: Wo das Original Takte verliert (z. B. Titel ab dem Blitz ohne Tastendruck), läuft unser Ablauf etwas früher weiter als eine Aufnahme des Originals.

Dasselbe gilt für Arbeit, die das Original in der übrigen Rechenzeit eines Bilds macht: die Leerlaufschleife `$8F97C8` (Wegsuche der Steuerblöcke) dreht dabei den Zufall weiter, so oft die Zeit reicht (secret-of-evermore-re docs/movement.md). Die Engine baut das nicht nach; wo der Zufall sichtbar wird (Beben, Blitze), prüfen die Tests nur, was nicht vom Zufall abhängt (benannte Ausnahmen in tests/test_intro.cpp und tests/test_e2e.cpp). Auslegung der Entscheidung oben, nicht ausdrücklich bestätigt. Ebenso hängt der Bildtakt der Figurenschleife `$0F38` beim Verlassen des Titels im Original davon ab, wann START kommt und wie viele Takte bis dahin verloren gingen; er ist damit Spielereingabe, kein Zustand. Der Vergleich mit dem Orakel übernimmt ihn an einer benannten Prüfnaht (`IntroSeam` in `engine/game/flow.h`, gesetzt nur von `tests/test_e2e.cpp`) aus Prüfpunkt 20, wie er die Eingabezeitpunkte übernimmt; das Spiel setzt die Naht nie (Entscheidung vom 06.12.2026).

Öffentlich auf GitHub geht das Repo mit dem ersten Bild aus der eigenen Extraktion (Entscheidung vom 05.12.2026), mit normaler History (HANDBUCH.md Abschnitt 15).

## Offene Punkte

- Zeichnen in 1920x1080 mit Rändern unscharf: `compose` 7 ms, Direct3D 9 insgesamt 9 ms je Bild auf dem Build-Rechner (vorher Direct3D 11 Hardware 3,5 bis 4,3 ms); das Auslesen (`GetRenderTargetData`) braucht rund 45 ms und kommt nur in Tests und `-shot` vor. GDI auf dem GitHub-Runner noch nicht gemessen.
- Auf Karten mit Parallaxe (z. B. 56, 65) liegt die vordere Ebene in `-shot` versetzt, weil sie im Spiel anders scrollt; kommt mit M2.
- Das Setup nimmt noch keine ROM in einer .zip an.
