# Lösungsweg

Der Weg in Spielreihenfolge, so weit die Engine ihn hat. Beleg je Schritt: **gefahren** (der Autopilot hat es getan, [durchspielen.md](durchspielen.md)), **Orakel** (im Mesen-Lauf von [slice.md](slice.md) gesehen), **Skript** (aus den Skripten gelesen), **Komplettlösung** (Quelle unten).

| Nr. | Schritt | Beleg |
|---|---|---|
| 1 | Logo und Titel ansehen; bei "Press START" START | gefahren |
| 2 | Namen eingeben (Raster mit B), mit START bestätigen | gefahren |
| 3 | Der Vorspann läuft von selbst bis ins Labor (Karte 70) | gefahren |
| 4 | Zum Behälter rechts der Plattform (Kartenpixel 520, 215), nach rechts gewandt B: die Bazooka (Lied 61) | gefahren, Komplettlösung |
| 5 | Zwei Guardbots steigen aus den Bodenklappen (Lied 45); abwarten, bis die Kontrolle zurück ist | gefahren |
| 6 | Wer will: Statusring (Y) mit Player Status, Weapon Skill, Targeting, Window Edit, Control Prefs; Waffenring, Bazooka, Munition | gefahren |
| 7 | Beide Guardbots besiegen: auf eine Linie mit ihnen laufen, hinsehen, B. Danach Siegesszene (Lied 26) | gefahren, Komplettlösung |
| 8 | Weitere Guardbots, Flucht zur Kapsel, Flug, Absturz: alles ohne Eingaben bis in den Dschungel | gefahren |
| 9 | Im Dschungel die Textfenster mit B weiterschalten, bis der Spieler wieder steuert; loslaufen | gefahren |
| 10 | Südlicher Dschungel: mit gehaltenem L oder R läuft der Hund zu einer Stelle, an der es etwas zu finden gibt (Knopf B davor) | Orakel (Hund), Skript (Fundstellen) |
| 11 | Nach Norden, dann Nordosten zum Ausgang (Kartenpixel x 752 bis 815, y 80 bis 111). Pflanzen lassen sich umgehen, Fliegern kaum. Der Ausgang am Westrand führt nur zur Hütte des Alchemisten | gefahren, Komplettlösung, Skript |
| 12 | Karte der Raptoren (92): kurze Szene, dann steuert der Spieler wieder | gefahren |
| 13 | Nach Norden in den Hinterhalt der Raptoren. Sieg und Niederlage gehören zur Geschichte. Nach der Niederlage weiter mit Schritt 14, nach dem Sieg mit Schritt 15. Ohne Gegenwehr dauert die Niederlage einige Minuten, weil die Raptoren lange in den Büschen hocken | gefahren, Orakel |
| 14 | Im Dorf die Texte weiter; bei "you can save your game" mit "Sure" speichern (oder "No thanks"), weiter mit Schritt 16 | gefahren |
| 15 | Nach dem Sieg oben hinaus ins Dorf (Karte 37) und in Fire Eyes' Hütte (Karte 81) | gefahren |
| 16 | Aus der Hütte ins Dorf, zum Mann vor Fire Eyes' Hütte, mit B ansprechen und dem Hund einen Namen geben | gefahren |
| 17 | Alchemie-Unterricht: B legt Flash in den letzten Ringplatz, noch einmal B nimmt die Formel heraus, Y schließt die Seite; die Texte weiter bis zur Kontrolle | gefahren |
| 18 | Out of Fire Eyes' hut into the village; B talks to the villagers | gefahren |
| 19 | Hut at (656, 384): B in front of the right gourd, 30 talons | gefahren, Orakel ([dorf.md](slice/dorf.md)) |
| 20 | Item shop, hut at (256, 480): talk to the shopkeeper, "Buy items.", two B on the Petals (15 talons), Y shuts the ring | gefahren, Orakel |
| 21 | Ring menu (Y), Down to the items, Petals, B, B on the boy: his hit points come back | gefahren, Orakel |
| 22 | Inn, hut at (800, 448): talk to the innkeeper, "Sure." for 10 talons, in the morning boy and dog are healed. Saving is offered | gefahren, Orakel |
| 23 | The left pot of the inn holds a Nectar; "Sell items." in the item shop gives 10 talons for it | gefahren, Orakel |
| 24 | Out of the east gate (976, 768 to 1008, 848) onto map 91 | gefahren, Orakel ([treibsand.md](slice/treibsand.md)) |
| 25 | Map 91 to its east exit (848, 248), map 89 over the quicksand to the south exit (400, 1224): five strips, each time wait on the edge, then straight across | gefahren, Orakel ([kaefernest.md](slice/kaefernest.md)), autopilot `11_treibsand` |
| 26 | Tar pits (map 103): Wax at (192, 336), Oil at (80, 608) and (320, 832), exit at (976, 970) into the hive | gefahren, Orakel ([kaefernest.md](slice/kaefernest.md)), autopilot `11_treibsand` without the ingredients |
| 27 | The hive: map 22 to (416, 124), map 23 with two bridges outside, up to the exit to the boss at (232, 100) | gefahren, Orakel ([kaefernest.md](slice/kaefernest.md)), autopilot `12_kaefernest` |
| 28 | Thraxx (map 24): three blows at the ribs open them, then hit the heart from inside at (192, 164), going out before they close; after the fourth time they stay open. 750 talons and the Spider's Claw | gefahren, Orakel ([thraxx.md](slice/thraxx.md)), autopilot `13_thraxx` |

## Quellen

- RPGClassics, Secret of Evermore Walkthrough: <http://shrines.rpgclassics.com/snes/soe/walkthrough.shtml> (gelesen am 07.12.2026). Zum Anfang knapp: die Bazooka aus dem bronzenen Behälter, die Guardbots besiegen; danach der südliche Dschungel (Schritte 10 und 11).
- Die Anleitungen auf GameFAQs, Neoseeker und RPGamer lehnten den automatischen Abruf ab (HTTP 403) und sind nicht ausgewertet.
- Alles Genauere (Kartenpixel, Lieder, Reihenfolge der Szenen) stammt aus dem Mesen-Lauf ([slice.md](slice.md)) und aus den Skripten.
