# S6: Erste spielbare Karte: laufen, Kamera, Kollision, Hund

Fertig, wenn: Bild gleich, Bewegung gleich bei gleichen Eingaben. Stand in Kurzform in [plan.md](../plan.md).

- In Arbeit: BG-Seite der Karten des Vorspanns und von Karte 70 byte-gleich (Zeichen, Tilemaps, CGRAM, Register, HUD, Kachelanimation und Farbzyklen über 2252 Bilder)
- Spielerfigur ab 72-erste-spielbare-karte: Gehen in acht Richtungen, Anstoßen, Ausweichen an Kanten, Figuren gegen Figuren, Kamera, Knopf- und Trittauslöser, Figurenbild (OAM, Sprite-VRAM), BG1/BG2 und CGRAM in 11 Mesen-Läufen (3074 Bilder, auch Kamera bis zum Kartenrand und Nebenfiguren) Bild für Bild gleich (`tests/test_movement.cpp`)
- Textfenster schließt nach der Übergabe wie im Original (`scene/text_screen`, E2E 73 pixelgleich)
- Karte 70 läuft Takt für Takt gegen die Durchläufe des Originals (Uhr in `tests/test_e2e.cpp`, 94 von 94 Durchläufen mit Figur und Kamera gleich, E2E 74 pixelgleich und Pflicht, Kamera-Totzone vom Lader `$90:8ECB`)
- Der Knopfauslöser des Behälters (Skript `$0AA4`) wird auch nach der Übergabe im selben Bild erkannt (Listen, Versatz und Tastenbelegung setzt jetzt der Lader bzw. der Spielstart)
- Die Auslöser starten ihre Skripte (`$8CD241`), das Behälterskript `$9CC913` läuft samt Meldung "Received Bazooka", Klappen, Lauf des Jungen über die gesuchte Spur (`$6C`, `world/path`, `scene/trail`) und Robotern bis zum Kampfbeginn: E2E 75 bis 78 pixelgleich und Pflicht, 802 von 802 Durchläufen mit Figur und Kamera gleich (mit dem Zufall des Originals als Prüfnaht)
- Der Hund heißt wie im Original und folgt im Dschungel (`tests/test_movement.cpp`, `tools/field/dog_capture.py`: 1130 Durchläufe Schritt für Schritt gleich, für sich 568, danach weicht die Wegsuche zum Schnüffelpunkt ab: wie oft und mit welchem Zufall das Original sie je Bild laufen lässt, hängt an seiner Leerlaufzeit (`$8F97C8`), die Engine macht je Durchlauf eine feste Runde)
- Den Schnüffelpunkt `$1455` setzt die Engine selbst (`$8FDC7A`, im Hundetest mit dem Original verglichen)
- Offen: Rennen und Angriff, Kampfzweige des Hundes (`$8FD97B`-`$8FDBD4`)
