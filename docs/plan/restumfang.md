# Restumfang nach dem Slice

Stand 13.12.2026. Gezählt mit `tools/restumfang.py` (Aufruf steht im Kopf der Datei): Start- und Zonenskripte aller 127 Karten samt allem, was sie aufrufen, gegen die Befehle, die das Feld heute ausführt.

## Ergebnis

- 65077 Befehle erreichbar, 136 verschiedene. Davon fehlen 36 an 2119 Stellen.
- 30 von 127 Karten haben keine fehlenden Befehle. 125 Karten sind vom gebauten Abschnitt aus über Kartenwechsel erreichbar.
- `$C2` allein hat 699 Stellen und ist noch nicht entschlüsselt.
- Flüge (`$99`): acht Arten in zehn Aufrufen fehlen (1, 2, 5, 11, 20, 21, 22, 23). Nur Art 4 (Rettungskapsel) ist gebaut.
- Alchemie: `CAST_SPELL` fehlt (45 Stellen). Alchemy Setup (`$63`) ist gebaut, die Alchemie-Seite des Ringmenüs und das Anwenden von Formeln und Gegenständen fehlen.

## Schätzung in Arbeitsschritten

Ein Schritt ist eine Karte in Ticketgröße: bauen und gegen das Orakel prüfen. Die Zahlen sind geschätzt, nicht gemessen.

| Block | Inhalt | Schritte |
|---|---|---|
| Unbekannte Befehle | `$C2`, `$62`, `$9C`, `$B9`, `$AB`, `$BB` entschlüsseln und bauen | 6 |
| Übrige Befehle | Aufrufe mit Argumenten (`$AF`, `$B0`, `$B2`, `$B4`), Schrift, Figurenwechsel, Flags, Bildeffekte | 4 |
| Geld und Läden | Abfragen, Abbuchen, Wechseln, Anzeige, Ladenmenü | 5 |
| Alchemie und Schaden | Zauber, Schadensbefehle, Zutaten, Formeln, Menüseite | 12 |
| Flüge | acht Arten | 10 |
| Gegner und Bosse | Verhalten je Gegnerart, Bosskämpfe | 30 und mehr |
| Durchspielen | Karte für Karte gegen das Orakel, Varianten vorhandener Befehle | 25 und mehr |
| Summe | | rund 90, nach oben offen |

## Was die Zählung nicht sieht

- Varianten eines vorhandenen Befehls, die mit Meldung abbrechen. Sie zeigen sich erst beim Laufen der Karte.
- Gegnerverhalten, Bosse und Menüs, die im Programmcode des Originals stecken und nicht im Skript.
- Skripte, die nur der Programmcode startet (etwa Gegenstände).
- 17 Skripte (je Karte gezählt) zerlegt das Werkzeug nicht sauber bis zum Ende, dort kann etwas fehlen.
- Die Reihenfolge: zuerst der gebaute Abschnitt (Karten 49, 2, 50, 3, 70, 56, 92, 81, 37, nach den Prüfpunkten und den Routen `tests/playthrough/`), danach genähert per Breitensuche über die Kartenwechsel ab dem Dorf. „Abstand“ zählt die Wechsel von dort.
- Karten des Abschnitts zeigen fehlende Befehle, obwohl er läuft (Karte 70 etwa 13 Arten): sie liegen in Zweigen und gemeinsamen Skripten, die der Abschnitt nicht erreicht.
- Gemeinsame Skripte zählen bei jeder Karte mit, die sie aufruft. Die Zeilen je Karte überlappen sich, nur die obere Tabelle zählt jede Stelle einmal.

## Fehlende Befehle

| Befehl | Name | Stellen | Karten | zuerst auf Karte |
|---|---|---|---|---|
| `$C2` | ?OP_C2 | 699 | 35 | 91 |
| `$AF` | ?CALL_MULTI | 177 | 23 | 70 |
| `$89` | SHOP_ADD | 177 | 18 | 70 |
| `$A1` | CURR_HIDE | 154 | 12 | 70 |
| `$B4` | CALL_MULTI_A24 | 135 | 25 | 70 |
| `$A0` | CURR_SHOW | 98 | 12 | 70 |
| `$9A` | SET_FONT | 75 | 16 | 3 |
| `$62` | ?COPY_DATA | 70 | 7 | 8 |
| `$98` | SWITCH_CHAR | 52 | 16 | 1 |
| `$9F` | CURR_PREP | 49 | 12 | 70 |
| `$0E` | SETBIT_ARG | 43 | 9 | 55 |
| `$1E` | WRITE_ARGb | 42 | 7 | 16 |
| `$AC` | CAST_SPELL_ALIVE | 39 | 12 | 55 |
| `$92` | DAMAGE | 37 | 15 | 55 |
| `$9C` | ?DEC_SCRIPTS | 34 | 10 | 1 |
| `$B2` | CALL_MULTI_R8 | 34 | 14 | 54 |
| `$0B` | IF_MONEY_LT | 33 | 12 | 70 |
| `$B9` | ? | 27 | 3 | 29 |
| `$7D` | TAKE_MONEY | 24 | 9 | 81 |
| `$93` | DAMAGE | 20 | 4 | 1 |
| `$85` | TAKE_MONEY_SUB | 14 | 4 | 10 |
| `$8E` | IF_MONEY_GE_SUB | 13 | 3 | 10 |
| `$0A` | IF_MONEY_GE | 12 | 11 | 70 |
| `$7E` | EXCHANGE_MONEY | 12 | 10 | 70 |
| `$94` | DAMAGE | 10 | 6 | 55 |
| `$4E` | ATTACH_ENT | 9 | 3 | 55 |
| `$9E` | CAST_SPELL | 6 | 3 | 85 |
| `$B0` | CALL_MULTI_G8 | 5 | 8 | 3 |
| `$96` | TP_SCREENS | 5 | 1 | 27 |
| `$B6` | TILE_FLASH | 3 | 10 | 37 |
| `$88` | SHOP_CLEAR | 3 | 18 | 70 |
| `$AB` | ? | 2 | 16 | 3 |
| `$50` | SHOW_TEXT_UNWIN | 2 | 1 | 109 |
| `$BB` | ? | 2 | 1 | 116 |
| `$8F` | IF_MONEY_LT_SUB | 1 | 1 | 12 |
| `$54` | CLEAR_TEXT_VRAM | 1 | 1 | 109 |

## Je Karte, in Spielreihenfolge

| Karte | Abstand | Befehle | fehlend (Stellen/Arten) | Flüge | Zauber | Alchemie-Schirm | neu hier |
|---|---|---|---|---|---|---|---|
| 49  | 0 | 1182 | 0/0 | 0 | 0 | 0 |  |
| 2  | 0 | 84 | 0/0 | 0 | 0 | 0 |  |
| 50  | 0 | 1417 | 0/0 | 0 | 0 | 0 |  |
| 3  | 0 | 521 | 65/3 | 1 | 0 | 0 | `$9A` `$AB` `$B0` |
| 70  | 0 | 4120 | 257/13 | 3 | 0 | 3 | `$0A` `$0B` `$7E` `$88` `$89` `$9F` `$A0` `$A1` `$AF` `$B4` |
| 56  | 0 | 1667 | 17/2 | 0 | 0 | 0 |  |
| 92  | 0 | 1691 | 0/0 | 0 | 0 | 0 |  |
| 81  | 0 | 3704 | 280/9 | 0 | 0 | 2 | `$7D` |
| 37  | 0 | 2747 | 84/5 | 1 | 0 | 0 | `$B6` |
| 91  | 1 | 1666 | 96/4 | 1 | 0 | 0 | `$C2` |
| 8  | 1 | 2258 | 91/6 | 1 | 0 | 0 | `$62` |
| 17  | 1 | 1976 | 77/4 | 1 | 0 | 0 |  |
| 55  | 1 | 2574 | 105/10 | 1 | 3 | 1 | `$0E` `$4E` `$92` `$94` `$AC` |
| 99  | 1 | 1967 | 65/3 | 1 | 0 | 0 |  |
| 65  | 1 | 1342 | 0/0 | 0 | 0 | 0 |  |
| 38  | 1 | 1158 | 0/0 | 0 | 0 | 2 |  |
| 54  | 1 | 1417 | 21/3 | 4 | 0 | 0 | `$B2` |
| 1  | 1 | 1574 | 10/3 | 0 | 0 | 0 | `$93` `$98` `$9C` |
| 10  | 1 | 5517 | 263/16 | 0 | 0 | 1 | `$85` `$8E` |
| 25  | 1 | 1542 | 25/2 | 0 | 0 | 0 |  |
| 16  | 1 | 1383 | 26/3 | 0 | 0 | 0 | `$1E` |
| 84  | 1 | 2366 | 308/11 | 0 | 0 | 0 |  |
| 51  | 1 | 1082 | 0/0 | 0 | 0 | 0 |  |
| 89  | 2 | 2498 | 8/3 | 0 | 0 | 0 |  |
| 76  | 2 | 1240 | 0/0 | 0 | 0 | 0 |  |
| 12  | 2 | 1917 | 180/11 | 0 | 0 | 1 | `$8F` |
| 58  | 2 | 1338 | 18/3 | 4 | 0 | 0 |  |
| 30  | 2 | 1526 | 1/1 | 0 | 0 | 0 |  |
| 13  | 2 | 1478 | 0/0 | 0 | 0 | 0 |  |
| 57  | 2 | 1874 | 25/3 | 4 | 0 | 0 |  |
| 64  | 2 | 1239 | 14/4 | 0 | 0 | 0 |  |
| 122  | 2 | 1372 | 0/0 | 0 | 0 | 0 |  |
| 98  | 2 | 1587 | 2/2 | 0 | 0 | 0 |  |
| 60  | 2 | 2114 | 177/9 | 0 | 0 | 2 |  |
| 39  | 2 | 1770 | 12/3 | 0 | 0 | 2 |  |
| 4  | 2 | 1207 | 5/1 | 3 | 0 | 0 |  |
| 102  | 2 | 1257 | 0/0 | 0 | 0 | 0 |  |
| 101  | 2 | 1684 | 39/1 | 0 | 0 | 0 |  |
| 28  | 2 | 1683 | 0/0 | 0 | 0 | 0 |  |
| 9  | 2 | 1264 | 8/3 | 0 | 0 | 0 |  |
| 27  | 2 | 2519 | 57/8 | 0 | 0 | 2 | `$96` |
| 112  | 2 | 1215 | 8/2 | 0 | 0 | 0 |  |
| 15  | 2 | 1214 | 16/2 | 0 | 0 | 2 |  |
| 26  | 2 | 1540 | 131/5 | 0 | 0 | 2 |  |
| 20  | 2 | 2150 | 107/2 | 0 | 0 | 3 |  |
| 72  | 2 | 1402 | 31/3 | 0 | 0 | 0 |  |
| 52  | 2 | 1521 | 107/2 | 0 | 0 | 3 |  |
| 103  | 3 | 1524 | 28/1 | 0 | 0 | 0 |  |
| 53  | 3 | 2445 | 280/9 | 0 | 0 | 5 |  |
| 90  | 3 | 1507 | 107/2 | 0 | 0 | 2 |  |
| 105  | 3 | 2132 | 13/4 | 0 | 0 | 0 |  |
| 11  | 3 | 1481 | 11/3 | 0 | 0 | 0 |  |
| 29  | 3 | 1027 | 7/4 | 0 | 0 | 0 | `$B9` |
| 14  | 3 | 1100 | 0/0 | 0 | 0 | 0 |  |
| 94  | 3 | 1349 | 21/3 | 0 | 3 | 0 |  |
| 116  | 3 | 1909 | 17/5 | 0 | 0 | 0 | `$BB` |
| 19  | 3 | 1153 | 2/1 | 0 | 0 | 0 |  |
| 74  | 3 | 2289 | 69/10 | 1 | 2 | 0 |  |
| 121  | 3 | 1283 | 18/2 | 0 | 0 | 2 |  |
| 78  | 3 | 2258 | 72/10 | 0 | 0 | 0 |  |
| 59  | 3 | 1615 | 14/1 | 0 | 0 | 0 |  |
| 79  | 3 | 1692 | 107/2 | 0 | 0 | 1 |  |
| 5  | 3 | 1676 | 14/4 | 0 | 0 | 0 |  |
| 111  | 3 | 1682 | 7/2 | 0 | 0 | 0 |  |
| 113  | 3 | 2387 | 112/4 | 0 | 0 | 2 |  |
| 114  | 3 | 1489 | 3/2 | 0 | 0 | 0 |  |
| 120  | 3 | 1567 | 0/0 | 0 | 0 | 0 |  |
| 33  | 3 | 1217 | 0/0 | 0 | 0 | 0 |  |
| 73  | 3 | 1509 | 13/2 | 0 | 0 | 3 |  |
| 68  | 3 | 1298 | 3/2 | 0 | 0 | 0 |  |
| 67  | 3 | 1408 | 0/0 | 0 | 0 | 0 |  |
| 0  | 3 | 1586 | 0/0 | 0 | 0 | 0 |  |
| 71  | 3 | 1506 | 7/2 | 0 | 0 | 0 |  |
| 126  | 3 | 1512 | 2/1 | 0 | 0 | 0 |  |
| 66  | 3 | 1515 | 4/1 | 0 | 0 | 0 |  |
| 22  | 4 | 1830 | 58/5 | 0 | 0 | 0 |  |
| 23  | 4 | 1263 | 11/1 | 0 | 0 | 0 |  |
| 7  | 4 | 1370 | 0/0 | 0 | 0 | 0 |  |
| 82  | 4 | 1732 | 107/2 | 0 | 0 | 2 |  |
| 77  | 4 | 351 | 1/1 | 0 | 0 | 1 |  |
| 93  | 4 | 1147 | 11/1 | 0 | 0 | 0 |  |
| 96  | 4 | 1119 | 0/0 | 0 | 0 | 0 |  |
| 95  | 4 | 1138 | 35/2 | 0 | 0 | 0 |  |
| 117  | 4 | 1077 | 0/0 | 0 | 0 | 0 |  |
| 18  | 4 | 1360 | 44/2 | 0 | 0 | 0 |  |
| 123  | 4 | 2195 | 121/8 | 0 | 0 | 0 |  |
| 32  | 4 | 1405 | 9/5 | 0 | 3 | 0 |  |
| 110  | 4 | 1513 | 8/2 | 0 | 0 | 0 |  |
| 124  | 4 | 1487 | 0/0 | 0 | 0 | 0 |  |
| 62  | 4 | 1728 | 0/0 | 0 | 0 | 0 |  |
| 46  | 4 | 1620 | 107/2 | 0 | 0 | 2 |  |
| 104  | 4 | 1827 | 1/1 | 0 | 0 | 0 |  |
| 6  | 4 | 1741 | 48/3 | 0 | 0 | 0 |  |
| 47  | 4 | 2206 | 120/8 | 0 | 0 | 3 |  |
| 43  | 4 | 1245 | 10/1 | 0 | 0 | 0 |  |
| 115  | 4 | 281 | 2/2 | 0 | 0 | 0 |  |
| 119  | 4 | 1919 | 9/4 | 0 | 2 | 0 |  |
| 34  | 4 | 2031 | 107/2 | 0 | 0 | 2 |  |
| 69  | 4 | 1388 | 13/3 | 0 | 8 | 0 |  |
| 24  | 5 | 2046 | 87/8 | 0 | 3 | 0 |  |
| 80  | 5 | 80 | 0/0 | 0 | 0 | 0 |  |
| 118  | 5 | 1311 | 20/1 | 0 | 0 | 0 |  |
| 125  | 5 | 3522 | 288/9 | 0 | 0 | 4 |  |
| 61  | 5 | 1293 | 0/0 | 0 | 0 | 0 |  |
| 63  | 5 | 1799 | 21/5 | 1 | 2 | 0 |  |
| 48  | 5 | 2177 | 182/9 | 0 | 0 | 0 |  |
| 100  | 5 | 1147 | 0/0 | 0 | 0 | 0 |  |
| 85  | 5 | 2271 | 55/3 | 0 | 2 | 0 | `$9E` |
| 86  | 5 | 1515 | 46/2 | 0 | 0 | 0 |  |
| 88  | 5 | 1477 | 9/2 | 0 | 7 | 0 |  |
| 107  | 5 | 1174 | 7/1 | 0 | 0 | 0 |  |
| 41  | 5 | 1607 | 19/1 | 0 | 0 | 0 |  |
| 31  | 5 | 1643 | 37/5 | 0 | 4 | 0 |  |
| 108  | 6 | 1690 | 0/0 | 0 | 0 | 0 |  |
| 83  | 6 | 1180 | 0/0 | 0 | 0 | 0 |  |
| 87  | 6 | 1756 | 43/4 | 0 | 0 | 0 |  |
| 75  | 6 | 1853 | 51/1 | 0 | 0 | 0 |  |
| 36  | 6 | 1516 | 32/1 | 0 | 0 | 0 |  |
| 35  | 6 | 1259 | 9/1 | 0 | 0 | 0 |  |
| 44  | 6 | 1261 | 4/2 | 0 | 0 | 0 |  |
| 45  | 6 | 1748 | 23/1 | 0 | 0 | 2 |  |
| 42  | 6 | 1367 | 16/5 | 0 | 3 | 0 |  |
| 106  | 7 | 1098 | 0/0 | 0 | 0 | 0 |  |
| 109  | 7 | 1572 | 18/8 | 0 | 3 | 0 | `$50` `$54` |
| 40  | 7 | 1633 | 20/2 | 0 | 0 | 0 |  |
| 21  | - | 0 | 0/0 | 0 | 0 | 0 |  |
| 97  | - | 171 | 0/0 | 0 | 0 | 0 |  |
