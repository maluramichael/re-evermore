# Durchspielen: der Autopilot

Der Autopilot spielt den Slice in einem Lauf vom Einschalten bis zum Ende (Playbook, HANDBUCH.md Abschnitt 30). Ins Spiel gehen nur Controller-Tasten auf demselben Weg wie von der Tastatur; er lädt keinen Stand, springt nicht und schreibt nichts in den Spielzustand. Lesen darf er ihn, um Tasten zu wählen. Der Weg steht in [loesungsweg.md](loesungsweg.md), die Ziele in `tests/playthrough/*.route` (Grammatik: `engine/autopilot/route.h`).

## Aufruf

```
uv run --no-project python -I tools/build.py --filter autopilot    # bauen und durchspielen (auch im Pre-Push-Hook)
evermore.exe -rom <rom> -autopilot tests\playthrough -godmode on              # kopflos, ohne Ton, Exitcode 0 oder 1
evermore.exe -rom <rom> -autopilot tests\playthrough -godmode on -shot a.bmp  # dazu je Wegmarke a-<marke>.bmp
evermore.exe -rom <rom> -showcase -showcase-speed 4               # zuschauen (Abschnitt 31), nur von Hand starten
                                                                  # endet 10 s nach dem Ziel, mit -showcase-hold erst beim Schließen
evermore.exe -rom <rom> -godmode on -showcase-record lauf.mp4     # Video 1920x1080 mit Ton, ohne Fenster (braucht ffmpeg)
evermore.exe -rom <rom> -showcase-record lauf.mp4 -showcase-nomusic   # dasselbe ohne Musik, Effekte bleiben
```

Im Test: `EVERMORE_PLAY_SHOTS=<ordner>` legt die Bilder der Wegmarken dorthin (sonst `.local/bin/autopilot`), `EVERMORE_PLAY_TO=<n>` spielt nur die ersten n Abschnitte. Einen Einstieg in der Mitte gibt es nicht: er bräuchte einen geladenen Stand.

## Rot wird der Lauf, wenn

- ein Ziel in seiner Zeitgrenze (Spielbilder) nicht erreicht ist,
- eine Skript-VM anhält,
- die Engine einen Zweig ohne Umsetzung meldet (Figuren, Kampf, Tontreiber; der Tonchip rechnet stumm mit) oder der Vorspann ohne Übergabe endet,
- eine bekannte Lücke nicht mehr vorkommt (dann aus der Route streichen).

Beim Abbruch stehen Szene, Figuren, laufende Skripte und Inventar im Bericht, dazu ein Bild.

Eine **bekannte Lücke** steht in der Routendatei ihres Abschnitts (`gap <meldung>`, mit Begründung). Sie wird bei jedem Lauf gemeldet, macht ihn aber nicht rot; jede andere Meldung tut das.

## Wegfindung statt Bildzählen

Wohin der Pilot läuft, steht in Kartenpixeln, nicht in Tasten und Bildern:

```
point huette 672 282               # Wegpunkt mit Namen (gilt ab hier in allen Abschnitten)
goto 520 712 limit=1500            # zu den Kartenpixeln, der Pilot sucht den Weg selbst
goto huette until map 37           # oder zum Wegpunkt; until: ein Ausgang beendet das Laufen
goto exit 0 until map 92           # zum n-ten Ausgang (Trittauslöser der Kartendaten)
goto object 3                      # zum n-ten Knopfauslöser (Truhe, Hütte)
goto figure 0                      # neben eine wandernde Figur und zu ihr drehen
fight until song 26                # die Gegner der Karte bekämpfen, bis die Bedingung gilt
fight from 192 164 up until song 40  # a boss that stands: strike upwards from this place, also while a script runs
talk 0                             # follow the 0th figure and press B until its talk begins
press b until choice               # until a text waits for an answer
trade petals                       # in the open shop ring: buy or sell one, then shut the ring
trade petals 5                     # up to five, as long as the talons last
heal petals 18                     # to the end of the section: a Petal for the boy or the dog whenever they have less than 18 HP
avoid triggers                     # to the end of the section: goto goes around exits, scenes and quicksand if it can
cross 352 744 352 790              # over quicksand: wait on its edge until the hole is shut and nobody stands in the way
use petals                         # ring menu: the boy uses one on himself
press up until frames 3            # eine Taste einmal antippen (zum Hinsehen)
press b until frames 3             # B einmal: den Mann ansprechen
mapshot dorf-karte                 # Bild der Karte zum Ablesen der Koordinaten
```

`goto` sucht auf einem 8-Pixel-Raster mit derselben Formprüfung wie die Bewegung des Spiels (`world/movement.h`
`shape_free`, Ebene und Spielerfigur der Szene) den kürzesten Weg und läuft ihn Ecke für Ecke ab
(`autopilot/pathfind.h`). Türen und Skripte, die Zellen umstellen, gelten ab dem nächsten Suchen; steht die Figur
20 Bilder still, sucht der Pilot neu. Läuft ein Skript, wartet er. Zu Gegnern und anderen Figuren hält der Weg Abstand,
solange es einen solchen gibt. `mapshot` nummeriert Ausgänge und Objekte im Bericht.

`talk` never presses B in front of a pot or gourd: B would search it when the figure is a step too far away. A hut door
is one or two pixels wide; when the 8 pixel lattice misses it, `goto` takes a free way with one corner from nearby.

`fight` schießt mit der Bazooka bzw. schlägt im Nahkampf: in die Reihe des Gegners stellen, seinen Anlauf abwarten,
bei voller Leiste zuschlagen, beim Laden Abstand halten. Ein Gegner, der nicht anläuft (Maden, Blumen), wird nach zwei Sekunden selbst aufgesucht. `fight until no-enemies` endet, wenn seit 15 Sekunden kein
Gegner mehr steht oder wartet (die Raptoren kommen in Wellen).

`fight from` is for a boss that is hit from one place. The pilot goes there, or in front of what bars the way in, and
strikes in the given direction. When the ribs of Thraxx close around the boy there is no way any more: then he strikes
at a button trigger beside him, which opens them again. The scripts of such a map never stop, so the pilot asks whether
the figure obeys the pad and not whether a script runs, for healing too.

Hat die Geschichte zwei Ausgänge, spielt je ein Abschnitt einen davon: `only <bedingung>` lässt den Rest des
Abschnitts aus, wenn sie nicht gilt. Beim Hinterhalt der Raptoren sind das `08a_niederlage` (`only map 81`, man wacht
im Dorf auf) und `08b_sieg` (`only map 92`, zu Fuß in die Hütte von Fire Eyes).

## Startverschiebungen

Ein Lauf hängt am Takt: was bei einem Bild klappt, kann ein paar Bilder später scheitern. Deshalb prüft
`uv run --no-project tools/autopilot_sweep.py --lang english,german --offsets 0-45` jeden Lauf mit zusätzlichen
Leerbildern; `--from`/`--to` beschränken auf Abschnitte (Schalter `-autopilot-shift` der Exe). Eine Verschiebung am
Start verpufft in den ersten Wartestellen: wer einen Kampf streuen will, setzt sie mit `--from` direkt davor an.

`mapshot <name>` schreibt ein Bild der begehbaren Fläche (weiß frei, dunkel gesperrt) mit Gitter alle 64
(fein) und 256 Kartenpixeln (kräftig), Trittauslösern orange (Ausgänge, Szenen), Knopfauslösern violett
(Hütten, Truhen, Gespräche), dem Spieler grün und den Figuren rot, 2 Kartenpixel je Bildpixel. Dazu steht die Figurenliste
mit Koordinaten im Lauf-Protokoll. So entsteht eine Route aus den Schritten der Lösung ohne Probieren.

## Stand je Abschnitt (31.12.2026)

| Abschnitt | Inhalt | Slice-Schritte | Ende bei Spielbild |
|---|---|---|---|
| `01_start` | Logo, Titel, START, Name "Boy" | S1, S2, S4 | 2689 |
| `02_vorspann` | Vorspann bis zur Kontrolle im Labor | S5, S6 | 18560 |
| `03_bazooka` | Behälter, Bazooka, die Roboter erscheinen | S6, S7 | 19342 |
| `04_ringmenue` | fünf Einträge des Statusrings, Waffe und Munition | S8 | 20786 |
| `05_kampf` | beide Guardbots, Siegesszene | S7 | 21488 |
| `06_flucht` | zweite Welle, Fluchtkapsel, Flug, Absturz, Dschungel, ein paar Schritte | S9, S10 | 25140 |
| `07_raptoren` | Weg aus dem südlichen Dschungel, Karte der Raptoren bis zur Kontrolle | S11 | 26462 |
| `08_dorf` | Hinterhalt der Raptoren, gekämpft bis kein Gegner mehr steht | S12 | 36112 |
| `08a_niederlage` | nur nach der Niederlage (Karte 81): Speichern mit "Sure", Kontrolle | S12 | ausgelassen |
| `08b_sieg` | nur nach dem Sieg (Karte 92): ins Dorf (Karte 37), in Fire Eyes' Hütte | S12 | 37323 |
| `09_huette` | aus der Hütte ins Dorf, zum Mann vor Fire Eyes' Hütte, Hund benennen ("Rex"), Alchemie-Unterricht | S13 | 42267 |
| `10_dorf` | the village: two villagers, 30 talons from a gourd, buy and use a Petal, a night in the inn, sell the Nectar of the inn, Petals for the rest, out of the east gate onto map 91 | S14 | 50064 |
| `11_treibsand` | map 91 to its east exit, over the quicksand of map 89, around the tar of map 103 into the hive (map 22) | S14 | 61523 |
| `12_kaefernest` | the bug mazes: map 22 to its north exit, map 23 round the hive and over the bone bridges of map 103, up to the door of Thraxx | S14 | 69145 |
| `13_thraxx` | map 24: the fight against Thraxx, the Spider's Claw, until the boy is under control again | S14 | 77055 |

Der ganze Lauf braucht rund 40 Sekunden, auf einem voll ausgelasteten Rechner mehrere Minuten. Hilfen: bis zur Tür von Thraxx keine. In `13_thraxx` hat der God-Mode in diesem Lauf 14 Mal einen tödlichen Treffer abgefangen (5 bis 68 Mal bei 48 verschobenen Starts, alle kommen an): der Junge kommt mit 18 von 48 KP und den letzten Petals an, mehr Heilung liegt nicht auf dem Weg. In allen anderen Abschnitten macht eine Hilfe den Test rot (`Result::helped`). Der Hinterhalt kann so oder so ausgehen; in diesem Lauf gewinnt der Junge, deshalb wird `08a_niederlage` ausgelassen.

## Bekannte Lücken

Auf dem Weg des Autopiloten keine. Das sagt nur etwas über diesen Weg: daneben fehlen Zweige, die er nie betritt.

| Fehlt | Folge heute |
|---|---|
| Stufenaufstieg (`$8F8310`, `$8F84E5`) | Werte und Meldung sind da, der Effekt `$8F911A` fehlt |
| Rückfrage vor dem Überschreiben eines Spielstands | eigene, noch nicht gemessene Anordnung |

## Gefunden

- Tontreiber, Zweig `$09A4` (`BBS $4F.6,$09AA`): im Spiel erreichte ihn der Vorspann bei Bild 7240, und der Ton blieb danach stumm. Die Abzüge enthalten kein solches Instrument, deshalb hatte es kein Test gemerkt. Umgesetzt, `audio_instrument_without_pitch_conversion` vergleicht mit dem echten Treiber.
