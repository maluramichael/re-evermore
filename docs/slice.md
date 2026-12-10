# Slice 1: Orakel und Prüfpunkte

Das Orakel ist der Maßstab für Slice 1 (`docs/plan.md`, Schritt S0): ein Mesen2-Lauf ab dem Einschalten mit festen, frame-genauen Eingaben, der an benannten Prüfpunkten den kompletten Zustand der Maschine ablegt. Jeder Schritt S1 bis S10 gilt als fertig, wenn Bild und Zustand am Prüfpunkt gleich dem Orakel sind.

- Lua-Skript mit den Eingaben: `secret-of-evermore-re/tools/mesen/slice_oracle.lua` (Liste `STEPS` am Ende; bis Prüfpunkt 133, auf Karte 92 vor dem Hinterhalt der Raptoren)
- Treiber: `secret-of-evermore-re/soe/slice.py`
- Ablage: `re-evermore/.local/oracle/` (nicht im Repo, enthält Spieldaten)

## Orakel starten

Im Ordner `secret-of-evermore-re`, mit `MESEN` auf die portable Mesen-Installation:

```
$env:MESEN = "<Repo-Ordner>/.local/tools/mesen/Mesen.exe"
uv run python -m soe.slice                 # ganzer Lauf ab dem Einschalten, ersetzt alle Prüfpunkt-Ordner
uv run python -m soe.slice 19              # bis einschließlich Prüfpunkt 19 (Nummer oder Name)
uv run python -m soe.slice 30 --from 19    # ab dem Spielstand von Prüfpunkt 19 weiter bis 30
uv run python -m soe.slice --shots 10      # zusätzlich alle 10 Frames ein Bild nach trace/ (Erkundung)
uv run python -m soe.slice --watch 9CCC3A  # Erkundung: jedes Lesen/Ausführen der Adresse nach watch.csv (Frame, Position, Karte)
```

Mesen läuft dabei nur über `soe.mesen.run`, das eine rechnerweite Sperre hält (nie zwei Emulatoren gleichzeitig) und Mesen ohne Fenster mit niedriger Priorität startet. Ein Lauf bis zur Namenseingabe dauert etwa eine Minute, der ganze Slice bis in den Dschungel etwa 15 Minuten (der Rechner arbeitet nebenher, Mesen läuft mit niedriger Priorität). Mesen beendet sich nach `--timeout` Sekunden selbst (Standard im Treiber 1800). Lua-Fehler landen in `error.txt` und beenden den Lauf, das Mesen-Protokoll steht in `mesen.log`.

Der Treiber setzt drei Mesen-Schalter, ohne die der Lauf nicht reproduzierbar ist (nur über die Kommandozeile, die portable `settings.json` bleibt unverändert):

- `--snes.ramPowerOnState=AllZeros`: Mesen füllt WRAM, VRAM, ARAM und SRAM beim Einschalten sonst mit Zufallswerten, und der Ablauf verschiebt sich dadurch von Lauf zu Lauf (gemessen: bei zwei Läufen mit Zufalls-RAM laufen Laden von Karte 97, Start von Lied 1 und die Titel-Einblendung ab Frame 390 um einen Frame versetzt; zwei Läufe mit Nullen sind in allen RAM-Spalten der Spur gleich).
- `--snes.port1.type=SnesController`: die portable `settings.json` hat keinen Controller an Port 1, dann wirkt `emu.setInput` nicht.
- `--snes.disableFrameSkipping=true`: bei Höchstgeschwindigkeit überspringt Mesens PPU das Zeichnen einzelner Frames nach einer Uhr (`SnesPpu`, `_frameSkipTimer`); im Bildpuffer steht dann noch ein älteres Bild. Gemessen: zwei Läufe mit gleichen Speicherabzügen hatten an 20 von 73 Prüfpunkten verschiedene Bilder; mit dem Schalter waren die Bilder der Prüfpunkte 1 bis 30 in zwei Läufen gleich (mehr wurde mit Schalter nicht doppelt gefahren).

Das SRAM wird beim ersten Befehl des Spiels (Reset-Vektor `$8020`) auf Nullen gesetzt, mit `--sram datei` stattdessen mit einem eigenen Abbild. Das ist nötig, weil Mesen das SRAM beim Beenden nach `.local/tools/mesen/Saves/` zurückschreibt und jeder Lauf sonst mit dem Stand des vorigen Laufs (auch anderer Werkzeuge) startet. Mit leerem SRAM geht START im Titel direkt zur Namenseingabe; das Titelmenü mit "Laden" braucht einen gültigen Spielstand (siehe Offen).

## Ablageformat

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

Dazu im Ablageordner: `index.json` (alle Prüfpunkte mit Frame, Karte, Lied, BG-Modus), `trace.csv` (jeder Frame des Laufs), `timeline.csv` (zusammenhängende Abschnitte gleicher Karte, gleichen Lieds, BG-Modus, Hauptbild-Ebenen und Austastung, mit Dauer in Frames) `assets.csv` (Dekompressionen und ROM-DMAs mit Frame, siehe unten), `run.txt` (Ende des Laufs: `done`, `until <prüfpunkt>`, `timeout <schritt>` oder `error ...`) und `mesen.log`. Nach `--from` beginnen `trace.csv` und `assets.csv` beim Frame des Spielstands; `index.json` wird ergänzt, nicht ersetzt.

Prüfpunkte am besten über den Namen ansprechen: die Nummern verschieben sich, sobald ein Prüfpunkt eingefügt wird. Die Namen sind ASCII-Bezeichner für Ordner (daher `tuer`, `dreissig`). Ein Prüfpunkt verbraucht einen Frame, wenn danach `idle`, `hold` oder `press` folgt; ein neuer Prüfpunkt an solcher Stelle verschiebt alle späteren Frames um eins.

### Zeitpunkt und Framezahl

- `frame` ist Mesens `ppu.frameCount` beim Ereignis `endFrame` des gerade gezeichneten Bildes; das erste Bild nach dem Einschalten ist Frame 0. PAL, 50 Bilder pro Sekunde.
- Alles wird bei `endFrame` (Beginn der vertikalen Austastung, Zeile 225) abgelegt. Bild, VRAM, CGRAM und OAM gehören damit zum selben gezeichneten Bild, bevor der NMI-Handler des Spiels das nächste vorbereitet.
- Der Mesen-Spielstand entsteht beim NMI direkt danach (`emu.createSavestate` geht nur in einem exec-Callback). Ist der NMI gerade abgeschaltet, wartet das Orakel ohne Eingaben, bis er kommt; `state.json` nennt unter `savestate.frame` den tatsächlichen Frame. Das passiert bei jedem Liedwechsel (das Spiel schaltet den NMI zum Hochladen ab): Prüfpunkte 32 (Spielstand bei Frame 7324), 56 (15008), 58 (15269), 70 (18988). Sonst ist `savestate.frame` gleich `frame`.

### Bild

- Quelle ist `emu.getScreenBuffer` (256x239, der Bildpuffer der PPU), davon die Zeilen 7 bis 230. Die vom Auftrag vorgesehene `emu.takeScreenshot` liest dagegen den Video-Decoder, der in einem eigenen Thread läuft. Zwei gleiche Läufe hatten bei gleichen RAM-Werten 29 verschiedene Screenshots, allerdings noch mit eingeschaltetem Frame-Skipping; ob `takeScreenshot` mit dem Schalter zuverlässig wäre, ist nicht geprüft. Bei ruhenden Bildern ist `takeScreenshot` (256x224) pixelgleich zu den Pufferzeilen 7 bis 230.
- Die Zeilen 0 bis 6 und 231 bis 238 des Puffers sind schwarz; `state.json` prüft das unter `screen.border_black`.
- Farbwerte: Mesen rechnet einen 5-Bit-Kanal `c` als `(c << 3) | (c >> 2)` nach 8 Bit (in allen 73 Bildern geprüft). Der Rückweg nach BGR555 ist verlustfrei `c8 >> 3`. Die Helligkeit aus INIDISP ist im Bild schon eingerechnet, als `c5 * b / 15` abgerundet (an den Überblendungen gemessen, siehe Geprüft).

### state.json

| Feld | Inhalt |
|---|---|
| `checkpoint`, `index`, `name`, `note` | Prüfpunkt |
| `frame`, `mesen_frame_count` | Framezahl (beide gleich, zweite direkt aus `emu.getState`) |
| `frames_since_previous_checkpoint` | Abstand zum vorigen Prüfpunkt, für den Takt |
| `vars` | Spielvariablen aus dem WRAM: `map` (`$0ADB`), `song` (`$0E4D`), `cam_x`/`cam_y` (`$0059`/`$005B`), `script` (Cursor der Event-Skript-VM, DP `$82`-`$84`), `pal` (Bytesumme des Palettenpuffers `$7E6187`), `cg` (Bytesumme des CGRAM), `oam` (Sprites mit Y unter 224 im OAM-Schatten `$7EAC42`), `pad` (Joypad, wie das Spiel es sieht, `$0EC8`), `boy_x`/`boy_y` (Position des Jungen in Kartenpixeln, `$4EA3`/`$4EA5`), `boy_hp` (`$4EB3`, Junge +`$2A`), `e2_hp`/`e3_hp` (Monster-Slots 2 und 3, die beiden Roboter des ersten Kampfs, `$3F2B`/`$3FB9`), `rng` (die vier Wörter `$0133`-`$0139` als Hex-Text), `rng_calls` (Aufrufe des Zufallsschritts `$80859B` in diesem Frame) |
| `ppu_regs` | PPU-Register am Bildanfang, Felder und Reihenfolge wie `PpuRegs` in `engine/gfx/ppu.h` (seit Runde 2 mit `oamaddl`/`oamaddh` hinter `obsel`) |
| `ppu_regs_end` | dieselben Register am Bildende |
| `ppu_written` | zuletzt geschriebenes Byte je Register `$2100` bis `$2133` (52 Werte, -1 = nie geschrieben) |
| `hits` | Treffer seit dem vorigen Prüfpunkt: `{frame, who, entity, hp_before, hp_after, damage, rng, rng_calls}` (alle Treffer des Laufs zusätzlich in `hits.csv`, siehe Kampf) |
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

Zeilenweise Änderungen: HDMA ist im ganzen Slice (bis in den Dschungel) nie eingeschaltet (`hdmaen_frame` 0), und es gibt keine Schreibzugriffe mitten im Bild; `lines` ist überall leer. Für spätere Prüfpunkte liest das Orakel bei eingeschaltetem HDMA die Tabellen (Kanalregister aus `emu.getState`, Tabellenbytes über den nebenwirkungsfreien Debug-Bus) und spielt die Übertragungen auf dem Registerstand vom Bildanfang nach (ungeprüft, siehe Offen).

## Prüfpunkte

Stand: Lauf vom 06.12.2026 (Runde 2), 123 Prüfpunkte vom Einschalten bis zu den ersten Schritten im Dschungel (Frame 27328, gut 9 Minuten Spielzeit). Die Namen der Szenen stammen aus dem Lauf: Texte stehen so, wie sie im Bild zu lesen sind. "Karte" ist `$0ADB`, "Lied" `$0E4D`, "BG-Modus" die unteren 3 Bit von `$2105` am Bildanfang. Frame-Angaben gelten für genau diese Eingaben.

Prüfpunkte am besten über den Namen ansprechen: die Nummern verschieben sich, sobald ein Prüfpunkt eingefügt wird (in Runde 2 haben sich nur die Nummern ab 74 und die Namen `vorspann-podunk-totale`, `vorspann-blitz`, `vorspann-30-jahre`, `vorspann-eingang-offen`, `vorspann-teleport-blitz`, `vorspann-ankunft` geändert; Frames bis Prüfpunkt 73 sind gleich geblieben). Die Namen sind ASCII-Bezeichner für Ordner und vermeiden deshalb Wörter mit Umlaut oder ß. Ab 100 sind die Nummern dreistellig; `soe.slice` sortiert numerisch.

| Prüfpunkt | Frame | seit vorigem | Karte | Lied | BG-Modus | INIDISP | Inhalt |
|---|---|---|---|---|---|---|---|
| `01-squaresoft-einblenden-1` | 68 |  | 0 | 0 | 1 | `0F` | Squaresoft-Logo, erster Frame der Paletten-Einblendung |
| `02-squaresoft-einblenden-mitte` | 104 | 36 | 0 | 0 | 1 | `0F` | Logo halb eingeblendet |
| `03-squaresoft-voll` | 144 | 40 | 0 | 0 | 1 | `0F` | Logo voll (Palettenmaximum) |
| `04-squaresoft-ausblenden-mitte` | 218 | 74 | 0 | 0 | 1 | `0F` | Logo halb ausgeblendet |
| `05-squaresoft-schwarz` | 298 | 80 | 0 | 0 | 1 | `0F` | Palette wieder schwarz |
| `06-titel-einblenden-1` | 507 | 209 | 97 | 1 | 1 | `01` | Titelszene Karte 97, Helligkeit 1 |
| `07-titel-einblenden-mitte` | 514 | 7 | 97 | 1 | 1 | `08` | Helligkeit 8 |
| `08-titel-schwenk-start` | 521 | 7 | 97 | 1 | 1 | `0F` | volle Helligkeit, Kamera fährt nach oben |
| `09-titel-schwenk-mitte` | 1281 | 760 | 97 | 1 | 1 | `0F` | Kamera auf halbem Weg (cam_y 264) |
| `10-titel-schwenk-ende` | 1545 | 264 | 97 | 1 | 1 | `0F` | Kamera oben (cam_y 0) |
| `11-titel-blitz-1` | 1635 | 90 | 97 | 1 | 1 | `0F` | Skript $93E42B: Blitz und Logo-Sprites beginnen |
| `12-titel-blitz-mitte` | 1676 | 41 | 97 | 1 | 1 | `0F` | Blitz zeichnet den Schriftzug (Anker + 40) |
| `13-titel-logo` | 1795 | 119 | 97 | 1 | 1 | `0F` | Schriftzug SECRET of EVERMORE fertig |
| `14-titel-copyright` | 1884 | 89 | 97 | 1 | 1 | `0F` | Copyright-Zeilen sichtbar |
| `15-titel-copyright-weg` | 2033 | 149 | 97 | 1 | 1 | `0F` | Copyright-Zeilen verschwinden |
| `16-titel-press-start` | 2121 | 88 | 97 | 1 | 1 | `0F` | "Press START", Skript wartet auf START |
| `17-titel-ausblenden-mitte` | 2163 | 42 | 97 | 1 | 1 | `08` | nach START, Helligkeit 8 |
| `18-name-junge-einblenden-1` | 2273 | 110 | 97 | 22 | 4 | `01` | Namenseingabe (BG-Modus 4), Helligkeit 1, Lied 22 |
| `19-name-junge` | 2287 | 14 | 97 | 22 | 4 | `0F` | Namenseingabe leer, Cursor auf Ok |
| `20-name-junge-eingegeben` | 2598 | 311 | 97 | 22 | 4 | `0F` | Name "Boy" eingegeben |
| `21-vorspann-podunk-usa` | 2934 | 336 | 49 | 29 | 1 | `0F` | Text "Podunk, U.S.A." |
| `22-vorspann-herbst-1965` | 3228 | 294 | 49 | 29 | 1 | `0F` | Text "Fall, 1965" |
| `23-vorspann-podunk-einblenden` | 3407 | 179 | 49 | 29 | 1 | `07` | Straße in Podunk (Sepia) blendet ein |
| `24-vorspann-podunk-totale` | 3432 | 25 | 49 | 29 | 1 | `0F` | Straße, volle Helligkeit |
| `25-vorspann-podunk-schwenk` | 4065 | 633 | 49 | 29 | 1 | `0F` | Kamera fährt nach rechts zum Kino |
| `26-vorspann-experiment` | 5041 | 976 | 49 | 29 | 1 | `0F` | Text "An experiment is about to conclude..." |
| `27-vorspann-villa-schwenk` | 5271 | 230 | 2 | 29 | 1 | `0F` | Villa (Karte 2), Kamera fährt nach oben |
| `28-vorspann-villa-schwenk-mitte` | 5772 | 501 | 2 | 29 | 1 | `0F` | Villa, Anker + 500 Frames |
| `29-vorspann-professor-rede` | 6670 | 898 | 2 | 29 | 1 | `0F` | "My friends, prepare to be a part of history!" |
| `30-vorspann-professor-knopf` | 6963 | 293 | 2 | 29 | 1 | `0F` | "With a twist of a knob here... and a flip of a switch there..." |
| `31-vorspann-professor-panne` | 7174 | 211 | 2 | 29 | 1 | `0F` | "Wait a minute... that's not right." |
| `32-vorspann-explosion` | 7305 | 131 | 2 | 40 | 1 | `0F` | Lied 40 beginnt |
| `33-vorspann-blitz` | 7452 | 147 | 2 | 40 | 1 | `0F` | weißer Blitz |
| `34-vorspann-30-jahre` | 7700 | 248 | 2 | 40 | 1 | `0F` | Text "Thirty years later..." |
| `35-vorspann-kino-einblenden` | 7902 | 202 | 50 | 38 | 1 | `0F` | Kino Bijou (Karte 50) blendet ein |
| `36-vorspann-kino` | 8051 | 149 | 50 | 38 | 1 | `0F` | Kino, volle Helligkeit |
| `37-vorspann-kino-klassiker` | 8247 | 196 | 50 | 38 | 1 | `0F` | "What a classic!" |
| `38-vorspann-kino-lieblingsszene` | 8469 | 222 | 50 | 38 | 1 | `0F` | "My favorite part is the battle of the slime beast in the toxic swamp." |
| `39-vorspann-kino-gartenschlauch` | 8688 | 219 | 50 | 38 | 1 | `0F` | "...a bunch of old tires and a garden hose." |
| `40-vorspann-wohin-kumpel` | 9006 | 318 | 50 | 38 | 1 | `0F` | "Where are you going, buddy? That's not the way home!" |
| `41-vorspann-hund-jagt-katze` | 9104 | 98 | 50 | 38 | 1 | `0F` | Kamera folgt dem Hund |
| `42-vorspann-warte-auf-mich` | 9222 | 118 | 50 | 38 | 1 | `0F` | "Wait for me!" vor Doughead Software |
| `43-vorspann-villa-garten` | 9399 | 177 | 3 | 38 | 1 | `0F` | Villengarten (Karte 3) |
| `44-vorspann-wo-ist-er-hin` | 9699 | 300 | 3 | 38 | 1 | `0F` | "Now, where did he go?" |
| `45-vorspann-eingang-offen` | 10165 | 466 | 3 | 38 | 1 | `0F` | "Hmmm... the door is open." |
| `46-vorspann-mal-nachsehen` | 10370 | 205 | 3 | 38 | 1 | `0F` | "I'd better take a look inside." |
| `47-vorspann-da-bist-du` | 10748 | 378 | 3 | 38 | 1 | `0F` | "There you are! You know, I think that cat is long gone!" |
| `48-vorspann-wohin-gehst-du` | 10919 | 171 | 3 | 38 | 1 | `0F` | "Hey! Where are you going?" |
| `49-vorspann-mumie` | 11742 | 823 | 3 | 38 | 1 | `0F` | "Hey! Look! A mummy... a chainsaw... and a balloon animal!" |
| `50-vorspann-wandpaneel` | 12027 | 285 | 3 | 38 | 1 | `0F` | "Hmmm... this wall panel is kind of loose..." |
| `51-vorspann-geheimeingang` | 12289 | 262 | 3 | 38 | 1 | `0F` | "Wow! I think we've found some sort of secret entrance!" |
| `52-vorspann-labor` | 12794 | 505 | 70 | 23 | 1 | `0F` | Labor (Karte 70), Lied 23 |
| `53-vorspann-plasma-antrieb` | 13302 | 508 | 70 | 23 | 1 | `0F` | "This looks like the P25 Plasma Drive in 'When Consonants Collide.'" |
| `54-vorspann-ob-er-geht` | 13493 | 191 | 70 | 23 | 1 | `0F` | "I wonder if it works!" |
| `55-vorspann-raus-hier` | 14243 | 750 | 70 | 23 | 1 | `0F` | "We should get out of here before something goes terribly wrong!" |
| `56-vorspann-teleport` | 14989 | 746 | 70 | 40 | 1 | `0F` | Lied 40, die Maschine springt an |
| `57-vorspann-teleport-blitz` | 15130 | 141 | 70 | 40 | 1 | `0F` | weißer Blitz |
| `58-vorspann-ankunft` | 15265 | 135 | 70 | 29 | 1 | `0F` | Lied 29, Bild noch weiß |
| `59-vorspann-was-haben-wir-hier` | 15738 | 473 | 70 | 29 | 1 | `0F` | Omnitopia: "What have we here?" |
| `60-vorspann-eindringling` | 15965 | 227 | 70 | 29 | 1 | `0F` | "What have we here? An intruder, I fear!" |
| `61-vorspann-wer-bist-du` | 16533 | 568 | 70 | 29 | 1 | `0F` | "Who... who are you?" |
| `62-vorspann-nicht-wichtig` | 16894 | 361 | 70 | 29 | 1 | `0F` | "That's not important! We've got to get you out of here." |
| `63-vorspann-roboter-einmischen` | 17221 | 327 | 70 | 29 | 1 | `0F` | "We can't have you meddling with the Professor's experiments." |
| `64-vorspann-komm-mit` | 17314 | 93 | 70 | 29 | 1 | `0F` | "Come along." |
| `65-vorspann-carltron` | 17793 | 479 | 70 | 29 | 1 | `0F` | "Who's that, Carltron? Do we have a visitor?" |
| `66-vorspann-niemand` | 17998 | 205 | 70 | 29 | 1 | `0F` | "It's no one... no one at all." |
| `67-vorspann-weiterarbeiten` | 18167 | 169 | 70 | 29 | 1 | `0F` | "Continue with your work, Professor." |
| `68-vorspann-nach-ihnen` | 18523 | 356 | 70 | 29 | 1 | `0F` | "After you." |
| `69-vorspann-korridor` | 18881 | 358 | 70 | 29 | 1 | `0F` | Kamera fährt den Gang hoch, HUD mit 30/30 sichtbar |
| `70-vorspann-allein` | 18964 | 83 | 70 | 23 | 1 | `0F` | Lied 23, der Junge allein |
| `71-vorspann-und-jetzt` | 19171 | 207 | 70 | 23 | 1 | `0F` | "Now what?" |
| `72-erste-spielbare-karte` | 19182 | 11 | 70 | 23 | 1 | `0F` | Skript zu Ende, Spieler hat die Kontrolle (Textbox noch sichtbar) |
| `73-erste-spielbare-karte-ruhe` | 19233 | 51 | 70 | 23 | 1 | `0F` | 50 Frames ohne Eingabe, Textbox weg |
| `74-bazooka-kugel` | 19273 | 40 | 70 | 23 | 1 | `0F` | Junge neben dem Behälter rechts der Plattform |
| `75-bazooka-erhalten` | 19471 | 198 | 70 | 61 | 1 | `0F` | "Received Bazooka", Lied 61 |
| `76-kampf-musik` | 19739 | 268 | 70 | 45 | 1 | `0F` | Lied 45, die Bodenklappen gehen auf |
| `77-kampf-roboter-erscheinen` | 19909 | 170 | 70 | 45 | 1 | `0F` | zwei Guardbots aus den Klappen, "This does not look good!" |
| `78-kampf-beginn` | 20155 | 246 | 70 | 45 | 1 | `0F` | Skript zu Ende, Kampf beginnt (Roboter in den Monster-Slots 2 und 3) |
| `79-ring-player-status` | 20203 | 48 | 70 | 45 | 1 | `0F` | Ringmenü (Y), Statusring, Eintrag Player Status |
| `80-ring-seite-player-status` | 20267 | 64 | 70 | 45 | 4 | `0F` | Seite "Boy's Stats" (BG-Modus 4) |
| `81-ring-weapon-skill` | 20396 | 129 | 70 | 45 | 1 | `0F` | Eintrag Weapon Skill |
| `82-ring-seite-weapon-skill-swords` | 20452 | 56 | 70 | 45 | 4 | `0F` | Seite Weapon Skill: Swords |
| `83-ring-seite-weapon-skill-axes` | 20493 | 41 | 70 | 45 | 4 | `0F` | Seite Weapon Skill: Axes (R) |
| `84-ring-seite-weapon-skill-spears` | 20534 | 41 | 70 | 45 | 4 | `0F` | Seite Weapon Skill: Spears (R) |
| `85-ring-targeting` | 20662 | 128 | 70 | 45 | 1 | `0F` | Eintrag Targeting |
| `86-ring-seite-targeting` | 20684 | 22 | 70 | 45 | 1 | `0F` | Zielwahl auf einem Guardbot |
| `87-ring-window-edit` | 20792 | 108 | 70 | 45 | 1 | `0F` | Eintrag Window Edit |
| `88-ring-seite-window-edit` | 20852 | 60 | 70 | 45 | 4 | `0F` | Seite "Window Prefs" |
| `89-ring-control-prefs` | 20981 | 129 | 70 | 45 | 1 | `0F` | Eintrag Control Prefs |
| `90-ring-seite-control-prefs` | 21042 | 61 | 70 | 45 | 4 | `0F` | Seite "Control Prefs", Configuration 1 |
| `91-ring-waffe-bazooka` | 21183 | 141 | 70 | 45 | 1 | `0F` | Waffenring (unten), Bazooka |
| `92-ring-seite-bazooka-munition` | 21209 | 26 | 70 | 45 | 1 | `0F` | Munition "Thunder Ball x100", 200 auf 200 |
| `93-kampf-roboter-1-besiegt` | 21581 | 372 | 70 | 45 | 1 | `0F` | Treffer auf Roboter 1 (Slot 2), HP 0, siehe hits |
| `94-kampf-roboter-2-besiegt` | 22228 | 647 | 70 | 45 | 1 | `0F` | Roboter 2 (Slot 3) besiegt |
| `95-kampf-sieg` | 22390 | 162 | 70 | 26 | 1 | `0F` | Lied 26, der Junge hält die Bazooka hoch |
| `96-roboter-welle-2` | 22608 | 218 | 70 | 46 | 1 | `0F` | Lied 46, weitere Guardbots |
| `97-fluchtkapsel-weg-raus` | 22875 | 267 | 70 | 46 | 1 | `0F` | "This looks like a way out." |
| `98-fluchtkapsel-buddy` | 23120 | 245 | 70 | 46 | 1 | `0F` | "Is that you, Buddy?" |
| `99-fluchtkapsel-dunkel` | 23326 | 206 | 70 | 46 | 1 | `0F` | "I can't see very well. It's dark in here!" |
| `100-fluchtkapsel-kapsel` | 23577 | 251 | 70 | 46 | 1 | `0F` | "Hey! I think this is some sort of futuristic escape pod!" |
| `101-fluchtkapsel-steuerpad` | 23837 | 260 | 70 | 46 | 1 | `0F` | "Oops! There goes the Control Pad!" |
| `102-flug-einblenden` | 24337 | 500 | 70 | 39 | 7 | `01` | Flug der Kapsel über die Landschaft, BG-Modus 7, Lied 39, Helligkeit 1 |
| `103-flug` | 24417 | 80 | 70 | 39 | 7 | `0E` | Flug, Helligkeit steht (14) |
| `104-flug-mitte` | 24618 | 201 | 70 | 39 | 7 | `0E` | Flug, Anker + 200 Frames |
| `105-absturz` | 24846 | 228 | 70 | 40 | 1 | `8F` | Lied 40, Bild ausgetastet |
| `106-dschungel-einblenden` | 25081 | 235 | 56 | 9 | 1 | `01` | Karte 56, Lied 9, Helligkeit 1 |
| `107-dschungel` | 25097 | 16 | 56 | 9 | 1 | `0F` | Dschungel, volle Helligkeit |
| `108-dschungel-landung-text` | 25453 | 356 | 56 | 9 | 1 | `0F` | "Whoa! That was some landing! I think the pod and bazooka are shot!" |
| `109-dschungel-wo-bin-ich` | 25601 | 148 | 56 | 9 | 1 | `0F` | "Wh... Where am I, anyway? And, where's my dog?" |
| `110-dschungel-hier-buddy` | 25749 | 148 | 56 | 9 | 1 | `0F` | "Here, buddy!" |
| `111-dschungel-hier-pupster` | 25897 | 148 | 56 | 9 | 1 | `0F` | "Here, pupster! Where are you, boy?" |
| `112-dschungel-bist-du-das` | 26045 | 148 | 56 | 9 | 1 | `0F` | "Wow! Is that really you?" (der Hund als Wolf) |
| `113-dschungel-anders` | 26193 | 148 | 56 | 9 | 1 | `0F` | "You've changed!" |
| `114-dschungel-hmmm` | 26341 | 148 | 56 | 9 | 1 | `0F` | "Hmmm..." |
| `115-dschungel-stock` | 26489 | 148 | 56 | 9 | 1 | `0F` | "If you're really my dog, you'll fetch this stick." |
| `116-dschungel-hol-es` | 26637 | 148 | 56 | 9 | 1 | `0F` | "OK! Go get it!" |
| `117-dschungel-hund-rennt-los` | 26785 | 148 | 56 | 9 | 1 | `0F` | ohne Textbox: der Hund rennt los |
| `118-dschungel-hund-bringt-knochen` | 26933 | 148 | 56 | 9 | 1 | `0F` | ohne Textbox: der Hund kommt mit einem Knochen zurück |
| `119-dschungel-knochen` | 27081 | 148 | 56 | 9 | 1 | `0F` | "Well, this isn't the stick. But it'll do!" |
| `120-dschungel-schauen-wir-uns-um` | 27229 | 148 | 56 | 9 | 1 | `0F` | "C'mon buddy, let's look around." |
| `121-dschungel-kontrolle` | 27236 | 7 | 56 | 9 | 1 | `0F` | Skript zu Ende, Spieler hat die Kontrolle |
| `122-dschungel-schritte-1` | 27254 | 18 | 56 | 9 | 1 | `0F` | Junge bei (552, 1080) |
| `123-dschungel-schritte-2` | 27328 | 74 | 56 | 9 | 1 | `0F` | Junge bei (552, 968), Kamera nach oben gescrollt |
| `124-dschungel-wittern` | 27429 | 101 | 56 | 9 | 1 | `0F` | L gehalten: der Hund wittert |
| `125-dschungel-wittern-r` | 27490 | 61 | 56 | 9 | 1 | `0F` | R gehalten |
| `126-dschungel-weg-west` | 27895 | 405 | 56 | 9 | 1 | `0F` | Weg zum Ausgang, Junge bei (520, 728), ein Flieger greift den Hund an |
| `127-dschungel-weg-mitte` | 28200 | 305 | 56 | 9 | 1 | `0F` | Junge bei (696, 432) |
| `128-dschungel-ausgang` | 28632 | 432 | 56 | 9 | 1 | `0F` | unterhalb des Ausgangs |
| `129-raptor-einblenden` | 28728 | 96 | 92 | 9 | 1 | `01` | Karte 92, Helligkeit 1 |
| `130-raptor-karte` | 28742 | 14 | 92 | 9 | 1 | `0F` | volle Helligkeit |
| `131-raptor-szene` | 28803 | 61 | 92 | 9 | 1 | `0F` | Junge und Hund sind hereingelaufen |
| `132-raptor-kontrolle` | 28952 | 149 | 92 | 9 | 1 | `0F` | Skriptliste leer, der Spieler steuert |
| `133-raptor-schritte` | 28979 | 27 | 92 | 9 | 1 | `0F` | Junge bei (232, 321), vor dem Hinterhalt (Auslöser y 240 bis 255) |

Die Prüfpunkte 124 bis 133 stammen aus einem Lauf ab dem Spielstand von Prüfpunkt 123 (`soe.slice --from dschungel-schritte-2`). Weil jeder `--from`-Lauf `trace.csv` neu schreibt, liegt er in einem eigenen Ordner und seine Ablage unter `.local/oracle/s11/` (Prüfpunkte, `trace.csv`, `hits.csv`); der Ablauftest hängt sie an. Ein ganzer Lauf ab dem Einschalten legt alle 133 direkt in `.local/oracle/`.

```
uv run python -m soe.slice --from dschungel-schritte-2 --out <re-evermore>/.local/oracle-s11   # vorher 123-dschungel-schritte-2 dorthin kopieren
```

Prüfpunkte innerhalb einer Textbox liegen eine gemessene Zahl von Frames nach dem Beginn des Skript-Abschnitts, wenn der Text vollständig dasteht. Im Dschungel warten die Textboxen auf einen Knopf; dort drückt das Orakel alle 148 Frames B und legt den Prüfpunkt kurz vor jedem Druck ab. Die übrigen Prüfpunkte hängen an Zuständen: Palettensumme (Squaresoft), Karte, Lied, Helligkeit, Kameraposition, Position des Jungen, Cursor der Event-Skript-VM (DP `$82`-`$84`), Cursor der Namenseingabe, Text des Menütitels (`$7E05B1`), HP der Gegner.

## Eingaben

Alle Eingaben stehen in `STEPS` (`trace.csv`, Spalte `held`, zeigt sie je Frame). Bis zur ersten spielbaren Karte:

- Frame 2153-2154: START im Titel, 30 Frames nachdem "Press START" steht (Skript `$93E753`). Ohne Eingabe blendet der Titel ab Frame 2615 aus und die Demo (Karte 49, Lied 37) beginnt.
- Frame 2289-2590: Name "Boy" in der Namenseingabe. Das Raster hat 18 Spalten, der Cursor steht in `$7E03DB` (Zeile * 18 + Spalte, Start auf "Ok" = 71), der Name als ASCII ab `$7E2210`. Das Orakel tippt das Steuerkreuz 2 Frames an, bis der Cursor auf dem Buchstaben steht, dann B, bis der Buchstabe im Puffer steht. Ein leerer Name wird mit START nicht angenommen.
- Frame 2600-2601: START beendet die Namenseingabe.

Danach läuft der Vorspann ohne Eingabe, auch alle Textboxen. Ab der ersten spielbaren Karte (Runde 2):

- Frame 19235-19273: zum Behälter rechts der Plattform laufen (oben, dann rechts, `walkTo`), Frame 19275-19276 B: "Received Bazooka". Danach läuft ein Skript (Probeschuss "Cool!", Kampfmusik, Bodenklappen, zwei Guardbots, "This does not look good!") bis Frame 20154 ohne Eingabe.
- Frame 20157-21218: Ringmenü. Y öffnet den Ring, links/rechts drehen, unten wechselt zum Waffenring, B öffnet die Seite des Eintrags, R blättert in Weapon Skill, Y schließt. Das Orakel erkennt Ring und Seite am Menütitel `$7E05B1` (ASCII, zum Beispiel "Player Status", "Swords", "Guardbot", "Bazooka") und an DP `$09` (1, solange der Ring selbst offen ist); Seiten sind BG-Modus 4.
- Frame 21219-22228: Kampf. Das Orakel stellt sich in eine Linie mit dem Roboter (Abstand auf einer Achse höchstens 10 Pixel), schaut ihn an und schießt mit B höchstens alle 40 Frames.
- Ab Frame 22229 läuft wieder alles von selbst: Sieg, zweite Welle, Fluchtkapsel, Flug, Absturz, Dschungel bis zur ersten Textbox.
- Frame 25455-27232: B alle 148 Frames für die 13 Textboxen im Dschungel.
- Frame 27238-27328: die ersten zwei Wegpunkte der Route Richtung Ausgang (links, dann oben).
- Frame 27329-27490: L 100 Bilder halten, dann R 60 (der Hund wittert, kein anderer Effekt).
- Ab Frame 27510: zwölf Wegpunkte zum Ausgang im Nordosten (`walkTo`, die Punkte stehen in `STEPS`), dann nach oben, bis Karte 92 lädt. Die Punkte stammen aus einer Suche mit dem Bewegungscode der Engine, die die Pflanzen meidet. Unterwegs verliert der Junge einmal 6 HP; der Lauf kämpft nicht.
- Auf Karte 92 ohne Eingaben, bis die Skriptliste 30 Bilder leer ist, dann nach oben bis y 320.

## Kampf

Der erste Kampf (Karte 70, Lied 45) beginnt bei Frame 20155, wenn das Skript endet (DP `$82` = `$1E`). Die beiden Guardbots liegen in den Monster-Slots 2 und 3 der Tabelle ab `$7E3DE5` (Einträge `$8E` = 142 Byte, Position X/Y bei +`$1A`/+`$1C`, HP bei +`$2A`, wie beim Jungen ab `$7E4E89`). Beide haben 30 HP, der Junge 30.

Treffer erkennt das Orakel daran, dass ein HP-Wert (Junge, Hund `$7E4F37`, Monster-Slots 0-29) gegenüber dem Vorframe sinkt. Jeder Treffer steht mit den vier Wörtern des Zufallsgenerators (`$0133`-`$0139`, Schrittroutine `$80859B`: Rotieren und Addieren, Bezeichnung in `labels.md` noch mit Fragezeichen) und der Zahl der Zufallsschritte im selben Frame in `hits.csv` und unter `hits` im nächsten Prüfpunkt. Im Lauf:

| Frame | Wer | HP vorher | HP nachher | Schaden | rng | Schritte |
|---|---|---|---|---|---|---|
| 21421 | Junge | 30 | 29 | 1 | `CBA1D764B0EFCE81` | 3 |
| 21581 | Roboter 1 (Slot 2) | 30 | 0 | 30 | `4194F52F603F68EE` | 5 |
| 21948 | Roboter 2 (Slot 3) | 30 | 26 | 4 | `BD70A1137A83E242` | 4 |
| 21988 | Roboter 2 | 26 | 23 | 3 | `7DF172877AF2AAC8` | 4 |
| 22028 | Roboter 2 | 23 | 18 | 5 | `B1010B3327FBE39D` | 4 |
| 22068 | Roboter 2 | 18 | 14 | 4 | `287AA2221ECD8A49` | 5 |
| 22148 | Roboter 2 | 14 | 6 | 8 | `E21CD724AB1FDF35` | 4 |
| 22188 | Roboter 2 | 6 | 2 | 4 | `4B8225CCD7F80E77` | 5 |
| 22228 | Roboter 2 | 2 | 0 | 2 | `4939CF9B2C638DBF` | 4 |

Der erste Schuss traf mit voller Ladeleiste; das Spiel zeigt dabei eine dreistellige Schadenszahl (in einem Erkundungslauf "156"), das HP-Feld fällt aber nur bis 0. Die übrigen Schüsse kamen alle 40 Frames bei halb voller Ladeleiste. `hits.csv` enthält außerdem Einträge mit `hp_before` 1 außerhalb des Kampfs (Frames 1751, 8790, 9375, 23686): Objekte der Zwischenszenen, die entfernt werden, keine Treffer. Während der Zwangsaustastung zählt das Orakel nicht (Kartenwechsel setzen die Slots zurück). Ob die vier Wörter wirklich der einzige Zufall im Schaden sind, ist nicht geprüft; geprüft ist nur, dass sie und die Zahl der Schritte bei gleichen Eingaben gleich bleiben.

## Tod

Der Orakellauf stirbt nie. Die Mitschnitte macht `tools/oracle/death_probe.py` (re-evermore) ab einem Prüfpunkt: das Lua-Skript setzt KP im WRAM auf 1, ein Roboter trifft (Karte 70) oder das Skript setzt den Treffer selbst (Dschungel). Ablage `.local/death/<Fall>`, Kommandos im Kopf von `tests/test_death.cpp`.

**Wenn eine Figur auf 0 KP fällt** (Opcode `$4F` der Reaktionsfolge, `$9084AC`):

- Hat die Figur ein Todesskript (`+$68` Bit `$0200`, Adresse `+$66`), läuft nur das Skript, und das Bit ist weg. Auf Karte 70 heilt es den Jungen um 30 (`$1B6C`, Opcode `$95`, `$8FC03A`): der erste Tod im ersten Kampf ist keiner. Im Dschungel (Karte 56, `$17AC`) setzt es Flag `$496`.
- Die Folge ruft `$4F` ein zweites Mal. Ohne Skript (`$9084E4`) folgt der Tod: Wiederbelebung, wenn `+$AC` gesetzt ist (`$919759`), sonst Palette zurück und Zustände weg (`$91BA16`). Der Junge schreibt `$143E` (`$908559`).
- Der Hund bleibt liegen (`$8FD236`: Verhalten `$0A`, Aktion `$1449`) und läuft dem Jungen nach, wenn der weit weg ist, mit den Abständen 13/10/8/4 (enge Räume 4/3/3/1). Er bleibt tot.

**Game Over** (`$8EE124`, beginnt mit dem nächsten Durchlauf, `$8EE41F`):

1. HUD, Meldungen und Beben weg, ein Hund ohne eigenen Namen heißt "his dog", die Musik blendet aus.
2. 32 Schritte lang Farben 16 bis 223 nach Schwarz, gerechnet aus einer Kopie des Palettenpuffers (`$7FB400`) zurück in den Puffer. Läufer und Figuren stehen.
3. Nur BG3 und Sprites, Lied `$17`, Junge und Hund liegen, Text `$C50723` "Sadly, ... never came back...".
4. 32 Schritte lang Junge, Hund und HUD-Farben nach Schwarz, dann Warten auf einen Knopf, dann dunkel (`$8EE53B`).
5. Mit Flag `$496`: Flags `$493` bis `$495`, Namenseingabe mit dem alten Namen (`$808C02`), neues Spiel mit Flag `$499`, das gleich wieder im Dschungel beginnt. Sonst Neustart (`$8084C9`): Logo, mit Knopf überspringbar, Titel.

Stirbt erst der Hund und dann der Junge, ist es dasselbe Game Over.

**Ohne sichtbares Bild** (Helligkeit 0 oder abgeschaltet, `$8EE12A`) gibt es kein Game Over: das Original springt gleich in den Neustart (`$8EE120`: `JML $8084C9`), auch mit Flag `$496`. Die Engine geht dann zum Titel. Aus dem Code, in keinem Mitschnitt.

**Wann das Game Over beginnt:** Als Code liest `$143E` nur `$8EE41F` am Anfang eines Durchlaufs (Bytesuche der ROM nach absoluten, indizierten und langen Zugriffen; Zugriffe über Zeiger findet sie nicht). Durchläufe gibt es auch aus Pausen und Knopfwarten der Texte (`$8CA5E2`, `$8CA62C`), ein Siegesskript hält es also nicht auf. Ein im selben Durchlauf angefordertes Ringmenü geht vorher auf (`$8EE4D9` vor `$8EE514`). Beim Beginn macht die Engine es ebenso.

**Offen, Ende mit Neuversuch:** Das Original springt dort nicht, sondern kehrt zurück (`$8EE3EC`: `RTL`). Der Durchlauf läuft zu Ende, ein unterbrochener Text oder ein Skript auch (bei schwarzem Bild, ein wartender Text vermutlich auf einen weiteren Knopf), erst dann verlässt es die Karte (`$8EE518`). Die Engine geht gleich zur Namenseingabe. In keinem Mitschnitt. Der Weg zum Titel hat den Unterschied nicht, `JML $8084C9` verwirft den Stapel.

**Was die Mitschnitte vergleichen:** Junge und Hund je Durchlauf (Lage, Pose, KP, Flags), die Stufen der Blenden, die Musikkommandos, die Dauer des Texts, je zwei Bilder des Game Over und das neue Spiel nach dem Neuversuch (Palettenpuffer, Karte und HUD ohne Sprites). Das Logo nach dem Neustart, die Namenseingabe beim Neuversuch und Tasten während des Game Over sind nur aus dem Code.

## Ringmenü

Bisher gibt es zwei Ringe: den Statusring (Player Status, Weapon Skill, Targeting, Window Edit, Control Prefs) und den Waffenring mit der Bazooka. Jede Seite hat einen Prüfpunkt (`ring-*` für den Ring mit dem gewählten Eintrag, `ring-seite-*` für die Seite). Seiten sind BG-Modus 4 und werden in der Austastung aufgebaut; das Orakel wartet, bis Modus 4 und volle Helligkeit 20 Frames lang stehen. Weapon Skill hat drei Seiten (Swords, Axes, Spears, mit R), Player Status zeigt "R OTHER PLAYER", der Hund fehlt aber noch. Targeting ist keine eigene Seite, sondern ein Zielcursor auf dem Feld (Titel "Guardbot"). Die Roboter stehen, solange der Ring offen ist, und bewegen sich zwischen den Seiten weiter; HDMA, IRQs oder Registerwechsel mitten im Bild gibt es auch im Menü nicht.

## Takt

Aus `timeline.csv` (zusammenhängende Abschnitte) und `trace.csv`, Frames bei 50 Hz:

| Abschnitt | Frames | Dauer |
|---|---|---|
| Schwarz nach dem Einschalten (Austastung bis Frame 29) | 0-29 | 30 |
| Squaresoft-Logo: Einblenden in 4-Frame-Schritten 68-144, Ausblenden in 8-Frame-Schritten 146-298 | 30-309 | 280 |
| Austastung, Laden von Karte 97 (geladen ab 387), Lied 1 ab 422 | 310-506 | 197 |
| Titel: Einblenden 507-521 (Helligkeit +1 je Frame), Kameraschwenk bis 1545, Blitz ab 1635, Schriftzug 1795, Copyright 1884-2033, "Press START" ab 2121 | 507-2153 | 1647 |
| Titel ausblenden (Helligkeit -1 je Frame 2157-2170), Austastung 2171-2272, Lied 22 ab 2187 | 2154-2272 | 119 |
| Namenseingabe: Einblenden 2273-2287, Eingabe bis 2601, Ausblenden | 2273-2618 | 346 |
| Vorspann Podunk 1965 (Karte 49, Lied 29 ab 2647) | 2619-5117 | 2499 |
| Villa 1965 (Karte 2), Explosion mit Lied 40 ab 7305, "Thirty years later..." | 5118-7766 | 2649 |
| Kino und Straße 1995 (Karte 50, Lied 38 ab 7787) | 7767-9263 | 1497 |
| Villa 1995 (Karte 3) | 9264-12551 | 3288 |
| Labor (Karte 70, Lied 23 ab 12581), Teleport mit Lied 40 ab 14989 | 12552-15224 | 2673 |
| Omnitopia (Karte 70, Lied 29 ab 15225), allein mit Lied 23 ab 18964 | 15225-19181 | 3957 |
| erste spielbare Karte bis zum Behälter, Bazooka mit Lied 61 ab 19291 | 19182-19738 | 557 |
| Kampfmusik (Lied 45) ab 19739, Roboter, Kampf mit Ringmenü-Rundgang | 19739-22289 | 2551 |
| Sieg (Lied 26) | 22290-22607 | 318 |
| zweite Welle (Lied 46), Fluchtkapsel mit Textboxen | 22608-24180 | 1573 |
| Flug: Austastung und Aufbau 24181-24336 (Lied 39), sichtbar 24337-24832, Ausblenden bis 24845 | 24181-24845 | 665 |
| Absturz: Lied 40, Austastung, Karte 56 geladen ab 24941, Lied 9 ab 25002 | 24846-25080 | 235 |
| Dschungel (Karte 56): Einblenden ab 25081, Textboxen, Kontrolle ab 27236 | 25081-27328 | 2248 |

Den Flug selbst (jeder Durchlauf, DMA, Tonports, VRAM und WRAM in den Bildern 24181 bis 25090) hat ein eigener Mitschnitt ab Prüfpunkt 101 aufgezeichnet: `.local/field/flight/` (`run_trace.py`, `flight_trace.lua`). Die Flugschleife `$80C284` läuft ab Bild 24328 einmal je Bild, ohne HDMA: eine flache Mode-7-Ebene je Bild.

Die Helligkeitsrampen laufen über INIDISP (`ppu_regs.inidisp`), das Squaresoft-Logo dagegen über die Palette bei voller Helligkeit. Der Flug erreicht nur Helligkeit 14.

### Durchläufe der ersten Karte (Uhr von 72 bis 101)

Ab Prüfpunkt 72 verliert das Original Takte (Zähler `$0B19` gegen Bild): 76 Durchläufe nach dem Knopf am Behälter (Bild 19368, Skript mit Lied-Laden bei ausgeschaltetem NMI), dazu 1 bei 19386 und 19507, 2 bei 19652, 90 bei 19830 (Kampfmusik und Klappen), 2 bei 20141; danach große Lücken in den Seiten des Ringmenüs (eigene Schleife ohne Zähler: 144, 239, 117, 161, 162, 134 zwischen 20302 und 21239), 71 bei 22362 (Siegmusik) und 85 bei 22694. Die Uhr der Tests (`tests/test_e2e.cpp`, `PassClock`) liest den Mitschnitt der Durchläufe aus `.local/field/trace-map70/passes.txt`, erzeugt im Ordner `secret-of-evermore-re` mit:

```
$env:MESEN = "<Repo-Ordner>/.local/tools/mesen/Mesen.exe"
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-map70 <re-evermore>/.local/oracle 101 72-erste-spielbare-karte
```

(Das Orakel läuft ab dem Spielstand von Prüfpunkt 72 mit denselben Eingaben bis Prüfpunkt 101, den letzten auf Karte 70, eine Mesen-Instanz, gut eine Minute.) Derselbe Aufruf mit `trace-slice` als Ordner und `123` statt `101` zeichnet die Durchläufe bis in den Dschungel auf (gut zwei Minuten); die Tests nehmen `field/trace-slice`, wenn es sie gibt. Die Engine ruckelt nie: verglichen wird Durchlauf für Durchlauf über den Zähler `$0B19` beider Seiten (ein Skriptbefehl, der ein Bild wartet, bringt ein Bild ohne Durchlauf), Tasten und Prüfpunkte aus dem Bild F des Orakels gehören zu dem Durchlauf, der bis F begonnen hat (`tests/test_e2e.cpp`, `E2eRun::run_to_field`). Den Zufall vor den Figuren jedes Durchlaufs setzt der Vergleich aus `trace.csv` (`GameSetup::map_seam`). Ohne den Mitschnitt sind die Prüfpunkte ab 75 nur Bericht.

Bis auf Karte 92 (Prüfpunkt 133) heißt der Ordner `field/trace-s11`: derselbe Aufruf mit `raptor-schritte` statt `101`.

Im Dschungel (106 bis 133) braucht der Vergleich dazu aus `.local/fight/jungle-s11` den Zufall vor den Figuren (`rng.txt`), die Runden der Leerlaufschleife (`search.txt`, ohne sie sind 106 bis 133 nur Bericht und der Fall zählt als übersprungen) und die WRAM-Abzüge je Bild (`frames.bin`: einmal der Zeitgeber `$0E9A`, Halter des Jungen, geworfener Stock), im Ordner `secret-of-evermore-re` erzeugt mit:

```
uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/jungle-s11 <re-evermore>/.local/oracle 105-absturz raptor-schritte CMB_FROM=24939 CMB_TO=28982 CMB_DUMP=0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,4E89-50A6,6387-66FF,1460-146F
uv run python <re-evermore>/tools/oracle/search_count.py <re-evermore>/.local/fight/jungle-s11 <re-evermore>/.local/oracle 105-absturz raptor-schritte
```

Die Leerlaufschleife `$8F97C8` kommt im Dschungel bis zu 540 Runden je Bild weit. Mit weniger Runden steht in den Steuerblöcken etwas anderes, und DP `$4E` zeigt auf einen anderen Block: Gegner ohne eigenen Block fliegen dann anders heim (`$8FDAAD`). Gezählt wird je Aufruf der Schleife (`tools/oracle/idle_loop.lua`), nicht je Bild: ihre letzte Runde kann nach dem Bildende beginnen.

## Der Hinterhalt

Die Orakel-Schritte 134 bis 137 gehen ab Prüfpunkt 133 in den Hinterhalt auf Karte 92: hinein, die Texte mit B weiter, dann ohne Eingaben, bis die Raptoren gewonnen haben (Bild 42134, Karte 81). Die Raptoren hocken dabei minutenlang in den Büschen und springen nur ab und zu heraus; der Junge wird in 13000 Bildern dreimal getroffen. Das ist so im Original. `e2e_ambush_matches_oracle` vergleicht die Prüfpunkte und alle 13082 Durchläufe. Die Mitschnitte entstehen im Ordner `secret-of-evermore-re`:

```
uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/ambush <re-evermore>/.local/oracle-s11 133-raptor-schritte hinterhalt-ende CMB_FROM=28979 CMB_TO=42140 CMB_DUMP=0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,4E89-50A6,6387-66FF,1460-146F
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-ambush <re-evermore>/.local/oracle-s11 hinterhalt-ende 133-raptor-schritte
uv run python <re-evermore>/tools/oracle/search_count.py <re-evermore>/.local/fight/ambush <re-evermore>/.local/oracle-s11 133-raptor-schritte hinterhalt-ende
```

Die Dateien `NN-name__wram.bin` usw. unter `fight/ambush/oracle` gehören dann in Ordner `NN-name/`, `screen.rgb` als `screen.png` daneben (`soe.slice._rgb_to_png`).

## Angriffe im Dschungel

Der Orakellauf greift niemanden an. Zwei Mitschnitte ab Prüfpunkt 123 (`tools/oracle/death_probe.py`, Kommandos im Kopf von `tests/test_attacks.cpp`, Ablage `.local/attacks/<Fall>`):

- `plant`: der Junge steht neben der Pflanze. Sie trifft ihn (`$8FD6A5`), der Hund greift sie an (`$8FD07F`) und besiegt sie.
- `flyers`: dazu zwei Flieger, deren Lage und Leine das Lua-Skript so setzt, dass sie neben dem Jungen stehen (`$8FD4A5`). Ihr Stich ist die Angriffsart `$0E` (`$8FB788`): Schaden ohne Reaktion (`$8FC0D8`).

`tests/test_attacks.cpp` vergleicht je Durchlauf alle Figuren der Kette Wort für Wort (außer `+$84`), die belegten Geschossplätze, Erfahrung und Geld, dazu die Klänge. Das geworfene Geschoss (`$90DEBF`) ist der Stock, den der Junge im Orakellauf wirft; seine 58 Durchläufe vergleicht `tests/test_e2e.cpp`. Die anderen Wurfsätze (`$90:D9F9`, `$90:DA11`, `$90:DA59`) kommen bis dahin nicht vor und sind nur aus dem Code.

## Was der Slice braucht

Karten (Debugnamen aus `assets/maps/map_names.json`; die Zuordnung Name zu Nummer ist laut `soe/maps.py` nicht verifiziert, passt hier aber zu den Bildern):

| Karte | Debugname | Szenen | Einstiegsskript (`soe.script.enter_script_addr`) |
|---|---|---|---|
| 97 | Secret of Evermore | Titel, Namenseingabe | `$93E48C` |
| 49 | intro | Podunk 1965 (Sepia) | `$93E812` |
| 2 | Alias Mansion b/w | Villa 1965 | `$93E97F` |
| 50 | Intro color | Kino und Straße 1995 | `$948119` |
| 3 | Alias Mansion color | Villa 1995 | `$9482D5` |
| 70 | METRO INTRO | Labor, Omnitopia, erste spielbare Karte, erster Kampf, Fluchtkapsel, Flug (`$0ADB` bleibt beim Flug 70) | `$9CE126` |
| 56 | LANDING | Dschungel nach dem Absturz | `$948902` |

Das Squaresoft-Logo ist keine Karte (`$0ADB` ist dort noch 0): drei Blöcke aus Bank `$C7` (`$C70100`, `$C713A0`, `$C7163B`, Codec 3, nach `$7F0000`) und Paletten per DMA aus `$C70000` und `$C71633`. Die Namenseingabe ist BG-Modus 4 auf Karte 97; ihre Grafik kommt per DMA direkt aus der ROM (`$C425B4`, 4096 Byte nach VRAM-Wort `$2000`, und `$C43634`, 1792 Byte nach VRAM-Wort `$0000`, Frame 2173). Der Flug ist BG-Modus 7 ohne HDMA; seine Daten kommen aus vier Blöcken in Bank `$C6` (`$C637DC`, `$C6555C` Codec 0, `$C65761`, `$C61800`, Frames 24236-24285). Karte 56 lädt aus `$9F80E9`, `$9F8267`, `$9F9976`.

Lieder (`$0E4D`, dieselben Nummern wie die `.spc`-Dateien aus `soe.soundcall`): 1 (Titel), 22 (Namenseingabe), 29 (Podunk 1965 und Omnitopia), 40 (Explosion, Teleport, Absturz), 38 (Podunk 1995), 23 (Labor, Omnitopia allein, erste spielbare Karte), 61 (Bazooka erhalten), 45 (erster Kampf), 26 (Sieg), 46 (zweite Welle, Fluchtkapsel), 39 (Flug), 9 (Dschungel). Dass `$0E4D` das aktuelle Lied ist, stammt aus der Disassemblierung (`secret-of-evermore-re/docs/audio.md`, `$8C8581`). Am APU-Inhalt geprüft ist nur: jeder Wechsel von `$0E4D` bis Prüfpunkt 73 fällt bis zum nächsten Prüfpunkt mit einem großen Umbau des ARAM zusammen (24 000 bis 40 000 geänderte Bytes, sonst rund 10 000 zwischen zwei Prüfpunkten); `$0E4D` wird vor dem Hochladen gesetzt. Dass die Lieddaten aus der ROM-Tabelle im ARAM stehen, ist nicht geprüft (die Einträge der Tabelle `$819903` zeigen auf Kopfdaten, deren Bytes im ARAM nicht direkt vorkommen). Die APU steht an jedem Prüfpunkt in `aram.bin`, `dsp.bin`, `iplrom.bin` und `state.json` (`spc`). Daraus lässt sich eine `.spc`-Datei bauen; ob sie abspielbar ist, ist nicht geprüft (`spc_rip.lua` wartet aus diesem Grund auf einen Hüllkurven-Höhepunkt, weil Abzüge zu festen Frames stumm sein können).

Event-Skripte: beobachtete Werte des Skript-Cursors (DP `$82`-`$84`), auf denen das Orakel wartet. Titel `$93E4AC`-`$93E753`, Podunk 1965 `$93E7D5`-`$93E97E`, Villa 1965 `$93E999`-`$93EA28`, Kino `$93EAD3`-`$93ECD3`, Villa 1995 `$948194`-`$948428`, Labor und Omnitopia `$9CE147`, `$9CC20D`-`$9CC907`, Bazooka bis Flug `$9CC965`-`$9CCC21`, Dschungel `$948A8F`, `$94879E`-`$9488BE`. Ohne laufendes Skript steht der Cursor auf `$000078` (Karte 70) bzw. `$0000F0` (Karte 56), im Kampf auf `$00001E`. DP `$82` wird auch anders genutzt; als Bedingung taugt er nur zusammen mit der Karte.

Grafik und Daten: `assets.csv` im Ablageordner listet jeden Aufruf des Dekompressors `$8C9C22` (Quelle, Ziel, Parameter, Codec) und jede DMA mit ROM-Quelle (Ziel-Register, Größe, VRAM-Wortadresse bzw. CGRAM-Index) mit Framezahl. Kachelsätze der Karten kommen über den Kartenlader aus dem WRAM-Puffer und stehen deshalb nicht als ROM-DMA in der Liste. Beim Öffnen und Schließen jeder Ringmenü-Seite lädt das Spiel die Anordnung von Karte 70 neu (`$A7EB9F` nach `$7FC300`).

## Speicherpunkt und Hund

Bis zum Dschungel gibt es keinen Speicherpunkt, und der Hund bekommt keinen Namen (er heißt bis dahin "The Dog", siehe `secret-of-evermore-re/docs/save.md`). Aus den Skripten und Texten des Spiels:

- Karte 56 hat ihren Ausgang im Nordosten, Kartenpixel x 752 bis 815, y 80 bis 111 (Auslösereinträge sind {y0, x0, y1, x1}, minus den Versatz aus den Kopfbytes 0 und 1, `$8FAC7F`): Skript `$948429` wechselt zu Karte 92 ("Raptor"), wenn das Ereignis-Flag `$3E` nicht gesetzt ist, sonst zu Karte 37 ("FE VILLAGE"). Der zweite Ausgang am Westrand führt zur Hütte des Alchemisten (Karte 51).
- Karte 92: Eintritt unten bei (232, 408). Wer nach y 240 bis 255 läuft, löst den Hinterhalt der Raptoren aus (Skript `$948B88`: vier Raptoren, Kampf, danach Geld); der Ausgang oben setzt Flag `$3E` und führt ins Dorf. Stirbt der Junge im Hinterhalt, wechselt sein Todesskript (`$94941B`) auf Karte 81 statt ins Game Over.
- Speichern: Text 789 ("Well, now that you're both safe in our friendly village... you can save your game! OK? Sure. / No") steht bei `$95D877`, nach den Texten 783-788 ("Are you OK, kid? You took quite a beating out there!", "The raptors got you!", "That's my dog!"). Das ist das Dorf von Fire Eyes nach der Szene mit den Raptoren.
- Hund benennen: Texte 856-859 ("What's his name?", "His name? It's...", Name, "That's... original.") mit dem Befehl `NAME_INPUT` (`$7F`, Argument 3) direkt nach Text 857 bei `$95DD4F`, ebenfalls im Dorf.

Der Speicherpunkt ist aufgenommen (Orakel-Schritte 138 bis 143, Karte 81, lokal in `.local/fight/village` und `.local/field/trace-village`): Frage, Speichermenü (141), "Game Saved" (142), zurück auf der Karte (143). `e2e_ambush_matches_oracle` vergleicht 141 und 142 pixelgleich und den geschriebenen Platz Byte für Byte mit der SRAM des Originals. Das Titelmenü mit Spielstand ist mit einem künstlich geschriebenen Spielstand geprüft (`docs/save.md`, `engine/scene/load_menu.cpp`). Hund benennen ist nachgebaut (`engine/scene/script_map_naming.cpp`: `$7F` öffnet die Namenseingabe des Jungen auf der Karte, Puffer `$7E:2234`, Rückweg wie nach dem Speichermenü; Namenscodes `0x81`/`0x82` im Skripttext zeigen jetzt die Namen), aber nicht aufgenommen: Takt und Bild sind nicht gegen das Orakel geprüft. Danach folgt der Alchemie-Unterricht (`$63` ALCHEMY_SCREEN bei `$95DEAA`, ohne Nachbau).

## Laden

Titel mit dem Platz aus dem Dorf (`.local/fight/load/village.srm`, die SRAM von Prüfpunkt 142), START, Lademenü, "Load this game?", "Yes", der Lader von Karte 81 und ihr Skript bis zur Steuerung (Orakel-Schritte 18 bis 25 in `.local/fight/load/oracle`). `e2e_load_matches_oracle` vergleicht Lademenü und Ladefrage (18 bis 21) und die volle Helligkeit (24) pixelgleich und prüft Lage und Steuerung (25). Aufnahme im Ordner `secret-of-evermore-re`:

```
$env:SOE_LOAD = "1"
uv run python -m soe.slice --sram <re-evermore>/.local/fight/load/village.srm --out <re-evermore>/.local/fight/load/oracle
$env:INTRO_FIRST = "2340"
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-load <re-evermore>/.local/fight/load/oracle 25-laden-kontrolle 20-laden-ausblenden-mitte
```

Gemessen: das Spiel kopiert die Felder des Platzes zurück in den Speicher (alle bis auf `$0B19` gleich), legt den Jungen und den Hund neu an und lädt die Karte; das Kartenskript setzt die Figuren (Flag `$4B0` Bit 0 gesetzt, sonst nähme es den Zweig des Kartenwechsels). Der Lader und der Lieder-Upload rechnen im Original rund 70 Bilder ohne Durchlauf, das baut die Engine nicht nach (docs/plan.md). Offen: das erste sichtbare Bild und die Mitte der Einblendung (die Engine blendet ein Bild früher auf), und die Wege des Hundes und des Mannes nach der Steuerung (Zufall).

## Seite des Hundes

Orakel-Schritte 81 bis 85 (`.local/ring-dog`): ab Prüfpunkt 80 (Player Status des Jungen) R, die Seite des Hundes, R zurück. Aufnahme im Ordner `secret-of-evermore-re` (der Ordner von Prüfpunkt 80 muss in `<out>/oracle` liegen, `--from` schreibt ab 81 dorthin):

```
$env:SOE_DOG = "1"
uv run python -m soe.slice --from 80 --out <re-evermore>/.local/ring-dog/oracle
```

`e2e_ring_dog_page_matches_oracle` läuft den ganzen Ablauf bis Prüfpunkt 80, gibt dann die Tasten des Mitschnitts und vergleicht 81, 82, 84 und 85 pixelgleich. Das erste Bild nach dem Aufbau (83) liegt in der Zeit, die das Original im Schwarzen rechnet (docs/plan.md) und wird nur gezeigt. Gemessen: Name `$2234`, Figurenblock `$4F37`, Werte `$0A89` ff., Erfahrung `$0A93`, Stufe `$0A9A`; rechts statt der Ausrüstung "Attack Skill:" (`$C5:2057`) mit Stufe und Prozent der Waffenübung `$0B07` ("1:0", wie im Weapon Skill).

## Seite Action

Orakel-Schritte 81 und 82 (`.local/ring-action`, gleiche Aufnahme wie bei der Seite des Hundes, Prüfpunkt 80 in `<out>/oracle`): Ring auf "Action", B, die Seite.

```
$env:SOE_ACTION = "1"
uv run python -m soe.slice --from 80 --out <re-evermore>/.local/ring-action/oracle
```

`e2e_ring_action_page_matches_oracle` vergleicht die Seite pixelgleich samt OAM. Die Figur des gewählten Felds blinkt (16 Durchgänge, sichtbar ab dem 6. Durchgang der Seite, Mitschnitt run4); wie lange das Original beim Öffnen im Schwarzen rechnet, baut die Engine nicht nach, der Test sucht darum die Phase innerhalb einer Periode. Zeichenfolge, Fenster und Paletten stammen aus dem Ring-Mitschnitt `run4` (`ring.txt`, Bild 20251): Rahmen (1,4 26x9), (1,13 26x9), (1,22 30x4), (27,4 4x9), (27,13 4x9), Ziffernspalten `$8D8578` ff., Figuren `$CB0165` und `$CC1867`, Klammern `$CD335A`, Leisten `$CD3F0A`. Ungemessen: die Tasten, die Grenzen der Spalten (`$0ADE + $0ABA`, `$0B08`) und welches Feld mit dem Ring des Hundes beginnt.

## Stereo und Mono

Orakel-Schritte 82 bis 84 (`.local/ring-stereo`, Prüfpunkt 80 in `<out>/oracle`): Ring auf "Control Prefs", B, dann zweimal Select.

```
$env:SOE_STEREO = "1"
uv run python -m soe.slice --from 80 --out <re-evermore>/.local/ring-stereo/oracle
```

Gemessen: Select kippt Bit 0 von `$306000` (0 Stereo mit Figur `$CD42B8`, 1 Mono mit `$CD42D7`, beide bei (234, 136)) und sendet Befehl `$16` mit dem Y aus `$C5:0008`; die Engine schaltet `PageContext::sound_option` um (ScriptMap, bei Spielständen im Karten-SRAM und im Speicher des Speichermenüs) und gibt den Befehl an den Treiber. Der Start setzt die Tonart auf 1 (Mono), wenn kein Platz gültig ist (`$808B87`, `GameData`); der Mitschnitt läuft ab einem Zustand ohne Batterie-RAM und beginnt darum mit Stereo (der Test legt das so an). `e2e_ring_stereo_page_matches_oracle`: 82 (Stereo) und 83 (Mono) pixelgleich samt OAM. Nur gezeigt: 81 (im Schwarzen) und 84, das Zurückschalten auf Stereo: das Original trifft die Kacheln der ersten Anzeige wieder (Kachel `$D6`), die Engine legt sie neu an (`$DB`), im Bild 222 Pixel anders; Ursache in der Platzvergabe der Sprites (`SpriteSnes`, LRU) noch nicht gefunden. Ob der Befehl `$16` im Treiber etwas hörbar ändert, ist nicht gemessen.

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
- **Stereo/Mono zurückschalten (Bild 84):** die Kachelplätze der Figur weichen ab, siehe oben.
- **Hund benennen:** nicht erreicht, siehe oben.
- **HDMA-Zeilen:** der Dekoder (`decodeHdma`) ist eingebaut, aber ungeprüft, weil der Slice kein HDMA nutzt. "Ab Bildzeile `line`" ist eine Annahme.
- **Mitten-im-Bild-Schreibzugriffe** sind nur in Reihenfolge erfasst, ohne Zeile.
- **Zufall im Kampf:** die Rolle von `$0133`-`$0139` im Schaden ist nicht geprüft.
- Die Lua-API-Beschreibung stammt aus der Doku des Mesen2-Quellstands, nicht aus 2.1.1; die Feldnamen von `emu.getState` können sich mit Mesen-Versionen ändern.
