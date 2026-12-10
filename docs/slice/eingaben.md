# Eingaben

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
