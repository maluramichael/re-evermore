# Ringmenü

## Ringmenü

Bisher gibt es zwei Ringe: den Statusring (Player Status, Weapon Skill, Targeting, Window Edit, Control Prefs) und den Waffenring mit der Bazooka. Jede Seite hat einen Prüfpunkt (`ring-*` für den Ring mit dem gewählten Eintrag, `ring-seite-*` für die Seite). Seiten sind BG-Modus 4 und werden in der Austastung aufgebaut; das Orakel wartet, bis Modus 4 und volle Helligkeit 20 Frames lang stehen. Weapon Skill hat drei Seiten (Swords, Axes, Spears, mit R), Player Status zeigt "R OTHER PLAYER" (die Seite des Hundes steht unten). Targeting ist keine eigene Seite, sondern ein Zielcursor auf dem Feld (Titel "Guardbot"). Die Roboter stehen, solange der Ring offen ist, und bewegen sich zwischen den Seiten weiter; HDMA, IRQs oder Registerwechsel mitten im Bild gibt es auch im Menü nicht.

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
