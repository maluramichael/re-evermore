# Exploration: Secret of Evermore als eigene C++-Engine

Archiv: Stand 05.12.2026, wird nicht gepflegt. Aktuell sind die Dateien im [Doku-Index](../README.md).

Stand 05.12.2026 (#3366). Ziel: eine eigene Engine in C++ für Secret of Evermore (Squaresoft, SNES, 1995), die beim ersten Start einmalig die ROM des Spielers in eigene Daten umsetzt und danach nur noch mit diesen Daten läuft. Kein Emulator, kein ROM-Code zur Laufzeit. Gebaut nach dem Playbook (`re-playbook/HANDBUCH.md`).

Kennzeichnung: **geprüft** heißt in dieser Session selbst nachgesehen (Lauf, Datei, GitHub-API). **laut Recherche** heißt aus Recherche-Agenten übernommen, nicht einzeln gegengeprüft.

## Kurzfassung

- **Es gibt schon Ports, aber keinen wie diesen.** Seit Oktober 2026 sind drei statische Recompilierungen auf Basis von snesrecomp entstanden. Evertopia (US-ROM) ist spielbar und veröffentlicht, mit Widescreen, für Windows x64, Linux und Android. Alle drei führen übersetzten 65816-Code des Originals und eine emulierte PPU/APU aus und stehen unter PolyForm Noncommercial. Eine Godot-Engine (glitchbunny0, seit 03.12.2026) verfolgt dieselbe Idee wie re-evermore (ROM einmal importieren, eigene Engine), kann aber nur den Vorspann und hat keine Lizenz. Eine datengetriebene C++-Engine für das ganze Spiel oder für PAL gibt es nicht.
- **Die wichtigste fremde Quelle ist MIT:** r-bin/everscript-vscode (Zweig `develop`) mit 273 Disassembly-Dokumenten, 519 rekonstruierten C-Dateien, einem ROM-Zerleger und Doku zu Kampf, Skript-VM, Animation, Ton und Speicherständen. Ein Haken: Die Rekonstruktion bezieht sich auf die US-ROM und deckt laut eigenem Fortschrittsbericht rund 10 % der Code-Bytes ab.
- **Der eigene Stand trägt die Formate, aber noch keine Extraktion ohne Emulator.** Die Python-Extraktion aus `secret-of-evermore-re` läuft rein aus der ROM in 7 Sekunden durch, liefert dabei aber nur Texte, Schriften, Paletten, BRR-Samples und Kartenkennungen. Fertige Karten kommen bisher nur über Mesen2. Vor dem ersten Engine-Bild müssen fünf Formatlücken zu (Abschnitt "Was fehlt").
- **Empfehlung:** eigene, datengetriebene Engine (Weg C unten). Skripte und Animationen laufen als Bytecode aus der ROM in eigenen Interpretern, Grafik über einen eigenen Renderer nach Playbook, Spiellogik von Hand nachgebaut. Mesen2 bleibt Werkzeug zur Entwicklung (Orakel für Tests), nie Teil der Engine. Der Weg ist seit dem 05.12.2026 bestätigt, die Entscheidungen stehen in Abschnitt 7.

## 1. Eigener Stand: secret-of-evermore-re

Repo github.com/maluramichael/secret-of-evermore-re (lokal als Nachbarordner `../secret-of-evermore-re`), MIT, ein Commit (`8d1ef96`), Python, rund 17.500 Zeilen mit Lua- und Ghidra-Skripten.

| Bereich | Stand laut Doku | Für die Engine |
|---|---|---|
| ROM, Regionen, Datentabellen (`docs/rom.md`, `soe/rom.py`) | Europa geprüft, US nur für Dialoge, andere Regionen fallen auf Europa zurück | Grundlage der ROM-Prüfung; Tabellen je Region fehlen |
| Kompression (`docs/compression.md`, `soe/lz.py`, `soe/mapbake.py`) | LZSS (Opcode 3), 2D-Wort-LZ (Opcode 7), 16-Modus-Kachelcodec, Null-Wort-Spritecodec, gegen Emulator-Dumps byte-genau | direkt nach C++ portierbar; Opcode 7 weicht auf Karte 24 ab Wort 298 ab |
| Karten (`docs/maps.md`, `soe/maps.py`, `mapdata.py`, `maplayers.py`) | alle 127 Karten über den Emulator, reine ROM-Dekodierung nur an Beispielkarten (16, 97) | Kopf, Trigger, Kollision, BG1/BG2 bekannt; Kachel-Index-Tabelle und Palettenwahl fehlen |
| Sprites (`docs/sprites.md`, `soe/anim.py`, `boysprites.py`, `playersprite.py`) | Animations-VM (Bank `$D0`), Metasprites, Aktions-Tabelle, Junge vollständig aus der ROM, pixelgenau | Animations-VM lässt sich als Interpreter übernehmen; Hund, NPCs, Gegner offen |
| Text (`docs/text.md`, `soe/text.py`, `dialogue.py`) | Schriften, Menütexte, Kartennamen geprüft; Dialog-Codec nur für die US-ROM | Europa-Dialoge sind **nicht** dekodiert (Offsets unbekannt) |
| Skript-VM (`docs/scripts.md`, `soe/script.py`) | Längen aller 61.018 Befehle stimmen, Semantik teils offen | Grundlage des Skript-Interpreters |
| Ton (`docs/audio.md`, `soe/audio.py`, `soundcall.py`) | BRR-Samples statisch, Musik nur als SPC-Abzug über den Emulator; Treiber-Revision und Sequenzformat offen | Sequenzformat muss noch erschlossen werden |
| RAM-Karte, Labels (`docs/memory-map.md`, `docs/labels.md`) | 114 Labels, gemischt geprüft und extern | Orientierung für Logik-Nachbau |
| Methode (`docs/emulator-techniques.md`, `docs/methodology.md`) | "Spiel rendern lassen", Known-Plaintext gegen Dumps, Byte-genau-oder-nicht-fertig | wird zum Testorakel der Engine |

Gemessen in dieser Session (Europa-ROM, `uv run --no-project --with pillow python -m soe`, Ausgabe nach `.local/extract-eu`), **geprüft**:

| Domäne | Ergebnis |
|---|---|
| data | Fehler: braucht einen Klon von soerominfo unter `third_party/` (GPL-3, nicht mitgeliefert) |
| text | 453 Texte, 127 Kartennamen |
| fonts | 2 Schriften mit je 383 Zeichen |
| palettes | 155 Paletten, 25 Figurenpaletten |
| gfx, sprites | Übersichtsbögen, keine fertigen Sprites |
| audio | 51 Instrumente (BRR nach WAV), 59 Songzeiger |
| maps | 127 Kartenköpfe, Trigger und Kollisionsprüfung, **keine fertigen Karten** |

Gleicher Lauf auf den anderen Fassungen: US scheitert an Text und Karten (keine US-Offsets), Deutschland, Frankreich und Spanien scheitern am Text (Prüftext "Bone Crusher" fehlt, übersetzt), Karten- und Tonteil laufen dort durch. Ob die Karten dort wirklich stimmen, ist nicht geprüft.

Blogbeiträge dazu (gelesen): "Secret of Evermore aufgemacht und das Spiel selbst rendern lassen" und "Der Junge kommt jetzt komplett aus dem ROM" auf malura.de. Kernaussagen: Karten kommen über einen Haken am Kartenlader (`$908F68`, Karten-ID `$0ADB`) aus dem laufenden Spiel, die Posen des Jungen über die Animations-VM aus Bank `$C8` mit dem echten Takt, und eine falsche Übergabe einer früheren Session hat eine ganze Sitzung gekostet. Daraus folgt für die Engine die Regel aus `methodology.md`: nichts glauben, was nicht disassembliert oder gemessen ist.

## 2. ROM-Fassungen

Alle sechs Verkaufsfassungen liegen lokal unter `.local/roms` (Quelle in `.local/machine.json`). SHA1 der kopflosen Datei, **geprüft**:

| Fassung | SHA1 | Rolle |
|---|---|---|
| Europe (englisch, PAL) | `ae17166919fdfdf26cc5771f83cfd19eaf71806c` | Hauptziel, alle eigenen Offsets |
| USA | `79e7738630fff5699217ef58ecc421bc8fcbcd89` | Ziel fast aller Community-Arbeit (Recomps, everscript, evermizer) |
| Germany | `5e5c2082526690d05f962c3ffbd7e080c681bfa4` | Offsets in DE-SoE-Tools und souls-of-evermore |
| France | `8a430c9d6a3dcef974252fe8d946a0d619bb1a61` | |
| Spain Rev 1 | `4363ce4b19e76261f9325ac9a0cce27d97490df2` | Ziel von SoE-Recomp |
| Spain Rev 2 | `c29fe997740bd9b54a07fba7b2b5442a49245aac` | |

Alle sind 3 MiB, HiROM plus FastROM. soerominfo kennt die Tabellen aller sechs (laut Recherche).

## 3. Was es schon gibt

### 3.1 Ports, Recomps und Engines für Secret of Evermore

| Projekt | URL | Lizenz | Stand | Ansatz | Was wir nutzen können |
|---|---|---|---|---|---|
| Evertopia (PoultryTumor) | https://github.com/PoultryTumor/Evertopia | PolyForm Noncommercial 1.0.0 (recomp-ui und LakeSnes-Teile MIT) | v1.1.6 am 05.12.2026, Builds für Windows x64, Linux, Android (geprüft); spielbar laut Issues, "ganzes Spiel getestet" steht nirgends | snesrecomp, US-ROM, Widescreen 16:9/21:9, eigene Soundtracks, Exporter für Karten und SPC | nur Wissen: Widescreen-Fallen (Parallax-Karten, Kartenränder, Kamera `$7E:0059`/`$005B`), HUD-Lage, 69 Song-IDs mit Namen |
| SecretOfEvermoreRecomp (r-bin) | https://github.com/r-bin/SecretOfEvermoreRecomp | PolyForm Noncommercial 1.0.0 | keine Veröffentlichung; zwei Replays (rund 9 Minuten bis Prehistoria) stimmen bei jedem NMI mit MesenCE 2.2.1 überein, 135 Routinen als C (geprüft am README) | snesrecomp plus schrittweise handgeschriebenes C | Wissen und Methode: Replays gegen MesenCE als Prüfung, Fortschritt je Speicherbereich |
| SoE-Recomp (aitorcachero) | https://github.com/aitorcachero/SoE-Recomp | Lizenzdatei von snesrecomp kopiert | v1.1.0 am 11.11.2026 | snesrecomp, spanische PAL-ROM (Rev 1), läuft laut r-bin fast nur im Interpreter | wenig; einziges PAL-Projekt neben unserem |
| evermore-engine (glitchbunny0) | https://github.com/glitchbunny0/evermore-engine | keine | seit 03.12.2026; die ersten 6.581 Bilder (Logo, Titel, Demo) gleich dem Referenz-Emulator, Dschungel-Vorspann bis zur Übergabe an den Spieler (geprüft am README) | Godot 4, Importer baut Ressourcen aus der eigenen ROM ("revision G"), Ton über eingebetteten bsnes-SPC700/DSP (GPLv3) | nur Wissen; am nächsten an unserer Idee, gut zum Vergleichen |
| Mystery of Evermore | https://www.mysteryofevermore.com/ | geschlossen | Alpha 0.0.5, bis Thraxx, ohne Hund (laut Recherche) | Nachbau mit US-ROM plus Asset-Datei | nichts; zeigt, dass ein Nachbau schon versucht wurde |
| Leere oder aufgegebene Repos | r-bin/SecrefOfEvermoreRecomp, overbaal/Port-Secret-of-Evermore-for-3DS, mehrere Unity-Übungen (ArneKlaver, timothythiecke, TackyTortoise, ArneDePontieu, 3dquake, enigmanark), CoobyPls/SecretOfEvermoreGB | | | | nichts |

Rahmenwerk: **snesrecomp** (https://github.com/RetroPortingToolKit/snesrecomp), PolyForm Noncommercial, Beta, übersetzt 65816 nach C, behält einen Interpreter und emuliert PPU und APU zur Laufzeit, baut nur mit MinGW. Für "kein ROM-Code zur Laufzeit" ungeeignet, nur als Vergleich.

### 3.2 Forschung, Disassembly, rekonstruierter Code

| Projekt | URL | Lizenz | Stand | Inhalt | Nutzen |
|---|---|---|---|---|---|
| everscript-vscode (r-bin) | https://github.com/r-bin/everscript-vscode (Zweig `develop`, `main` ist leer) | **MIT** (LICENSE und package.json auf `develop`, geprüft) | aktiv, letzter Push 05.12.2026 | `docs/disassembly/` (273 Dateien: Hauptschleife, NMI, Raumlader, Skript-VM, Dialog-Codec, Animations-VM, Kampf, Bosse, Hunde-KI, Mode-7-Flug, Wetter, SPC-Übergabe, Speichern), `reconstructed-c/` (519 Dateien, Bänke 80 bis 91, B1, C4, FF), `tools/open-evermore` (ROM in benannte Teile zerlegen und wieder zusammensetzen), `standalone-c-rom`, `wiki/`. Fortschritt laut `PROGRESS.md`: 403 Funktionen benannt, rund 9,8 % der Code-Bytes per CDL erfasst | **Code und Wissen nutzbar**, mit Namensnennung. Alles bezieht sich auf die US-ROM, Adressen für Europa einzeln nachprüfen |
| everscript (r-bin) | https://github.com/r-bin/everscript | MIT | letzter Push 27.10.2026 | Compiler `.evs` nach Skript-Bytecode, `core.evs` mit Opcode-Bedeutungen, Karten- und Enum-Namen | Opcode-Semantik der Skript-VM; mitgelieferte fremde Patches ausnehmen |
| SecretOfEverhack (Gemini-REbirth) | https://github.com/Gemini-REbirth/SecretOfEverhack | keine | 2019 | Übersetzungswerkzeuge, Dialog-Dekompressor in 65816, IDA-Datenbank der US-ROM | Wissen (Dialog-Codec ist schon übernommen) |
| soe-tools (black-sliver) | https://github.com/black-sliver/soe-tools | keine | 2021 | Notizen zu Kachel- und Spritekompression, Sprite-Aufbau | Wissen |
| GameInfo (TheAnsarya) | https://github.com/TheAnsarya/GameInfo | Unlicense | 2026 | zwei CDL-Dateien (Code/Daten) und ein TAS-Film für die US-ROM | Code-Daten-Trennung als Startpunkt |
| som-decomp (cidwel) | https://github.com/cidwel/som-decomp | GPL-3.0 (geprüft) | Okt. 2026 | Secret of Mana US: byte-genauer Neubau, laut Beschreibung 99,2 % als passende Quelle, 96,6 % des Codes als getestetes C | Vorbild für Methodik; gleicher Hersteller, Codec- und VM-Familie ähnlich (Wissen, kein Code wegen GPL) |

Hinweis: In everscript-vscode (`docs/recomp/other-projects.md`) führt r-bin unser `secret-of-evermore-re` als "off limits" für deren Code, weil es Werkzeuge nennt, die ihre `AGENTS.md` als Quelle ausschließt (geprüft). Für uns ändert das nichts an der Nutzbarkeit ihres MIT-Materials, für eine Zusammenarbeit ist es wichtig zu wissen.

### 3.3 Werkzeuge, Randomizer, Editoren

| Projekt | URL | Lizenz | Nutzen |
|---|---|---|---|
| evermizer, pyevermizer (black-sliver) | https://github.com/black-sliver/evermizer | GPL-3 (Patches in `patches/` gemeinfrei) | Wissen: Orte, Kürbisse, Bosse, Flags, Liste der Fehler im Original |
| Archipelago `worlds/soe` | https://github.com/ArchipelagoMW/Archipelago/tree/main/worlds/soe | MIT | Fortschrittslogik |
| ap-soeclient, evermizer-tracker-package, r-bin/snes-scripts | github.com/black-sliver/ap-soeclient, github.com/Cyb3RGER/evermizer-tracker-package, github.com/r-bin/snes-scripts | MIT | RAM-Adressen für Gegenstände und Flags |
| SoETilesViewer, SoEScriptDumper (black-sliver) | https://github.com/black-sliver/SoETilesViewer, https://github.com/black-sliver/SoEScriptDumper | GPL-3 | Wissen (Codecs, Opcode-Tabelle, schon übernommen) |
| soerominfo (millanzarreta) | https://github.com/millanzarreta/soerominfo | GPL-3 | Tabellen-Offsets aller sechs Fassungen (Wissen); der `data`-Teil unserer Extraktion hängt heute daran |
| DE-SoE-Tools (megalomon) | https://github.com/megalomon/DE-SoE-Tools | Apache-2.0 angegeben, aber Port von GPL-Werkzeugen | geprüfte DE-Offsets als Wissen |
| SOE-SRAM-Editor (HunterStanton) | https://github.com/HunterStanton/SOE-SRAM-Editor | MIT | Prüfsumme und Aufbau der Speicherstände, für Import von SNES-Spielständen |
| soesrame (John David Ratliff) | https://github.com/jdratlif/soesrame | GPL-2 | Wissen |
| Fan-Übersetzung Japanisch (progre) | https://github.com/progre/secret-of-evermore-ja | keine | Wissen: Textfenster, Zeiger |

### 3.4 Dokumentation und Community-Wissen

| Quelle | URL | Lizenz | Inhalt |
|---|---|---|---|
| SRAM-Dokument (John David Ratliff) | https://games.technoplaza.net/soesrame/sram-doc.txt, Spiegel https://wiki.superfamicom.org/secret-of-evermore-sram-format | GFDL 1.2+ | 4 Plätze à 0x331 Byte, Prüfsumme (Startwert US 0x043F, EU 0x16FF) |
| RAMsetta Stone (Phonymike) | https://www.romhacking.net/documents/831/ | keine | SRAM- zu WRAM-Adressen |
| assassin17 Fehlerbehebungen | http://assassin17.brinkster.net/soe_patches.htm | keine | Disassembly fehlerhafter Stellen im Original und Behebungen für US und EU, EXP-Tabelle |
| TASVideos | https://tasvideos.org/231G, https://tasvideos.org/6610S | | Überlauf der Alchemie-Geschosse bis Codeausführung (Grenze der Geschoss-Plätze) |
| speedrun.com, GameFAQs, StrategyWiki, Fandom | https://www.speedrun.com/secret_of_evermore, https://gamefaqs.gamespot.com/snes/588645-secret-of-evermore | | Routen, Alchemie-Listen; Seiten blockten den Abruf, nicht geprüft |
| VGMaps | https://vgmaps.com/Atlas/SuperNES/index.htm | | rund 65 Kartenbilder als Sichtvergleich |
| Data Crystal, TCRF | https://datacrystal.tcrf.net/wiki/Secret_of_Evermore, https://tcrf.net/Secret_of_Evermore | | nur verzeichnet, nicht geöffnet (Regel: tcrf.net wird nicht aufgerufen) |
| Super Famicom Dev Wiki, Seiken Densetsu 2 | https://wiki.superfamicom.org/seiken-densetsu-2 | | Codec- und VM-Familie bei Square |
| awesome-secret-of-evermore | https://github.com/maluramichael/awesome-secret-of-evermore | Apache-2.0 | eigene Linkliste; Interviews (Brian Fehdrau zu den Werkzeugen SAGE und SIGIL), Handbücher, No-Intro-Hashes |

ROM-Hacks mit Quelltext (Wissen, keine Lizenz): Casual Run (andrewclunn), zweiter Held statt Hund (Silentfan86), Souls of Evermore (NumDog, SphereTrade, deutsche ROM). Musik: OC ReMix SPC-Satz (https://ocremix.org/chip/6211) als Vergleich für einen eigenen Abspieler.

### 3.5 Vergleichbare SNES-Nachbauten

| Projekt | URL | Lizenz | Was daran lehrreich ist |
|---|---|---|---|
| zelda3 (snesrev) | https://github.com/snesrev/zelda3 | MIT | Einmalige Extraktion der eigenen ROM (Hash geprüft) in `zelda3_assets.dat`, danach keine ROM mehr; Vergleichsmodus, der das Original nebenher laufen lässt und den RAM je Bild vergleicht; Tontreiber nach C portiert, nur der DSP bleibt emuliert. Behält aber die emulierte PPU (LakeSnes) |
| smw, sm (snesrev) | https://github.com/snesrev/smw, https://github.com/snesrev/sm | MIT | gleicher Aufbau; sm braucht die ROM noch zur Laufzeit |
| LakeSnes | https://github.com/elzo-d/LakeSnes | MIT, archiviert 12/2023 | C-Kern (65816, PPU, SPC700, DSP); DSP als Kandidat für den Ton |
| ebsrc (EarthBound) | https://github.com/Herringway/ebsrc | keine angegeben | Disassembly mit YAML-gesteuerter Extraktion |
| FF6-Disassemblies | https://github.com/everything8215/ff6 | | Square-Formate der Zeit |

Rechtslage dieser Projekte (laut Recherche): kein ROM und keine Spieldaten im Repo, die eigene ROM wird per Hash geprüft. Gegen zelda3, sm und smw ist bis heute kein Takedown bekannt, zelda3 steht sogar auf Flathub. Takedowns gab es anderswo (re3/reVC durch Take-Two, Nintendo gegen Fan-Projekte). Gegen ein SNES-Projekt von Square Enix ist nichts bekannt; Mystery of Evermore soll um 2017 eine Abmahnung bekommen haben (nur aus zweiter Hand, nicht geprüft).

### 3.6 Ton: Bibliotheken und Werkzeuge

| Projekt | Lizenz | Nutzen |
|---|---|---|
| LakeSnes `dsp.c`, `spc.c` | MIT | eingebetteter S-DSP, passt zu MIT und statischem Linken |
| blargg snes_spc / Game_Music_Emu | LGPL 2.1 | genau, aber statisch gelinkt mit Auflagen; nur als Referenz oder DLL |
| VGMTrans | zlib | Parser für Square-AKAO-Sequenzen, Vorlage für das Sequenzformat |
| split700 | MIT | BRR nach WAV |
| bsnes (in evermore-engine) | GPLv3 | nicht übernehmen |

### 3.7 Analysewerkzeuge

Mesen2 (GPL-3, archiviert 06/2026) und Nachfolger MesenCE (https://github.com/nesdev-org/MesenCE) mit Lua, schon Kern unserer Methode. Ghidra mit 65816-Modul (Labels aus `secret-of-evermore-re`), DiztinGUIsh (GPL-3, CDL-Import), asar (Assembler, nur für Prüf-Patches), bsnes-plus.

## 4. Was fehlt

Für die Extraktion ohne Emulator (Voraussetzung für das erste Bild):

1. **Kachelgrafik der Karten:** Die Europa-Tabelle "Kachelblock-Index zu ROM-Offset" ist nicht gefunden, die Dekodierroutine im Spiel nicht benannt. Heute werden Blöcke per Known-Plaintext gegen einen VRAM-Dump gesucht (239 von 256 auf Karte 16).
2. **Palettenwahl:** Welcher 224-Byte-Block in Bank `0x1D` zu welcher Karte gehört, ist offen.
3. **Opcode 7** weicht auf Karte 24 ab Wort 298 ab.
4. **Aufbau der Kachel-Datensätze:** Wie der dritte Block zu den fertigen 8-Byte-Datensätzen wird.
5. **Europa-Dialoge:** Offsets der Tabellen des Dialog-Codecs in der Europa-ROM unbekannt (`soe/dialogue.py` schreibt dort nur einen Diagnosebericht).

Für die Engine darüber hinaus:

- Semantik der Skript-Opcodes, die noch mit `?` markiert sind; der Interpreter bei `$8CEE44` (meistgerufene Routine) ist nicht zugeordnet.
- Animationsskripte für Hund, NPCs und Gegner.
- Kampf: Schadens- und Trefferformeln, Waffen-Aufladung, Gegner- und Boss-KI, Alchemie samt Stufen. Gute Vorlage in everscript-vscode `docs/disassembly/combat`, aber US-Adressen.
- Musiktreiber und Sequenzformat (Square, Revision offen; everscript nennt ihn "Wolfgang", laut Recherche).
- Menüs (Ringmenü), Speicherstände, Mode 7 (Windwalker-Flug), Wetter- und Sondereffekte.
- Europa-Adressen für alles, was die Community für die US-ROM gefunden hat.

Was niemand hat: eine vollständige, frei lizenzierte Beschreibung von Kampf, KI, Zufall und Musiktreiber; eine Engine ohne ROM-Code; irgendetwas für PAL außer unserem Repo, den deutschen Werkzeugen und soerominfo.

## 5. Wege und Entscheidung

| Weg | Beschreibung | Für | Gegen |
|---|---|---|---|
| A: Recomp | snesrecomp auf die Europa-ROM ansetzen | schnell spielbar | ROM-Code und emulierte PPU zur Laufzeit, PolyForm Noncommercial, nur MinGW; widerspricht der Idee |
| B: Decomp wie zelda3 | 65816 Routine für Routine nach C++ übersetzen, gegen den Emulator je Bild prüfen, Grafik über eine PPU-Nachbildung | treu bis aufs Bild, gut prüfbar | sehr viel Code (rund 450 KB Maschinencode), PPU-Nachbildung ist ein halber Emulator, Widescreen nur mit Kniffen |
| **C: datengetriebene Engine** | ROM einmal in eigene Daten umsetzen (Karten, Kacheln, Sprites, Texte, Bytecode der Skripte und Animationen, Ton); Skripte und Animationen in eigenen Interpretern; Grafik über eigenen Renderer nach Playbook; Spiellogik nachgebaut nach Disassembly und Doku | passt zur Idee und zu den anderen re-Projekten, mehr Welt statt Ränder fällt bei ganzen Karten natürlich ab, frei lizenzierbar | Logik muss verstanden werden, nicht nur übersetzt; Abweichungen im Verhalten möglich |

**Entscheidung: Weg C.** Begründung: Die Idee (Daten einmal extrahieren, danach kein ROM-Code) schließt A aus und macht B unnötig schwer. Ein großer Teil des Spiels ist ohnehin Bytecode (61.018 Skriptbefehle, Animationsskripte in Bank `$C8`), der als Daten übernommen und interpretiert wird. Was als 65816-Code bleibt (Bewegung, Kampf, KI, Menüs), wird nachgebaut, Routine für Routine mit Beleg, und dort, wo es zählt, gegen den Emulator geprüft. Von B übernehmen wir das Prüfprinzip: ein Orakel aus Mesen2-Läufen (Positionen, Werte, Bilder je Bild), gegen das Tests vergleichen. Das Orakel ist ein Werkzeug für die Entwicklung, die Tests mit ROM-Daten laufen lokal und werden auf GitHub übersprungen (Playbook Abschnitt 13).

Folgen:

- **Extraktion in C++ in der Engine.** Beim ersten Start (oder `-extract <rom>`) prüft die Engine den SHA1, setzt die ROM in eine eigene Datendatei um (Arbeitsname `evermore.dat` unter `%LOCALAPPDATA%\re-evermore`, mit Formatversion und ROM-Hash) und braucht die ROM danach nicht mehr. Kein Python beim Spieler. Die Python-Werkzeuge bleiben Referenz und Prüfmittel.
- **Grafik:** eigener Renderer. Weil es kein XP-Ziel gibt (Abschnitt 7), Direct3D 11 statt D3D9 plus GDI; als Rückfall WARP, der Software-Rasterer von Direct3D 11, der auf jedem Windows ab 10 da ist und auch auf dem GitHub-Runner ohne Grafikkarte zeichnet, damit Bildtests dort laufen. Die genaue Wahl begründet M0. Virtuelle Fläche 256x224, ganzzahlig skaliert nach Abschnitt 5. Die Welt wird aus der ganzen Karte gezeichnet, breitere Fenster zeigen mehr Karte, der HUD-Streifen (laut Evertopia Zeilen 192 bis 223) gehört nicht zur skalierten Fläche, sondern wird an den unteren Schirmrand verankert (Playbook Abschnitt 5, "Aufrunden schneidet ab": bei 1920x1080 schneidet Faktor 5 sonst 40 Zeilen ab). Kartenränder, Parallax-Karten und Räume mit dunklen Trennwänden brauchen Regeln (Evertopia hat dafür eine Liste je Karte gebraucht).
- **Ton:** Square-Treiber als eigener Sequenzer in C++ nachgebaut, dazu ein S-DSP (BRR, ADSR, Gauß-Interpolation, Echo), eigener Code oder LakeSnes-DSP (MIT). Ausgabe über XAudio2 oder WASAPI (ab Windows 10 vorhanden, Wahl in M8). Kein SPC700 zur Laufzeit.
- **Takt:** Spiellogik in festen Schritten mit 60 Hz wie die US-Fassung, das Tempo der Europa-Daten wird angepasst (wo die PAL-ROM für 50 Hz andere Werte hat, gelten die der US-ROM). Die Anzeige läuft frei mit der Bildwiederholrate.
- **Plattform:** nur modernes Windows (ab 10), 64 Bit, aktuelle Toolchain (Visual Studio 2022, C++20), kein v141_xp. Bewusste Abweichung vom Playbook (Abschnitte 1 und 20), Entscheidung vom 05.12.2026.
- **Fehler des Originals:** treu nachgebaut, jede Behebung (z. B. aus den assassin17-Patches) als eigene Option in der Einstellungsdatei.
- **Fremdes Material:** everscript-vscode und everscript (MIT) dürfen mit Namensnennung in `THIRD_PARTY.md` genutzt werden; r-bin wird nicht angesprochen, nur dort genannt. GPL-, PolyForm- und unlizenzierte Projekte nur lesen, nichts kopieren.

## 6. Plan mit Meilensteinen

Hintergrundmodus (Playbook Abschnitt 18) und die vollständige Funktionsliste `progress/features.txt` (Abschnitt 16) gehören von Anfang an dazu: Beides entsteht in M0, bevor das erste Bild gezeichnet wird, damit kein Test je sichtbar startet und die Fortschrittskurve nicht nur durch eine wachsende Liste steigt. Jeder Meilenstein endet mit Tests im Hintergrundmodus. Einen XP-Lauf (Abschnitt 20) gibt es nicht. Für den Start gilt außerdem Abschnitt 23 ("Neues Projekt anfangen": ROM als Spieldaten, Emulator als Orakel, SNES-Ton, Lizenzprüfung der Recomps).

Öffentlich auf GitHub geht das Repo mit dem ersten Bild aus der eigenen Extraktion (Ende M2, frühestens Ende M1b), mit normaler History (Playbook Abschnitt 15).

| Nr | Inhalt | Fertig, wenn |
|---|---|---|
| 0 | Gerüst nach Playbook ohne XP-Teile: CMake mit Visual Studio 2022 (x64, C++20), `tools/build.ps1`, `engine/`, `app/`, `tests/`, Hintergrundmodus (`EVERMORE_BACKGROUND`), Icon, CI, `progress/features.txt`, `docs/plan.md` (Plan und Technik statt `docs/xp-build.md`); ROM-Prüfung für alle sechs Fassungen (nur Europa wird angenommen) | leeres Fenster startet unsichtbar im Test, CI baut das Setup, ROM-Prüfung getestet |
| 1a | Formatlücken schließen, mit Mesen2 als Werkzeug (Abschnitt 4, Punkte 1 bis 5) und Ergebnis in `secret-of-evermore-re` | alle 127 Karten rein aus der ROM byte-genau gleich den Emulator-Dumps, Europa-Dialoge lesbar |
| 1b | Extraktion in C++: Codecs (LZSS, Opcode 7, Kachel- und Spritecodec, Dialog), Tabellen, Datendatei mit Version | Engine erzeugt die Datendatei aus der Europa-ROM; Test vergleicht gegen die Python-Ausgabe |
| 2 | Karten zeichnen: BG1/BG2 mit Prioritäten, Paletten und Paletten-Animation, Scrollen, mehr Welt im breiten Fenster, Kartenränder; Skalierung, Ränder, Fenstermodi, Alt+Enter nach Abschnitt 4 bis 7 mit Tests nach Abschnitt 22 | alle 127 Karten pixelgleich zum Emulator-Bild im 256x224-Ausschnitt, Galerie-Bilder per `-shot` |
| 3 | Figuren und Animation: Animations-VM aus Bank `$D0` als Interpreter, Metasprites, Junge, Hund, NPCs, Gegner; Verdecken hinter Kulissen | Junge und Hund laufen in allen Richtungen mit dem Takt des Originals, Bilder gleich den OAM-Aufnahmen |
| 4 | Steuerung und Welt: Eingabe (Tastatur, Gamepad nach Abschnitt 9), Kollision, Bewegung, Kamera, Trigger, Kartenwechsel, Hund folgt | durch Podunk und den ersten Dschungel laufen, Kartenwechsel wie im Original |
| 5 | Skript-VM: Event-Skripte aus der ROM interpretiert, Textfenster mit Originalschrift, Flags, Zwischensequenzen, Läden | Vorspann bis zur Übergabe an den Spieler läuft aus Skripten; Vergleich mit Emulator-Spur |
| 6 | Kampf: Waffen mit Aufladung, Schaden und Treffer, Gegner-KI, Alchemie mit Zutaten und Stufen, Bosse, Zustände, Erfahrung | Thraxx besiegbar; Formeln gegen Emulator-Werte getestet |
| 7 | Menüs und Speichern: Ringmenü, Inventar, Alchemie-Auswahl, Optionen, Laden und Speichern (SRAM-Aufbau, Import von SNES-Spielständen) | Spielstand speichern, laden, SNES-SRM importieren |
| 8 | Ton: Sequenzer des Square-Treibers, S-DSP, Musik und Effekte über DirectSound, stumm im Hintergrundmodus | Musik aller Gebiete hörbar gleich dem SPC-Abzug (Test über Abtastwerte) |
| 9 | Ganzes Spiel: alle vier Welten, Mode-7-Flug, Sonderszenen, Abspann; Launcher und Installer nach Abschnitt 11 und 12 | vom Titel bis zum Abspann durchspielbar |

Reihenfolge und Parallelität: 1a ist der Engpass und kommt zuerst. Das Gerüst (M0) kann parallel entstehen. Ab M2 können Ton (M8) und Kampf-Forschung neben der Hauptlinie laufen.

## 7. Entscheidungen (05.12.2026)

Die offenen Fragen dieser Exploration sind seit dem 05.12.2026 beantwortet (#3366):

1. **Weg C:** eigene datengetriebene Engine, ja, trotz der Recomps.
2. **Region:** Europa (englisch) zuerst, US früh dazu. Deutsch später.
3. **Takt:** Spiellogik mit 60 Hz wie die US-Fassung, Tempo der Europa-Daten angepasst, Anzeige frei.
4. **GitHub:** öffentlich ab dem ersten Bild (erste Karte aus der eigenen Extraktion), normale History.
5. **Fehler des Originals:** treu nachgebaut, Behebungen als einzelne Optionen.
6. **r-bin:** nicht ansprechen, everscript-vscode und everscript nur in `THIRD_PARTY.md` nennen.
7. **Kein XP-Ziel:** nur modernes Windows, Toolchain und Bibliotheken frei, kein v141_xp. Weicht bewusst vom Playbook ab (Abschnitte 1, 3 und 20).
8. **Remake des Kumpels:** re-evermore bleibt davon unabhängig.

ROM-Ort ist geklärt (05.12.2026): Die Arbeitskopie liegt unter `.local/roms`, der Pfad steht in `.local/machine.json`.
