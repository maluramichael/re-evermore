# Plan und Technik

Eigene Engine für Secret of Evermore (Squaresoft, SNES, 1995). Herleitung, Quellen und die Entscheidungen stehen in [exploration.md](exploration.md); hier steht, wie gebaut wird und wie weit es ist. Ersetzt `docs/xp-build.md` der anderen re-Projekte, weil es kein XP-Ziel gibt.

## Ziel

`evermore.exe` bekommt die eigene ROM des Spielers (Secret of Evermore (Europe)), setzt sie beim ersten Start einmalig in eigene Daten um und läuft danach nur mit diesen Daten. Kein Emulator und kein ROM-Code zur Laufzeit. Skripte und Animationen kommen als Bytecode aus der ROM und laufen in eigenen Interpretern, Grafik und Ton sind eigener Code, die übrige Spiellogik ist nachgebaut. Am Ende ist das ganze Spiel vom Titel bis zum Abspann spielbar.

## Technik

- **Plattform:** nur modernes Windows (ab 10), x64. Visual Studio 2022 (Toolset v143), C++20, statische Runtime, CMake ab 3.20. Kein v141_xp, keine XP-Abnahme. Bewusste Abweichung vom Playbook (Entscheidung 05.12.2026, HANDBUCH.md Abschnitt 1 "Projekte ohne XP-Ziel").
- **Bauen:** `pwsh -File tools/build.ps1` (höchstens 4 parallele Jobs, Test im Hintergrundmodus gegen `.local/roms`). `tools/build-setup.ps1 [-Version x.y.z]` baut wie die CI und testet ohne ROM.
- **Compiler-Optionen:** `/W4 /WX /utf-8 /EHsc /permissive- /Zc:__cplusplus /MP4`, Definitionen `WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE`.
- **Grafik (ab M2):** Die Grafikschicht ist austauschbar (Vorgabe vom 06.12.2026: später etwa OpenGL oder Vulkan): `Presenter` ist eine schmale Schnittstelle mit Fabrik nach Name, Direct3D 11 die erste Umsetzung. Direct3D 11 mit WARP als Rückfall statt D3D9 plus GDI. WARP ist der Software-Rasterer von Direct3D 11, auf jedem Windows ab 10 vorhanden, und zeichnet auch auf dem GitHub-Runner; damit laufen Bildtests in der CI. Virtuelle Fläche 256x224, ganzzahlig skaliert nach HANDBUCH.md Abschnitt 5, mehr Karte auf breiten Schirmen, Status-Streifen am unteren Rand verankert.
- **Ton (ab S2):** Sequenzer des Square-Treibers und ein S-DSP (BRR, ADSR, Gauß-Interpolation, Echo) als eigener Code oder LakeSnes-DSP (MIT), Ausgabe über XAudio2 oder WASAPI. Kein SPC700 zur Laufzeit.
- **Takt:** Spiellogik mit festen 60 Hz wie die US-Fassung, Tempo der Europa-Daten angepasst; Anzeige frei. Die Logik ist auch die Uhr des Tons (docs/architecture.md, "One time source"): jedes Logikbild treibt den Tonchip um eine Taktlänge, Lied- und Klangstarts gelten ab ihrem Logikbild, ohne Logikbild (Pause, Menü, Laden) ist es still. Bei 60 Hz ist die Taktlänge ein Sechzigstel Sekunde, die Musik behält so das Tempo ihrer Timer im Tonchip.
- **Fehler des Originals:** treu nachgebaut, jede Behebung als eigene Option.
- **ROM:** Erkennung über SHA1 der kopflosen Datei, alle sechs Verkaufsfassungen mit Namen, angenommen nur Europa (US folgt früh). Daten aus der ROM landen später in einer eigenen Datendatei unter `%LOCALAPPDATA%\re-evermore` (Formatversion und ROM-Hash im Kopf).
- **Orakel:** Mesen2 mit Lua als Werkzeug für die Entwicklung (Dumps von VRAM, CGRAM, OAM, WRAM), nie Teil der Engine. Tests mit ROM-Daten laufen lokal und auf GitHub als übersprungen.

## Aufbau

Abhängigkeiten nur von oben nach unten: `app`, `launcher` → `platform` → `scene` → `sprite`, `save` → `gfx`, `text` → `world` → `codec`, `rom` → `core`.

| Ort | Inhalt |
|---|---|
| `engine/core/` | `background.h` (Hintergrundmodus `EVERMORE_BACKGROUND`), `log` (Protokoll), `sha1` (CNG) |
| `engine/rom/` | `rom_check` (Fassung erkennen, Kopierkopf, ROM laden, Texte für Oberfläche und Setup) |
| `engine/codec/` | `codecs`: LZSS (Opcode 3), 2D-Wortcodec des Rasters (Opcode 7, mit Startzähler `fc4`), 16-Modus-Kachelcodec |
| `engine/world/` | `room`: Raum-Blob lesen (Kopf, Auslöser, Familien, Block 1 bis 3, Animation, Gras), Zeichen und Paletten; `movement`: Schrittweite, Kollision gegen die Kollisionswörter, Ausweichen, Kamera (secret-of-evermore-re docs/movement.md) |
| `engine/text/` | `dialogue` (Europa-Texte: Zeigertabelle `$92:8000`, Nibble-Verfahren, Steuercodes), `font` (zwei Schriften mit variabler Breite), `window` (Textfenster setzen wie das Spiel) |
| `engine/gfx/` | `ppu.h` (Vertrag: Bildzustand im SNES-Format), `ppu_render` (eigener Renderer, pixelgleich zu Mesen), `ppu_dump` (Mesen-Abzüge laden), `room_ppu` (Karte als PpuState), `image`, `png` (WIC), `room_draw` |
| `engine/scene/` | `boot` (Einschalten bis Titel, Bild für Bild), `ppu_writer` (Schreib-Latches der PPU), `player` (Figurenschleife mit Spielerfigur: Steuerung, Bewegung, Figuren gegen Figuren, Auslöser, Kamera), `player_snes` (HUD-Figur und Anzeigeliste in sprite_snes) |
| `engine/sprite/` | Figuren: `actor` (Lage, Ebene, Bild, Palette, Sichtbarkeit), `anim` (Animations-VM `$9080D2` auf dem Figurenblock), `sprite_rom` (Datensicht: Metasprites, Blöcke, Paletten); SNES-Ausgabe: `actor_snes` (Anzeigeliste), `sprite_snes` (sprite_compose, Platzlisten, OAM, Uploads im NMI), `obj_palette_snes` (CGRAM 128-255) |
| `engine/platform/` | `window` (Win32-Fenster, Startgröße, Hintergrundmodus, Fenstermodi, Alt+Enter), `presenter` (Direct3D 11 mit WARP als Rückfall), `display` (Skalierung, Ränder) |
| `app/` | `evermore.exe`: `main.cpp`, `options` (Kommandozeile), Icon und Manifest (PerMonitorV2) |
| `launcher/` | `re-evermore-launcher.exe`: ROM wählen und prüfen, Karte wählen, Play; `launcher.ini` neben der Exe |
| `setup/` | `re-evermore-setup.exe`: fragt nach der ROM, installiert pro Benutzer nach `%LOCALAPPDATA%\Programs\re-evermore` |
| `tests/` | `evermore_test.exe <rom-ordner> [filter]`, Fälle mit ROM-Daten über `EVERMORE_TEST_DATA` |
| `tools/` | `build.ps1`, `build-setup.ps1`, `release.ps1`, `progress.py`, `make-icon.ps1`, `check-names.ps1`, `machine.ps1` |
| `progress/` | `features.txt` (alle Funktionen des Spiels), `results.json`, `verlauf.csv` |

## Kommandozeile (Stand erstes Bild)

```
evermore.exe [-rom <datei>] [-room <id>] [-shot <datei.bmp>] [-check] [-background] [-quit <s>] [-version]
             [-start <prüfpunkt>] [-hz 50|60] [-sram <datei.srm>] [-keys <bild>:<taste>[:<bilder>],...]
re-evermore-launcher.exe [-rom <datei>] [-background] [-quit <s>] [-play]
```

Mit `-rom` läuft der Szenenablauf (`engine/game`): Logo und Titel, mit START die Namenseingabe (mit gültigem Spielstand aus `-sram` vorher das Lademenü), danach Karte 49 als Kartenansicht, die Pfeiltasten rollen die Kamera. Logik-Takt 60 Hz, `-hz 50` wie die Europa-ROM. `-room` startet direkt die Kartenansicht dieser Karte, `-start` aus einem Prüfpunkt des Orakels (läuft dort kein Ereignisskript, z. B. ab `72-erste-spielbare-karte`, steuern die Pfeiltasten den Jungen statt der Kamera; nur Entwicklung; dafür liegt das Laden der Mesen-Abzüge, `gfx/ppu_dump`, in der Engine-Bibliothek und damit in der Exe, gebraucht wird es nur mit `.local/oracle`). Der Launcher startet mit "Play" den Ablauf; die Kartenwahl dort ist eine Entwickler-Option. Tasten: Pfeile Steuerkreuz, W = X, A = Y, S = B, D = A, Q/E = L/R, Enter START, Rücktaste SELECT (änderbar in `evermore.ini` unter `[keys]`). Entwicklertasten (`engine/debug/debug_keys.h`): F1 Einblendung mit Tastenhilfe, P Pause, Punkt ein Bild, Tab schneller Vorlauf, + und - Geschwindigkeit 1x bis 16x, F2/F3/F4/F6 BG1/BG2/BG3/Figuren aus, 1 bis 9 Platz, F5 sichern, F10 (oder F9) laden, F8 Szene neu, Esc Menü der neun Plätze mit Szene, Karte, Bild, Spielzeit, Speicherzeitpunkt und Vorschaubild (hoch/runter wählen, Enter laden, F5 oder S sichern, Entf löschen). Plätze auch als Datei mit Vorschaubild unter `.local/devstates` (Format in `engine/game/devstate.h`); geladen wird eine Datei durch Nachspielen der Eingaben, verteilt über mehrere Bilder mit Fortschrittsanzeige, abbrechbar mit Esc. `-keys` ist der Testkanal für Tasten. `-shot` speichert die ganze Karte (Vorgabe 16) als BMP und beendet (Galerie: `tools/shots.ps1`, Liste `docs/images/shots.txt`). `-check` prüft nur die ROM. `-quit` beendet nach s Sekunden und setzt den Hintergrundmodus. Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt. Protokoll in `evermore.log` neben der Exe.

Setup still: `re-evermore-setup.exe /S /rom <datei> [/desktop] [/force]`, `/S /uninstall`; Exitcodes 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt. Protokoll `%TEMP%\re-evermore-setup.log`.

## Meilensteine: Slice 1 in Spielreihenfolge

Vorgabe vom 06.12.2026: "Mir ist ultra wichtig, dass wir einen sauberen Slice von Anfang an haben. [...] Also wir fangen wirklich ganz vorne an. Das Menü muss perfekt sein, die Musik muss perfekt sein, die Auswahl muss perfekt sein, man muss richtig seinen Account erstellen können, laden, speichern [...] die Intro-Sequenz, dann das erste Level richtig rendern, rumlaufen, die ersten beiden Gegner besiegen [...] das Radialmenü, alle Menüpunkte müssen richtig aussehen und dann steigt man in den Jet, Crash Landing und dann kann man im Dschungel rumlaufen [...] Nicht einfach so random irgendwas bauen, sondern es muss komplett von Anfang an korrekt sein."

Daraus folgt: Gebaut wird in der Reihenfolge, in der das Spiel abläuft, und jeder Schritt ist erst fertig, wenn er gleich dem Original ist. "Gleich" heißt: Bild und Zustand am Prüfpunkt des Orakels stimmen (Bild pixelgleich im 256x224-Ausschnitt, bei Musik die Ausgabe gegen den APU-Abzug desselben Moments). `evermore.exe` startet wie das Spiel beim Einschalten; die Kartenwahl im Launcher bleibt ein Entwicklerwerkzeug.

**Orakel:** ein Mesen2-Lauf ab dem Einschalten mit festen Eingaben (`secret-of-evermore-re/tools/mesen/slice_oracle.lua`), der an jedem Prüfpunkt Bild, VRAM, CGRAM, OAM, WRAM, PPU-Register und APU-Zustand ablegt und Spielstände für den Einstieg mitten im Slice speichert. Er legt auch fest, welche Karten, Skripte, Lieder und Grafiken der Slice braucht (`docs/slice.md`). Mesen läuft nur über `soe.mesen.run` (eine Instanz je Rechner).

| Nr | Schritt (Namen aus der Erinnerung, das Orakel bestätigt sie) | Fertig, wenn | Stand |
|---|---|---|---|
| S0 | Orakel ab dem Einschalten, Prüfpunkte, `docs/slice.md` | alle Prüfpunkte bis zur ersten spielbaren Karte reproduzierbar abgelegt | fertig: 73 Prüfpunkte vom Logo bis zur ersten spielbaren Karte (Karte 70), zwei Läufe byte-gleich, `docs/slice.md`; offen: Titelmenü mit Spielstand (braucht einen Speicherpunkt), Hundename, alles ab dem ersten Kampf |
| S1 | Einschalten: Logos, Vorspann bis zum Titel | jedes Bild gleich dem Orakel, gleicher Takt | in Arbeit: Logo Bilder 1 bis 386 ganz gleich; Titelszene Register bis 2300, VRAM, CGRAM, OAM bis zum Blitz (1636); offen: Blitz, Titelschrift, Sprites, Kamera aus dem Skript |
| S2 | Titelbild mit Titelmusik | Bild gleich, Musik gleich dem APU-Abzug | in Arbeit: Titellied (Lied 1) 30 s bit-gleich zum echten Treiber, nur aus der ROM; Bild wie S1 |
| S3 | Titelmenü: neues Spiel, laden | Bilder und Ablauf gleich | offen |
| S4 | Namen eingeben, Spielstände anlegen, speichern, laden (SRAM-Format, Import echter Spielstände) | Spielstand des Originals lädt, eigener Spielstand lädt im Emulator | offen |
| S5 | Vorspann (Podunk 1965) aus den Skripten des Spiels | jedes Bild am Prüfpunkt gleich | in Arbeit: der ganze Vorspann (Karten 49, 2, 50, 3, 70) läuft Takt für Takt gleich dem Mitschnitt (15755 von 15755 Durchläufen mit Figurenfeldern und Tonbefehlen, Steuerblöcke und Laufbefehle in `scene/steering`), geht über `IntroScene::done` mit seiner Übergabe in die Karte (`FieldStage::handed_over`, `tests/test_game.cpp`); BG-Seite an allen Prüfpunkten byte-gleich (Zufall der Leerlaufschleife aus dem Mitschnitt, `set_bolt_rng`), E2E-Bild bis 69 gleich außer 55 (Blitz); Pflicht sind alle Prüfpunkte, was abweicht steht mit Grund in `kE2eOpen` und `kE2eAllowed` (`tests/test_e2e.cpp`); offen: HUD am Ende des Vorspanns, Takt der E2E-Prüfpunkte im Vorspann und auf Karte 70, Wegsuche der Spur ($8F97C8, $8F9E74) |
| S6 | Erste spielbare Karte: laufen, Kamera, Kollision, Hund | Bild gleich, Bewegung gleich bei gleichen Eingaben | in Arbeit: BG-Seite der Karten des Vorspanns und von Karte 70 byte-gleich (Zeichen, Tilemaps, CGRAM, Register, HUD, Kachelanimation und Farbzyklen über 2252 Bilder); Spielerfigur ab 72-erste-spielbare-karte: Gehen in acht Richtungen, Anstoßen, Ausweichen an Kanten, Figuren gegen Figuren, Kamera, Knopf- und Trittauslöser, Figurenbild (OAM, Sprite-VRAM), BG1/BG2 und CGRAM in 11 Mesen-Läufen (3074 Bilder, auch Kamera bis zum Kartenrand und Nebenfiguren) Bild für Bild gleich (`tests/test_movement.cpp`); Textfenster schließt nach der Übergabe wie im Original (`scene/text_screen`, E2E 73 pixelgleich); Karte 70 läuft Takt für Takt gegen die Durchläufe des Originals (Uhr in `tests/test_e2e.cpp`, 94 von 94 Durchläufen mit Figur und Kamera gleich, E2E 74 pixelgleich und Pflicht, Kamera-Totzone vom Lader `$90:8ECB`); der Knopfauslöser des Behälters (Skript `$0AA4`) wird auch nach der Übergabe im selben Bild erkannt (Listen, Versatz und Tastenbelegung setzt jetzt der Lader bzw. der Spielstart); die Auslöser starten ihre Skripte (`$8CD241`), das Behälterskript `$9CC913` läuft samt Meldung "Received Bazooka", Klappen, Lauf des Jungen über die gesuchte Spur (`$6C`, `world/path`, `scene/trail`) und Robotern bis zum Kampfbeginn: E2E 75 bis 78 pixelgleich und Pflicht, 802 von 802 Durchläufen mit Figur und Kamera gleich (mit dem Zufall des Originals als Prüfnaht); der Hund heißt wie im Original und folgt im Dschungel (`tests/test_movement.cpp`, `tools/field/dog_capture.py`: 1130 Durchläufe Schritt für Schritt gleich, für sich 568, danach weicht die Wegsuche zum Schnüffelpunkt ab: wie oft und mit welchem Zufall das Original sie je Bild laufen lässt, hängt an seiner Leerlaufzeit (`$8F97C8`), die Engine macht je Durchlauf eine feste Runde); den Schnüffelpunkt `$1455` setzt die Engine selbst (`$8FDC7A`, im Hundetest mit dem Original verglichen); offen: Rennen und Angriff, Kampfzweige des Hundes (`$8FD97B`-`$8FDBD4`) |
| S7 | Erster Kampf: die beiden Roboter | gleiche Treffer und Schäden bei gleichen Eingaben, besiegbar | in Arbeit: Angriff, Hieb, Trefferwurf, Schaden, Reaktion, Munition, Geschosse (`$4C`, `$90DCC7`) und die Todesanimation der Roboter (`scene/fight`, `scene/effects`). Die Roboter handeln selbst (`scene/monster`, Gegnerlogik `$8FD2F5` auf den Steuerblöcken des Hundes). `tests/test_fight.cpp` vergleicht 990 Bilder ab 21239 gleich (Junge, Roboter mit Zustand, Ziel und Lage, Munition, Effektliste, 9 Treffer, Töne, OAM und Sprite-VRAM an 4 Bildern) mit zwei Prüfnähten, Zufall und Weite der Wegsuche (`$8F97C8`), beides hängt an der Rechenzeit des Originals; mit dem Zufall allein sind es die Bilder bis 21760, und ohne Naht laufen, schießen und treffen die Roboter ab Prüfpunkt 78, E2E 75 bis 78 ohne Ausnahme für den Effekt; offen: Tod, Erfahrung und Sieg (`$8CD232`, `$8FB28F`, `$8F827A`), HUD-Ziffern, Schadenszahlen und Blinken (`$8F911A`, `$90D87B`, `$8F950B`), Ton der vollen Ladung (`$8FCC00`), E2E 93 und 94 |
| S8 | Ringmenü mit allen Menüpunkten | jedes Menübild gleich | in Arbeit: Ringe, Zielwahl (`scene/field_target`) und die Seiten Player Status, Weapon Skill, Window Prefs und Control Prefs samt Rückweg aufs Feld (`scene/field_page`, `page_*`, `MapSnes::return_from_menu`); E2E 79 bis 92 pixelgleich und Pflicht, VRAM, CGRAM und OAM gleich bis auf die benannten Reste (`kE2eAllowed`: Zeichen der Titelkarte und Sprite-Plätze aus den Blitzen des Vorspanns, alle unsichtbar); das Feld nach der ersten Seite Byte für Byte wie das Original (`tests/test_ring_field.cpp`); offen: Action (`$8D8274`, steht im Statusring des Slice, hat aber keinen Prüfpunkt), Seite des Hundes (`$8DA7B9`, R auf Player Status), Alchemie-Seite (`$8DC0BE`), Stereo/Mono mit Select (SRAM `$306000`, `$8D9E64`), Gegenstände und Formeln anwenden (`$8EA777`, `$8EA873`); die Tasten auf den Seiten und in der Zielwahl sind aus dem Code, nicht gemessen |
| S9 | Jet und Bruchlandung | Bilder gleich | offen |
| S10 | Dschungel: rumlaufen | Bild und Bewegung gleich | offen |

**Weg zur eigenen Engine ohne SNES-Grenzen** (Vorgabe vom 06.12.2026: "dann bau das erstmal so, aber immer mit dem State im Hinterkopf, dass wir das dann rüberbiegen auf nativen, SNES-losen Code"): Vorerst bauen die Szenen den Bildzustand im SNES-Format (`PpuState`), weil sich nur so jedes Bild byte-genau gegen das Orakel beweisen lässt. Ziel ist danach eine eigene Ausgabe ohne SNES-Grenzen (breiter, mehr Karte, keine Sprite-Grenzen, HUD am Rand). Deshalb gilt schon jetzt:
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
| M2 | Zeichnen | Software-Zeichnen, `-shot`, Galerie; offen: D3D11 mit WARP, Prioritäten, Parallaxe, Animation, Kamera, Anzeige-Tests (#3372) |

Ton rückt nach vorn (S2 statt M8), weil schon das Titelbild Musik hat. Der Musiktreiber ist als C++-Nachbau des Square-Treibers gebaut (bit-genau, kein SPC700 zur Laufzeit), so auch öffentlich (Entscheidung 06.12.2026).

Verlorene Takte: Wo das Original unter CPU-Last Hauptschleifen-Durchläufe verliert (z. B. Titel ab dem Blitz), prüfen die Tests Takt für Takt (Bild F des Orakels gegen den Szenenstand nach so vielen Takten, wie das Original bis F geschafft hat). Die Engine ruckelt nicht nach; die Ruckler ließen sich nur mit einem CPU-Zeitmodell vorhersagen. Entscheidung (06.12.2026): "keine Ruckler nachbauen, alles verbessern". Ruckler und verlorene Takte des Originals werden nie nachgebaut, auch nicht als Option; die Engine läuft immer flüssig. Folge, die so gewollt ist: Wo das Original Takte verliert (z. B. Titel ab dem Blitz ohne Tastendruck), läuft unser Ablauf etwas früher weiter als eine Aufnahme des Originals; die Tests vergleichen dort Takt für Takt.

Dasselbe gilt für Arbeit, die das Original in der übrigen Rechenzeit eines Bilds macht: die Leerlaufschleife `$8F97C8` (Wegsuche der Steuerblöcke) dreht dabei den Zufall weiter, so oft die Zeit reicht (secret-of-evermore-re docs/movement.md). Die Engine baut das nicht nach; wo der Zufall sichtbar wird (Beben, Blitze), prüfen die Tests nur, was nicht vom Zufall abhängt (benannte Ausnahmen in tests/test_intro.cpp und tests/test_e2e.cpp). Auslegung der Entscheidung oben, von der Auftraggeber nicht ausdrücklich bestätigt. Ebenso hängt der Bildtakt der Figurenschleife `$0F38` beim Verlassen des Titels im Original davon ab, wann START kommt und wie viele Takte bis dahin verloren gingen; er ist damit Spielereingabe, kein Zustand. Der Vergleich mit dem Orakel übernimmt ihn an einer benannten Prüfnaht (`IntroSeam` in `engine/game/flow.h`, gesetzt nur von `tests/test_e2e.cpp`) aus Prüfpunkt 20, wie er die Eingabezeitpunkte übernimmt; das Spiel setzt die Naht nie (Entscheidung der Koordination, 06.12.2026).

Öffentlich auf GitHub geht das Repo mit dem ersten Bild aus der eigenen Extraktion (Entscheidung 05.12.2026), mit normaler History (HANDBUCH.md Abschnitt 15). Bis dahin nur auf dem eigenen Server.

## Offene Punkte

- WARP zeichnet auf dem Build-Rechner ohne GPU pixelgleich (1920x1080 mit Auslesen 4,4 bis 5,4 ms, Hardware 3,5 bis 4,3 ms); auf dem GitHub-Runner noch nicht gemessen.
- Mesen-Schalter für reproduzierbare Läufe nur auf der Kommandozeile (`soe.mesen.run(..., args=[...])`): `--snes.port1.type=SnesController` (sonst wirkt `emu.setInput` nicht), `--snes.ramPowerOnState=AllZeros`, SRAM leeren.
- Die Europa-ROM läuft mit 50 Hz; Szenen und Orakel zählen PAL-Bilder. Mit welchem Takt die App abspielt (Plan: 60 Hz), entscheidet der Auftraggeber, bevor die App Szenen abspielt.
- Mesen2 läuft unsichtbar mit `--testRunner --noAudio`, aber nur mit einer portablen `settings.json` neben `Mesen.exe` (sonst zeigt Mesen vor dem Testrunner den Einrichtungsassistenten) und `"Debug":{"ScriptWindow":{"AllowIoOsAccess":true}}` (sonst haben Lua-Skripte kein `io`/`os`). Liegt unter `.local/tools/mesen`.
- Auf Karten mit Parallaxe (z. B. 56, 65) liegt die vordere Ebene in `-shot` versetzt, weil sie im Spiel anders scrollt; kommt mit M2.
- Das Setup nimmt noch keine ROM in einer .zip an.
