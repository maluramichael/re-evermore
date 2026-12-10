# S5: Vorspann (Podunk 1965) aus den Skripten des Spiels

Fertig, wenn: jedes Bild am Prüfpunkt gleich. Stand in Kurzform in [plan.md](../plan.md).

- In Arbeit: der ganze Vorspann (Karten 49, 2, 50, 3, 70) läuft Takt für Takt gleich dem Mitschnitt (15755 von 15755 Durchläufen mit Figurenfeldern und Tonbefehlen, Steuerblöcke und Laufbefehle in `scene/steering`), geht über `IntroScene::done` mit seiner Übergabe in die Karte (`FieldStage::handed_over`, `tests/test_game.cpp`)
- BG-Seite an allen Prüfpunkten byte-gleich (Zufall der Leerlaufschleife aus dem Mitschnitt, `set_bolt_rng`), E2E-Bild bis 69 gleich außer 55 (Blitz)
- Pflicht sind alle Prüfpunkte, was abweicht steht mit Grund in `kE2eOpen` und `kE2eAllowed` (`tests/test_e2e.cpp`)
- Offen: HUD am Ende des Vorspanns, Takt der E2E-Prüfpunkte im Vorspann und auf Karte 70, Wegsuche der Spur ($8F97C8, $8F9E74)
