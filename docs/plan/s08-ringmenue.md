# S8: Ringmenü mit allen Menüpunkten

Fertig, wenn: jedes Menübild gleich. Stand in Kurzform in [plan.md](../plan.md).

- In Arbeit: Ringe, Zielwahl (`scene/field_target`) und die Seiten Player Status, Weapon Skill, Window Prefs und Control Prefs samt Rückweg aufs Feld (`scene/field_page`, `page_*`, `MapSnes::return_from_menu`)
- E2E 79 bis 92 pixelgleich und Pflicht, VRAM, CGRAM und OAM gleich bis auf die benannten Reste (`kE2eAllowed`: Zeichen der Titelkarte und Sprite-Plätze aus den Blitzen des Vorspanns, alle unsichtbar)
- Das Feld nach der ersten Seite Byte für Byte wie das Original (`tests/test_ring_field.cpp`)
- Die Seite des Hundes (`$8DA7B9`, R auf Player Status und zurück) ist gebaut und gleich (`e2e_ring_dog_page_matches_oracle`, Mitschnitt `ring-dog`)
- Die Seite Action (`$8D8274`) ist gebaut und im Bild gleich (`e2e_ring_action_page_matches_oracle`, Mitschnitt `ring-action`; die Tasten darauf sind nur aus der Beschreibung)
- Control Prefs mit Select (Stereo und Mono, `$8D9E64`, `e2e_ring_stereo_page_matches_oracle`: Stereo und Mono gleich, das Zurückschalten nur gezeigt)
- Offen, kommen im Spiel erst nach dem Slice: Alchemie-Seite (`$8DC0BE`), Gegenstände und Formeln anwenden (`$8EA777`, `$8EA873`)
- Die Tasten auf den Seiten und in der Zielwahl sind aus dem Code, nicht gemessen
