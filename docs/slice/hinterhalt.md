# Der Hinterhalt

Die Orakel-Schritte 134 bis 137 gehen ab Prüfpunkt 133 in den Hinterhalt auf Karte 92: hinein, die Texte mit B weiter, dann ohne Eingaben, bis die Raptoren gewonnen haben (Bild 42134, Karte 81). Die Raptoren hocken dabei minutenlang in den Büschen und springen nur ab und zu heraus; der Junge wird in 13000 Bildern dreimal getroffen. Das ist so im Original. `e2e_ambush_matches_oracle` vergleicht die Prüfpunkte und alle 13082 Durchläufe. Die Mitschnitte entstehen im Ordner `secret-of-evermore-re`:

```
uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/ambush <re-evermore>/.local/oracle-s11 133-raptor-schritte hinterhalt-ende CMB_FROM=28979 CMB_TO=42140 CMB_DUMP=0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,4E89-50A6,6387-66FF,1460-146F
uv run python tools/field/intro_trace.py <re-evermore>/.local/field/trace-ambush <re-evermore>/.local/oracle-s11 hinterhalt-ende 133-raptor-schritte
uv run python <re-evermore>/tools/oracle/search_count.py <re-evermore>/.local/fight/ambush <re-evermore>/.local/oracle-s11 133-raptor-schritte hinterhalt-ende
```

Die Dateien `NN-name__wram.bin` usw. unter `fight/ambush/oracle` gehören dann in Ordner `NN-name/`, `screen.rgb` als `screen.png` daneben (`soe.slice._rgb_to_png`).
