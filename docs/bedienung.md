# Entwicklertasten, Plätze, Exitcodes

Schalter, Beispiele und Spieltasten stehen im [README](../README.md#running), die ganze Liste gibt `evermore.exe -help` (`app/options.cpp`).

- `-room` startet direkt die Kartenansicht dieser Karte, `-start` aus einem Prüfpunkt des Orakels (läuft dort kein Ereignisskript, z. B. ab `72-erste-spielbare-karte`, steuern die Pfeiltasten den Jungen statt der Kamera; nur Entwicklung; dafür liegt das Laden der Mesen-Abzüge, `gfx/ppu_dump`, in der Engine-Bibliothek und damit in der Exe, gebraucht wird es nur mit `.local/oracle`)
- Entwicklertasten (`engine/debug/debug_keys.h`): F1 Einblendung mit Tastenhilfe, P Pause, Punkt ein Bild, Tab schneller Vorlauf, + und - Geschwindigkeit 1x bis 16x, F2/F3/F4/F6 BG1/BG2/BG3/Figuren aus, 1 bis 9 Platz, F5 sichern, F9 laden, F8 Szene neu, Strg+F11 Leistungsanzeige (klein, ausführlich, aus; `evermore.ini` `[display] performance_display`, `performance_corner`), Esc oder F10 (einstellbar: `[keys] menu` in `evermore.ini`, `-menukey`, Launcher Seite Controls) internes Menü mit den neun Plätzen mit Szene, Karte, Bild, Spielzeit, Speicherzeitpunkt und Vorschaubild (hoch/runter wählen, Enter laden, F5 oder S sichern, Entf löschen)
- Plätze auch als Datei mit Vorschaubild unter `.local/devstates` (Format in `engine/game/devstate.h`)
- Geladen wird eine Datei durch Nachspielen der Eingaben, verteilt über mehrere Bilder mit Fortschrittsanzeige, abbrechbar mit Esc
- Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt
- Protokoll in `evermore.log` neben der Exe.

## Setup

Setup still: `re-evermore-setup.exe /S /rom <datei> [/desktop] [/force]`, `/S /uninstall`; Exitcodes 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt. Protokoll `%TEMP%\re-evermore-setup.log`.
