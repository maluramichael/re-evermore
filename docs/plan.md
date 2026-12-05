# Plan und Technik

Eigene Engine für Secret of Evermore (Squaresoft, SNES, 1995). Herleitung, Quellen und die Entscheidungen stehen in [exploration.md](exploration.md); hier steht, wie gebaut wird und wie weit es ist. Ersetzt `docs/xp-build.md` der anderen re-Projekte, weil es kein XP-Ziel gibt.

## Ziel

`evermore.exe` bekommt die eigene ROM des Spielers (Secret of Evermore (Europe)), setzt sie beim ersten Start einmalig in eigene Daten um und läuft danach nur mit diesen Daten. Kein Emulator und kein ROM-Code zur Laufzeit. Skripte und Animationen kommen als Bytecode aus der ROM und laufen in eigenen Interpretern, Grafik und Ton sind eigener Code, die übrige Spiellogik ist nachgebaut. Am Ende ist das ganze Spiel vom Titel bis zum Abspann spielbar.

## Technik

- **Plattform:** nur modernes Windows (ab 10), x64. Visual Studio 2022 (Toolset v143), C++20, statische Runtime, CMake ab 3.20. Kein v141_xp, keine XP-Abnahme. Bewusste Abweichung vom Playbook (Entscheidung 05.12.2026, HANDBUCH.md Abschnitt 1 "Projekte ohne XP-Ziel").
- **Bauen:** `pwsh -File tools/build.ps1` (höchstens 4 parallele Jobs, Test im Hintergrundmodus gegen `.local/roms`). `tools/build-setup.ps1 [-Version x.y.z]` baut wie die CI und testet ohne ROM.
- **Compiler-Optionen:** `/W4 /WX /utf-8 /EHsc /permissive- /Zc:__cplusplus /MP4`, Definitionen `WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE`.
- **Grafik (ab M2):** Direct3D 11 mit WARP als Rückfall statt D3D9 plus GDI. WARP ist der Software-Rasterer von Direct3D 11, auf jedem Windows ab 10 vorhanden, und zeichnet auch auf dem GitHub-Runner; damit laufen Bildtests in der CI. Virtuelle Fläche 256x224, ganzzahlig skaliert nach HANDBUCH.md Abschnitt 5, mehr Karte auf breiten Schirmen, Status-Streifen am unteren Rand verankert.
- **Ton (ab M8):** Sequenzer des Square-Treibers und ein S-DSP (BRR, ADSR, Gauß-Interpolation, Echo) als eigener Code oder LakeSnes-DSP (MIT), Ausgabe über XAudio2 oder WASAPI. Kein SPC700 zur Laufzeit.
- **Takt:** Spiellogik mit festen 60 Hz wie die US-Fassung, Tempo der Europa-Daten angepasst; Anzeige frei.
- **Fehler des Originals:** treu nachgebaut, jede Behebung als eigene Option.
- **ROM:** Erkennung über SHA1 der kopflosen Datei, alle sechs Verkaufsfassungen mit Namen, angenommen nur Europa (US folgt früh). Daten aus der ROM landen später in einer eigenen Datendatei unter `%LOCALAPPDATA%\re-evermore` (Formatversion und ROM-Hash im Kopf).
- **Orakel:** Mesen2 mit Lua als Werkzeug für die Entwicklung (Dumps von VRAM, CGRAM, OAM, WRAM), nie Teil der Engine. Tests mit ROM-Daten laufen lokal und auf GitHub als übersprungen.

## Aufbau

Abhängigkeiten nur von oben nach unten: `app`, `launcher` → `platform` → `gfx` → `world` → `codec`, `rom` → `core`.

| Ort | Inhalt |
|---|---|
| `engine/core/` | `background.h` (Hintergrundmodus `EVERMORE_BACKGROUND`), `log` (Protokoll), `sha1` (CNG) |
| `engine/rom/` | `rom_check` (Fassung erkennen, Kopierkopf, ROM laden, Texte für Oberfläche und Setup) |
| `engine/codec/` | `codecs`: LZSS (Opcode 3), 2D-Wortcodec des Rasters (Opcode 7, mit Startzähler `fc4`), 16-Modus-Kachelcodec |
| `engine/world/` | `room`: Raum-Blob lesen (Kopf, Auslöser, Familien, Block 1 bis 3, Animation, Gras), Zeichen und Paletten |
| `engine/gfx/` | `image` (Bild, BMP für `-shot`), `room_draw` (Karte in Software zeichnen: BG2, dann BG1) |
| `engine/platform/` | `window` (Win32-Fenster, Startgröße, Hintergrundmodus) |
| `app/` | `evermore.exe`: `main.cpp`, `options` (Kommandozeile), Icon und Manifest (PerMonitorV2) |
| `launcher/` | `re-evermore-launcher.exe`: ROM wählen und prüfen, Karte wählen, Play; `launcher.ini` neben der Exe |
| `setup/` | `re-evermore-setup.exe`: fragt nach der ROM, installiert pro Benutzer nach `%LOCALAPPDATA%\Programs\re-evermore` |
| `tests/` | `evermore_test.exe <rom-ordner> [filter]`, Fälle mit ROM-Daten über `EVERMORE_TEST_DATA` |
| `tools/` | `build.ps1`, `build-setup.ps1`, `release.ps1`, `progress.py`, `make-icon.ps1`, `check-names.ps1`, `machine.ps1` |
| `progress/` | `features.txt` (alle Funktionen des Spiels), `results.json`, `verlauf.csv` |

## Kommandozeile (Stand erstes Bild)

```
evermore.exe [-rom <datei>] [-room <id>] [-shot <datei.bmp>] [-check] [-background] [-quit <s>] [-version]
re-evermore-launcher.exe [-rom <datei>] [-background] [-quit <s>] [-play]
```

`-room` wählt die Karte (Vorgabe 16), das Fenster zeigt den ersten 256x224-Ausschnitt ganzzahlig skaliert. `-shot` speichert die ganze Karte als BMP und beendet (Galerie: `tools/shots.ps1`, Liste `docs/images/shots.txt`). `-check` prüft nur die ROM. `-quit` beendet nach s Sekunden und setzt den Hintergrundmodus. Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt. Protokoll in `evermore.log` neben der Exe.

Setup still: `re-evermore-setup.exe /S /rom <datei> [/desktop] [/force]`, `/S /uninstall`; Exitcodes 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt. Protokoll `%TEMP%\re-evermore-setup.log`.

## Meilensteine

| Nr | Inhalt | Fertig, wenn | Stand |
|---|---|---|---|
| 0 | Gerüst nach Playbook ohne XP-Teile, ROM-Prüfung, Hintergrundmodus, Icon, Setup, CI, `features.txt` | leeres Fenster startet unsichtbar im Test, CI baut das Setup, ROM-Prüfung für alle sechs Fassungen getestet | fertig (#3369) |
| 1a | Formatlücken schließen (Kachel-Index-Tabelle, Palettenwahl, Opcode 7, Datensätze, Europa-Dialoge), Ergebnis in `secret-of-evermore-re` | alle 127 Karten rein aus der ROM byte-genau gleich den Emulator-Dumps, Europa-Dialoge lesbar | in Arbeit (#3370): Kacheltabelle `$EF0000`, Paletten `$9D:C323`, Datensätze (drei Scheiben in Block 3), Grafikliste (Block 1) und der Startzähler des Rasters sind gefunden; Karten 1, 16, 24, 56, 97 gegen Dumps geprüft; offen: alle 127 im Vergleich, Europa-Dialoge |
| 1b | Extraktion in C++, eigene Datendatei | Engine erzeugt die Datendatei aus der Europa-ROM, Test gegen die Python-Ausgabe | in Arbeit (#3371): Codecs und Raumparser in C++, alle 127 Karten dekodiert, Karten 16 und 56 pixelgleich zur Referenz; die Datendatei auf der Platte fehlt noch |
| 2 | Karten zeichnen, Anzeige nach Playbook | alle 127 Karten pixelgleich zum Emulator-Bild im 256x224-Ausschnitt | in Arbeit (#3372): Karte in Software gezeichnet (GDI), `-shot`, Galerie, Launcher; offen: D3D11-Renderer, Prioritäten, Parallaxe der vorderen Ebene, Paletten- und Kachelanimation, Kamera |
| 3 | Figuren und Animation | Junge und Hund laufen mit dem Takt des Originals | offen |
| 4 | Steuerung und Welt | durch Podunk und den ersten Dschungel laufen | offen |
| 5 | Skript-VM | Vorspann bis zur Übergabe an den Spieler aus Skripten | offen |
| 6 | Kampf | Thraxx besiegbar, Formeln gegen Emulator-Werte getestet | offen |
| 7 | Menüs und Speichern | speichern, laden, SNES-Spielstand importieren | offen |
| 8 | Ton | Musik aller Gebiete gleich dem SPC-Abzug | offen |
| 9 | Ganzes Spiel | vom Titel bis zum Abspann | offen |

Öffentlich auf GitHub geht das Repo mit dem ersten Bild aus der eigenen Extraktion (Entscheidung 05.12.2026), mit normaler History (HANDBUCH.md Abschnitt 15). Bis dahin nur auf dem eigenen Server.

## Offene Punkte

- WARP auf dem GitHub-Runner ist noch nicht gemessen (kommt mit dem ersten Renderer in M2, Ergebnis an das Playbook).
- Mesen2 läuft unsichtbar mit `--testRunner --noAudio`, aber nur mit einer portablen `settings.json` neben `Mesen.exe` (sonst zeigt Mesen vor dem Testrunner den Einrichtungsassistenten) und `"Debug":{"ScriptWindow":{"AllowIoOsAccess":true}}` (sonst haben Lua-Skripte kein `io`/`os`). Liegt unter `.local/tools/mesen`.
- Auf Karten mit Parallaxe (z. B. 56, 65) liegt die vordere Ebene in `-shot` versetzt, weil sie im Spiel anders scrollt; kommt mit M2.
- Das Setup nimmt noch keine ROM in einer .zip an.
