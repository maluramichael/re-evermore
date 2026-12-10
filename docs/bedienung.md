# Kommandozeile, Entwicklertasten, Exitcodes

Beispiele und Spieltasten stehen im [README](../README.md#running), alle Schalter in `app/options.cpp`.

```
evermore.exe [-rom <datei>] [-room <id>] [-shot <datei.bmp>] [-check] [-background] [-quit <s>] [-version]
             [-start <prüfpunkt>] [-hz 50|60] [-sram <datei.srm>] [-keys <bild>:<taste>[:<bilder>],...]
re-evermore-launcher.exe [-rom <datei>] [-background] [-quit <s>] [-play]
```

- Mit `-rom` läuft der Szenenablauf (`engine/game`): Logo und Titel, mit START die Namenseingabe (mit gültigem Spielstand aus `-sram` vorher das Lademenü), danach Vorspann und Spiel
- Logik-Takt 60 Hz, `-hz 50` wie die Europa-ROM
- `-room` startet direkt die Kartenansicht dieser Karte, `-start` aus einem Prüfpunkt des Orakels (läuft dort kein Ereignisskript, z. B. ab `72-erste-spielbare-karte`, steuern die Pfeiltasten den Jungen statt der Kamera; nur Entwicklung; dafür liegt das Laden der Mesen-Abzüge, `gfx/ppu_dump`, in der Engine-Bibliothek und damit in der Exe, gebraucht wird es nur mit `.local/oracle`)
- Der Launcher startet mit "Play" den Ablauf
- Die Kartenwahl dort ist eine Entwickler-Option
- Tasten: Pfeile Steuerkreuz, W = X, A = Y, S = B, D = A, Q/E = L/R, Enter START, Rücktaste SELECT (änderbar in `evermore.ini` unter `[keys]`)
- Entwicklertasten (`engine/debug/debug_keys.h`): F1 Einblendung mit Tastenhilfe, P Pause, Punkt ein Bild, Tab schneller Vorlauf, + und - Geschwindigkeit 1x bis 16x, F2/F3/F4/F6 BG1/BG2/BG3/Figuren aus, 1 bis 9 Platz, F5 sichern, F9 laden, F8 Szene neu, Esc oder F10 (einstellbar: `[keys] menu` in `evermore.ini`, `-menukey`, Launcher Reiter Controls) internes Menü mit den neun Plätzen mit Szene, Karte, Bild, Spielzeit, Speicherzeitpunkt und Vorschaubild (hoch/runter wählen, Enter laden, F5 oder S sichern, Entf löschen)
- Plätze auch als Datei mit Vorschaubild unter `.local/devstates` (Format in `engine/game/devstate.h`)
- Geladen wird eine Datei durch Nachspielen der Eingaben, verteilt über mehrere Bilder mit Fortschrittsanzeige, abbrechbar mit Esc
- `-keys` ist der Testkanal für Tasten
- `-shot` speichert die ganze Karte (Vorgabe 16) als BMP und beendet (Galerie: `tools/shots.ps1`, Liste `docs/images/shots.txt`)
- `-check` prüft nur die ROM
- `-quit` beendet nach s Sekunden und setzt den Hintergrundmodus
- Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt
- Protokoll in `evermore.log` neben der Exe.

## Setup

Setup still: `re-evermore-setup.exe /S /rom <datei> [/desktop] [/force]`, `/S /uninstall`; Exitcodes 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt. Protokoll `%TEMP%\re-evermore-setup.log`.
