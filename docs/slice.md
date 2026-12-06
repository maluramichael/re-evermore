# Slice 1: Orakel und Prüfpunkte

Das Orakel ist der Maßstab für Slice 1 (`docs/plan.md`, Schritt S0): ein Mesen2-Lauf ab dem Einschalten mit festen, frame-genauen Eingaben, der an benannten Prüfpunkten den kompletten Zustand der Maschine ablegt. Jeder Schritt S1 bis S10 gilt als fertig, wenn Bild und Zustand am Prüfpunkt gleich dem Orakel sind.

- Lua-Skript mit den Eingaben: `secret-of-evermore-re/tools/mesen/slice_oracle.lua` (Liste `STEPS` am Ende)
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
```

Mesen läuft dabei nur über `soe.mesen.run`, das eine rechnerweite Sperre hält (nie zwei Emulatoren gleichzeitig) und Mesen ohne Fenster mit niedriger Priorität startet. Ein Lauf bis zur Namenseingabe dauert etwa eine Minute, der ganze Slice bis zur ersten spielbaren Karte etwa zehn Minuten (der Rechner arbeitet nebenher, Mesen läuft mit niedriger Priorität). Mesen beendet sich nach `--timeout` Sekunden selbst (Standard im Treiber 1800). Lua-Fehler landen in `error.txt` und beenden den Lauf, das Mesen-Protokoll steht in `mesen.log`.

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
| `vars` | Spielvariablen aus dem WRAM: `map` (`$0ADB`), `song` (`$0E4D`), `cam_x`/`cam_y` (`$0059`/`$005B`), `script` (Cursor der Event-Skript-VM, DP `$82`-`$84`), `pal` (Bytesumme des Palettenpuffers `$7E6187`), `cg` (Bytesumme des CGRAM), `oam` (Sprites mit Y unter 224 im OAM-Schatten `$7EAC42`), `pad` (Joypad, wie das Spiel es sieht, `$0EC8`), `boy_x`/`boy_y` (Position des Jungen in Kartenpixeln, `$4EA3`/`$4EA5`) |
| `ppu_regs` | PPU-Register am Bildanfang, Felder und Reihenfolge wie `PpuRegs` in `engine/gfx/ppu.h` |
| `ppu_regs_end` | dieselben Register am Bildende |
| `ppu_regs_extra` | `oamaddl`/`oamaddh` (`$2102`/`$2103`), fehlen in `PpuRegs` |
| `ppu_written` | zuletzt geschriebenes Byte je Register `$2100` bis `$2133` (52 Werte, -1 = nie geschrieben) |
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

Zeilenweise Änderungen: HDMA ist bis zur ersten spielbaren Karte nie eingeschaltet (`hdmaen_frame` 0), und es gibt keine Schreibzugriffe mitten im Bild; `lines` ist überall leer. Für spätere Prüfpunkte liest das Orakel bei eingeschaltetem HDMA die Tabellen (Kanalregister aus `emu.getState`, Tabellenbytes über den nebenwirkungsfreien Debug-Bus) und spielt die Übertragungen auf dem Registerstand vom Bildanfang nach (ungeprüft, siehe Offen).

## Prüfpunkte

Stand: Lauf vom 06.12.2026, 73 Prüfpunkte vom Einschalten bis zur ersten spielbaren Karte (Frame 19233, gut 6 Minuten 25 Sekunden Spielzeit). Die Namen der Szenen stammen aus dem Lauf: Texte stehen so, wie sie im Bild zu lesen sind. "Karte" ist `$0ADB`, "Lied" `$0E4D`, "BG-Modus" die unteren 3 Bit von `$2105` am Bildanfang. Frame-Angaben gelten für diesen Lauf mit genau diesen Eingaben.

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
| `24-vorspann-podunk-strasse` | 3432 | 25 | 49 | 29 | 1 | `0F` | Straße, volle Helligkeit |
| `25-vorspann-podunk-schwenk` | 4065 | 633 | 49 | 29 | 1 | `0F` | Kamera fährt nach rechts zum Kino |
| `26-vorspann-experiment` | 5041 | 976 | 49 | 29 | 1 | `0F` | Text "An experiment is about to conclude..." |
| `27-vorspann-villa-schwenk` | 5271 | 230 | 2 | 29 | 1 | `0F` | Villa (Karte 2), Kamera fährt nach oben |
| `28-vorspann-villa-schwenk-mitte` | 5772 | 501 | 2 | 29 | 1 | `0F` | Villa, Anker + 500 Frames |
| `29-vorspann-professor-rede` | 6670 | 898 | 2 | 29 | 1 | `0F` | "My friends, prepare to be a part of history!" |
| `30-vorspann-professor-knopf` | 6963 | 293 | 2 | 29 | 1 | `0F` | "With a twist of a knob here... and a flip of a switch there..." |
| `31-vorspann-professor-panne` | 7174 | 211 | 2 | 29 | 1 | `0F` | "Wait a minute... that's not right." |
| `32-vorspann-explosion` | 7305 | 131 | 2 | 40 | 1 | `0F` | Lied 40 beginnt |
| `33-vorspann-blitz-weiss` | 7452 | 147 | 2 | 40 | 1 | `0F` | weißer Blitz |
| `34-vorspann-dreissig-jahre` | 7700 | 248 | 2 | 40 | 1 | `0F` | Text "Thirty years later..." |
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
| `45-vorspann-tuer-offen` | 10165 | 466 | 3 | 38 | 1 | `0F` | "Hmmm... the door is open." |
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
| `57-vorspann-teleport-weiss` | 15130 | 141 | 70 | 40 | 1 | `0F` | weißer Blitz |
| `58-vorspann-ankunft-weiss` | 15265 | 135 | 70 | 29 | 1 | `0F` | Lied 29, noch weiß |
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

Prüfpunkte innerhalb einer Textbox liegen eine gemessene Zahl von Frames nach dem Beginn des Skript-Abschnitts (Spalte "seit vorigem" und die Liste `STEPS`), wenn der Text vollständig dasteht. Die übrigen Prüfpunkte hängen an Zuständen: Palettensumme (Squaresoft), Karte, Helligkeit, Kameraposition, Cursor der Event-Skript-VM (DP `$82`-`$84`), Cursor der Namenseingabe.

## Eingaben

Alle Eingaben stehen in `STEPS`. Bis zur ersten spielbaren Karte sind es nur diese (Frames, in denen der Knopf gedrückt ist):

- Frame 2153-2154: START im Titel, 30 Frames nachdem "Press START" steht (Skript `$93E753`). Ohne Eingabe blendet der Titel ab Frame 2615 aus und die Demo (Karte 49, Lied 37) beginnt.
- Frame 2289-2590: Name "Boy" in der Namenseingabe. Das Raster hat 18 Spalten, der Cursor steht in `$7E03DB` (Zeile * 18 + Spalte, Start auf "Ok" = 71), der Name als ASCII ab `$7E2210`. Das Orakel tippt das Steuerkreuz 2 Frames an, bis der Cursor auf dem Buchstaben steht, dann B, bis der Buchstabe im Puffer steht. Ein leerer Name wird mit START nicht angenommen.
- Frame 2600-2601: START beendet die Namenseingabe.

Danach läuft der ganze Vorspann ohne Eingabe, auch alle Textboxen. Einen Namen für den Hund fragt das Spiel bis zur ersten spielbaren Karte nicht ab.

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
| erste spielbare Karte, Spieler hat die Kontrolle | ab 19182 | |

Die Helligkeitsrampen laufen über INIDISP (`ppu_regs.inidisp`), das Squaresoft-Logo dagegen über die Palette bei voller Helligkeit.

## Was der Slice braucht

Karten (Debugnamen aus `assets/maps/map_names.json`; die Zuordnung Name zu Nummer ist laut `soe/maps.py` nicht verifiziert, passt hier aber zu den Bildern):

| Karte | Debugname | Szenen | Einstiegsskript (`soe.script.enter_script_addr`) |
|---|---|---|---|
| 97 | Secret of Evermore | Titel, Namenseingabe | `$93E48C` |
| 49 | intro | Podunk 1965 (Sepia) | `$93E812` |
| 2 | Alias Mansion b/w | Villa 1965 | `$93E97F` |
| 50 | Intro color | Kino und Straße 1995 | `$948119` |
| 3 | Alias Mansion color | Villa 1995 | `$9482D5` |
| 70 | METRO INTRO | Labor, Omnitopia, erste spielbare Karte | `$9CE126` |

Das Squaresoft-Logo ist keine Karte (`$0ADB` ist dort noch 0): drei Blöcke aus Bank `$C7` (`$C70100`, `$C713A0`, `$C7163B`, Codec 3, nach `$7F0000`) und Paletten per DMA aus `$C70000` und `$C71633`. Die Namenseingabe ist BG-Modus 4 auf Karte 97; ihre Grafik kommt per DMA direkt aus der ROM (`$C425B4`, 4096 Byte nach VRAM-Wort `$2000`, und `$C43634`, 1792 Byte nach VRAM-Wort `$0000`, Frame 2173).

Lieder (`$0E4D`, dieselben Nummern wie die `.spc`-Dateien aus `soe.soundcall`): 1 (Titel), 22 (Namenseingabe), 29 (Podunk 1965 und Omnitopia), 40 (Explosion, Teleport), 38 (Podunk 1995), 23 (Labor, Omnitopia allein, erste spielbare Karte). Dass `$0E4D` das aktuelle Lied ist, stammt aus der Disassemblierung (`secret-of-evermore-re/docs/audio.md`, `$8C8581`). Am APU-Inhalt geprüft ist nur: jeder Wechsel von `$0E4D` fällt bis zum nächsten Prüfpunkt mit einem großen Umbau des ARAM zusammen (24 000 bis 40 000 geänderte Bytes, sonst rund 10 000 zwischen zwei Prüfpunkten); `$0E4D` wird vor dem Hochladen gesetzt. Dass die Lieddaten aus der ROM-Tabelle im ARAM stehen, ist nicht geprüft (die Einträge der Tabelle `$819903` zeigen auf Kopfdaten, deren Bytes im ARAM nicht direkt vorkommen). Die APU steht an jedem Prüfpunkt in `aram.bin`, `dsp.bin`, `iplrom.bin` und `state.json` (`spc`). Daraus lässt sich eine `.spc`-Datei bauen; ob sie abspielbar ist, ist nicht geprüft (`spc_rip.lua` wartet aus diesem Grund auf einen Hüllkurven-Höhepunkt, weil Abzüge zu festen Frames stumm sein können).

Event-Skripte: beobachtete Werte des Skript-Cursors (DP `$82`-`$84`), auf denen das Orakel wartet. Titel `$93E4AC`-`$93E753`, Podunk 1965 `$93E7D5`-`$93E97E`, Villa 1965 `$93E999`-`$93EA28`, Kino `$93EAD3`-`$93ECD3`, Villa 1995 `$948194`-`$948428`, Labor und Omnitopia `$9CE147`, `$9CC20D`-`$9CC907`. Danach steht der Cursor auf `$000078` (kein Skript aktiv). DP `$82` wird auch anders genutzt (zwischendurch Werte wie `$000032`); als Bedingung taugt er nur zusammen mit der Karte.

Grafik und Daten: `assets.csv` im Ablageordner listet jeden Aufruf des Dekompressors `$8C9C22` (Quelle, Ziel, Parameter, Codec) und jede DMA mit ROM-Quelle (Ziel-Register, Größe, VRAM-Wortadresse bzw. CGRAM-Index) mit Framezahl. Im Slice sind das 21 Dekompressionen (Logo und die Kartenlader der Karten 97, 49, 2, 50, 3, 70) und rund 100 000 kleine DMAs, fast alle Sprite-Kacheln (Banks `$D6`, `$D9`, `$DA`, `$DB`, `$DD`, `$E0`, je 32 oder 64 Byte pro Frame) und Paletten (Banks `$90`, `$C4`, `$C7`). Kachelsätze der Karten kommen über den Kartenlader aus dem WRAM-Puffer und stehen deshalb nicht als ROM-DMA in der Liste.

## Geprüft

- Reproduzierbarkeit: zwei ganze Läufe ergeben byte-gleiche VRAM-, CGRAM-, OAM-, WRAM-, ARAM-, DSP- und SRAM-Abzüge an allen 73 Prüfpunkten; mit `--snes.disableFrameSkipping=true` auch byte-gleiche Bilder (ein Lauf bis Prüfpunkt 30 gegen den ganzen Lauf: 240 Dateien gleich).
- Einstieg über Spielstand: `--from 16` bis 20 ergibt dieselben Dateien wie der Lauf ab dem Einschalten (Bild und alle Speicher der Prüfpunkte 17 bis 20 byte-gleich).
- Bild und Register gehören zum selben Frame: in den Überblendungen (Prüfpunkte 17 und 23) erklären die CGRAM-Farben mit der Helligkeit desselben Frames alle Pixel, mit der des Nachbarframes nicht. Mesen rechnet die Helligkeit als `c5 * b / 15` (abgerundet).
- Farbkanäle: in allen 73 Bildern hat jeder Kanalwert die Form `(c << 3) | (c >> 2)`.
- Register: `regs_check` ist an allen Prüfpunkten leer. HDMA ist im ganzen Slice bis zur ersten spielbaren Karte aus, es gibt keine Registerwechsel mitten im Bild und keine IRQs.

## Offen

- **Titelmenü mit Spielstand, Spielstand-Auswahl, Laden und Speichern:** das Spiel schreibt bis zur ersten spielbaren Karte nur ein Byte ins SRAM (`$00` = 1, zwischen Frame 298 und 507, also beim Laden des Titels); einen Spielstand legt es nicht an. Ein Lauf mit diesem SRAM als Startabbild (`--sram`) ergibt an den Prüfpunkten 16 bis 19 byte-gleiche Bilder und WRAM wie mit Nullen, also ebenfalls kein Menü. Mit leerem SRAM geht START im Titel direkt zur Namenseingabe, ein Menü erscheint nicht (Spur: der Titel blendet 2157-2170 aus, 2171-2272 ist das Bild ausgetastet, ab 2273 blendet die Namenseingabe ein). Für Menü und Auswahl braucht es einen gültigen Spielstand. Weg: das Orakel speichert an einem Speicherpunkt im Spiel, dann ein zweiter Lauf mit `--sram <sram.bin dieses Prüfpunkts>`. Ein Speicherpunkt liegt nicht vor der ersten spielbaren Karte; nicht erreicht.
- **Namenseingabe Hund:** kommt bis zur ersten spielbaren Karte nicht vor.
- **Erster Kampf, Ringmenü, Jet, Bruchlandung, Dschungel:** nicht erreicht. Von der ersten spielbaren Karte aus nach unten läuft der Junge in den Gang (Karte 70, Position 496/418), verschwindet dort, und das Spiel zeigt keine Reaktion (DP `$82` steht auf `$0082`). Versucht: Steuerkreuz unten weiter gehalten, rund 900 Frames ohne Eingabe gewartet, einige Male B gedrückt; A und die anderen Richtungen noch nicht. Nach oben endet der Weg an der Plattform (496/171) ohne Ereignis. Der nächste Schritt ist, die Trigger von Karte 70 (`soe.script._map_triggers`: Ereignisse bei Zellen 30-31/49-51, 34-35/49-51, 43-44/49-51, 47-48/49-51, 46-47/62-64, B-Trigger bei 16-18/52-54, 13-15/49-51, 47-48/44-46; Einheit der Koordinaten im Vergleich zur Position in Pixeln noch unklar) mit der Bewegung abzugleichen.
- **HDMA-Zeilen:** der Dekoder (`decodeHdma` im Lua-Skript, schreibt `hdma` und `lines` in `state.json`) ist eingebaut, aber ungeprüft, weil der Slice bisher kein HDMA nutzt. "Ab Bildzeile `line`" (Übertragung k wirkt ab sichtbarer Zeile k) ist eine Annahme, nicht am Bild verifiziert.
- **Mitten-im-Bild-Schreibzugriffe** sind nur in Reihenfolge erfasst, ohne Zeile (die Zeile ließe sich nur über die Zähler `$2137`/`$213D` lesen, das hätte Nebenwirkungen).
- Die Lua-API-Beschreibung stammt aus der Doku des Mesen2-Quellstands, nicht aus 2.1.1. Geprüft auf 2.1.1 ist alles, was das Orakel benutzt (Lauf oben); die Feldnamen von `emu.getState` können sich mit Mesen-Versionen ändern.
- `$2102`/`$2103` (OAM-Adresse, wichtig für die OBJ-Prioritätsrotation) fehlen in `PpuRegs`; sie stehen in `ppu_regs_extra`. Vorschlag an den Integrator, sie in `ppu.h` aufzunehmen.
