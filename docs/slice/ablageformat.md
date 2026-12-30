# Ablageformat

Ein Ordner je Prüfpunkt, `<nn>-<name>`, die Nummer zählt die Prüfpunkte in Spielreihenfolge:

| Datei | Inhalt |
|---|---|
| `screen.png` | sichtbares Bild 256x224, RGB |
| `vram.bin` | VRAM, 64 KiB, Byteadressen |
| `cgram.bin` | CGRAM, 512 Byte, 256 Farben BGR555 little-endian |
| `oam.bin` | OAM, 544 Byte (512 + 32) |
| `wram.bin` | WRAM, 128 KiB (`$7E0000` bei 0, `$7F0000` bei `0x10000`) |
| `aram.bin` | Audio-RAM des SPC700, 64 KiB |
| `dsp.bin` | DSP-Register, 128 Byte |
| `iplrom.bin` | IPL-ROM des SPC700, 64 Byte (für eine `.spc`-Datei) |
| `sram.bin` | SRAM (Spielstände), 8 KiB |
| `savestate.mss` | Mesen-Spielstand zum Einstieg mitten im Slice |
| `resume.txt` | Zustand des Orakels zum Spielstand (Schritt, Frame, Registerverfolgung) |
| `state.json` | Register, Spielvariablen, Kontrollen (unten) |

Dazu im Ablageordner: `index.json` (alle Prüfpunkte mit Frame, Karte, Lied, BG-Modus), `trace.csv` (jeder Frame des Laufs), `timeline.csv` (zusammenhängende Abschnitte gleicher Karte, gleichen Lieds, BG-Modus, Hauptbild-Ebenen und Austastung, mit Dauer in Frames) `assets.csv` (Dekompressionen und ROM-DMAs mit Frame, [karten-lieder.md](karten-lieder.md)), `run.txt` (Ende des Laufs: `done`, `until <prüfpunkt>`, `timeout <schritt>` oder `error ...`) und `mesen.log`. Nach `--from` beginnen `trace.csv` und `assets.csv` beim Frame des Spielstands; `index.json` wird ergänzt, nicht ersetzt.

Prüfpunkte am besten über den Namen ansprechen: die Nummern verschieben sich, sobald ein Prüfpunkt eingefügt wird. Die Namen sind ASCII-Bezeichner für Ordner (daher `tuer`, `dreissig`). Ein Prüfpunkt verbraucht einen Frame, wenn danach `idle`, `hold` oder `press` folgt; ein neuer Prüfpunkt an solcher Stelle verschiebt alle späteren Frames um eins.

## Zeitpunkt und Framezahl

- `frame` ist Mesens `ppu.frameCount` beim Ereignis `endFrame` des gerade gezeichneten Bildes; das erste Bild nach dem Einschalten ist Frame 0. PAL, 50 Bilder pro Sekunde.
- Alles wird bei `endFrame` (Beginn der vertikalen Austastung, Zeile 225) abgelegt. Bild, VRAM, CGRAM und OAM gehören damit zum selben gezeichneten Bild, bevor der NMI-Handler des Spiels das nächste vorbereitet.
- Der Mesen-Spielstand entsteht beim NMI direkt danach (`emu.createSavestate` geht nur in einem exec-Callback). Ist der NMI gerade abgeschaltet, wartet das Orakel ohne Eingaben, bis er kommt; `state.json` nennt unter `savestate.frame` den tatsächlichen Frame. Das passiert bei jedem Liedwechsel (das Spiel schaltet den NMI zum Hochladen ab): Prüfpunkte 32 (Spielstand bei Frame 7324), 56 (15008), 58 (15269), 70 (18988). Sonst ist `savestate.frame` gleich `frame`.

## Bild

- Quelle ist `emu.getScreenBuffer` (256x239, der Bildpuffer der PPU), davon die Zeilen 7 bis 230. Die vom Auftrag vorgesehene `emu.takeScreenshot` liest dagegen den Video-Decoder, der in einem eigenen Thread läuft. Zwei gleiche Läufe hatten bei gleichen RAM-Werten 29 verschiedene Screenshots, allerdings noch mit eingeschaltetem Frame-Skipping; ob `takeScreenshot` mit dem Schalter zuverlässig wäre, ist nicht geprüft. Bei ruhenden Bildern ist `takeScreenshot` (256x224) pixelgleich zu den Pufferzeilen 7 bis 230.
- Die Zeilen 0 bis 6 und 231 bis 238 des Puffers sind schwarz; `state.json` prüft das unter `screen.border_black`.
- Farbwerte: Mesen rechnet einen 5-Bit-Kanal `c` als `(c << 3) | (c >> 2)` nach 8 Bit (in allen 73 Bildern geprüft). Der Rückweg nach BGR555 ist verlustfrei `c8 >> 3`. Die Helligkeit aus INIDISP ist im Bild schon eingerechnet, als `c5 * b / 15` abgerundet (an den Überblendungen gemessen, [geprueft-offen.md](geprueft-offen.md)).

## state.json

| Feld | Inhalt |
|---|---|
| `checkpoint`, `index`, `name`, `note` | Prüfpunkt |
| `frame`, `mesen_frame_count` | Framezahl (beide gleich, zweite direkt aus `emu.getState`) |
| `frames_since_previous_checkpoint` | Abstand zum vorigen Prüfpunkt, für den Takt |
| `vars` | Spielvariablen aus dem WRAM: `map` (`$0ADB`), `song` (`$0E4D`), `cam_x`/`cam_y` (`$0059`/`$005B`), `script` (Cursor der Event-Skript-VM, DP `$82`-`$84`), `pal` (Bytesumme des Palettenpuffers `$7E6187`), `cg` (Bytesumme des CGRAM), `oam` (Sprites mit Y unter 224 im OAM-Schatten `$7EAC42`), `pad` (Joypad, wie das Spiel es sieht, `$0EC8`), `boy_x`/`boy_y` (Position des Jungen in Kartenpixeln, `$4EA3`/`$4EA5`), `boy_hp` (`$4EB3`, Junge +`$2A`), `e2_hp`/`e3_hp` (Monster-Slots 2 und 3, die beiden Roboter des ersten Kampfs, `$3F2B`/`$3FB9`), `rng` (die vier Wörter `$0133`-`$0139` als Hex-Text), `rng_calls` (Aufrufe des Zufallsschritts `$80859B` in diesem Frame), `pass`, `money`, `ring_request`, `shop` ([dorf.md](dorf.md)) |
| `ppu_regs` | PPU-Register am Bildanfang, Felder und Reihenfolge wie `PpuRegs` in `engine/gfx/ppu.h` (seit Runde 2 mit `oamaddl`/`oamaddh` hinter `obsel`) |
| `ppu_regs_end` | dieselben Register am Bildende |
| `ppu_written` | zuletzt geschriebenes Byte je Register `$2100` bis `$2133` (52 Werte, -1 = nie geschrieben) |
| `hits` | Treffer seit dem vorigen Prüfpunkt: `{frame, who, entity, hp_before, hp_after, damage, rng, rng_calls}` (alle Treffer des Laufs zusätzlich in `hits.csv`, [kampf.md](kampf.md)) |
| `midframe_writes` | Schreibzugriffe auf Anzeigeregister während des sichtbaren Bildes, `[adresse, wert]` in Reihenfolge (ohne VRAM-, CGRAM- und OAM-Datenports) |
| `hdmaen`, `hdmaen_frame` | HDMAEN `$420C` zuletzt geschrieben und ODER aller Werte im Frame |
| `hdma`, `lines` | nur bei HDMA: Tabellen der aktiven Kanäle und je geänderter Bildzeile ein vollständiger `PpuRegs`-Satz (`{line, regs}`, wie `PpuState::LineChange`) |
| `nmitimen`, `htime`, `vtime`, `irq_count_frame` | IRQ-Einstellungen und IRQs im Frame |
| `screen` | Bildgröße, Pufferausschnitt, Randprüfung |
| `spc` | SPC700-Register und Timer aus `emu.getState` (`a`, `x`, `y`, `sp`, `ps`, `pc`, `cpuRegs`, `outputReg`, `timer0-2`, ...) |
| `ppu_state`, `dma_state`, `cpu_state` | Mesens dekodierte Sicht (`emu.getState`, Präfixe `ppu.`, `dmaController.`, `cpu.`) |
| `regs_check` | Abweichungen zwischen `ppu_regs_end` und `ppu_state` (leer = alles gleich) |
| `savestate` | Datei und Frame des Mesen-Spielstands |
| `emulator`, `region`, `mesen_switches` | Mesen 2.1.1, PAL, die Schalter oben |

Register roh: Das Orakel verfolgt jeden Schreibzugriff auf `$2100` bis `$2133` (CPU und DMA, alle Bänke `$00-$3F` und `$80-$BF`) und bildet die Zwischenspeicher der doppelt beschriebenen Register nach, wie Mesen2 sie hat (`SnesPpu::Write`): BG-Scroll mit zwei Latches (`HOFS = (d << 8) | (hv & ~7) | (h & 7)`, `VOFS = (d << 8) | hv`), Mode 7 mit eigenem Latch (`$210D`/`$210E` schreiben auch `m7hofs`/`m7vofs`), `$2132` setzt die Farbkanäle einzeln in `fixed_color`. Mode-7-Werte (`m7a` bis `m7vofs`) stehen als vorzeichenbehaftetes 16-Bit-Wort, wie geschrieben; die Hardware nutzt von `m7x`, `m7y`, `m7hofs`, `m7vofs` nur die unteren 13 Bit. `emu.getState` liefert nur dekodierte Felder; `soe.slice` vergleicht beide an jedem Prüfpunkt (Modus, Scroll, Tilemap- und Zeichenadressen, Helligkeit, Ebenen, Mode 7, Fixfarbe, Fenster, OBJ, Mosaik, Farbmathematik, SETINI). Bisher stimmen alle Prüfpunkte überein.

Zeilenweise Änderungen: HDMA ist im ganzen Slice (bis in den Dschungel) nie eingeschaltet (`hdmaen_frame` 0), und es gibt keine Schreibzugriffe mitten im Bild; `lines` ist überall leer. Für spätere Prüfpunkte liest das Orakel bei eingeschaltetem HDMA die Tabellen (Kanalregister aus `emu.getState`, Tabellenbytes über den nebenwirkungsfreien Debug-Bus) und spielt die Übertragungen auf dem Registerstand vom Bildanfang nach (ungeprüft, [geprueft-offen.md](geprueft-offen.md)).
