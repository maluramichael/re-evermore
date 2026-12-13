# Restumfang nach dem Slice

Stand 13.12.2026. Gezählt mit `tools/restumfang.py` (Aufruf steht im Kopf der Datei): Start- und Zonenskripte aller 127 Karten samt allem, was sie aufrufen, gegen die Befehle, die das Feld heute ausführt.

## Ergebnis

- 65077 Befehle erreichbar, 136 verschiedene. Davon fehlen 36 an 2119 Stellen.
- 30 von 127 Karten haben keine fehlenden Befehle. 123 Karten sind über Kartenwechsel vom Labor aus erreichbar.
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
- Die Spielreihenfolge ist genähert: Breitensuche über die Kartenwechsel ab Karte 70, „Sprünge“ ist der Abstand dorthin.

## Fehlende Befehle

| Befehl | Name | Stellen | Karten | zuerst auf Karte |
|---|---|---|---|---|
| `$C2` | ?OP_C2 | 699 | 35 | 91 |
| `$AF` | ?CALL_MULTI | 177 | 23 | 70 |
| `$89` | SHOP_ADD | 177 | 18 | 70 |
| `$A1` | CURR_HIDE | 154 | 12 | 70 |
| `$B4` | CALL_MULTI_A24 | 135 | 25 | 70 |
| `$A0` | CURR_SHOW | 98 | 12 | 70 |
| `$9A` | SET_FONT | 75 | 16 | 70 |
| `$62` | ?COPY_DATA | 70 | 7 | 8 |
| `$98` | SWITCH_CHAR | 52 | 16 | 30 |
| `$9F` | CURR_PREP | 49 | 12 | 70 |
| `$0E` | SETBIT_ARG | 43 | 9 | 55 |
| `$1E` | WRITE_ARGb | 42 | 7 | 16 |
| `$AC` | CAST_SPELL_ALIVE | 39 | 12 | 55 |
| `$92` | DAMAGE | 37 | 15 | 55 |
| `$9C` | ?DEC_SCRIPTS | 34 | 10 | 10 |
| `$B2` | CALL_MULTI_R8 | 34 | 14 | 54 |
| `$0B` | IF_MONEY_LT | 33 | 12 | 70 |
| `$B9` | ? | 27 | 3 | 74 |
| `$7D` | TAKE_MONEY | 24 | 9 | 81 |
| `$93` | DAMAGE | 20 | 4 | 72 |
| `$85` | TAKE_MONEY_SUB | 14 | 4 | 10 |
| `$8E` | IF_MONEY_GE_SUB | 13 | 3 | 10 |
| `$0A` | IF_MONEY_GE | 12 | 11 | 70 |
| `$7E` | EXCHANGE_MONEY | 12 | 10 | 70 |
| `$94` | DAMAGE | 10 | 6 | 55 |
| `$4E` | ATTACH_ENT | 9 | 3 | 55 |
| `$9E` | CAST_SPELL | 6 | 3 | 31 |
| `$B0` | CALL_MULTI_G8 | 5 | 8 | 70 |
| `$96` | TP_SCREENS | 5 | 1 | 27 |
| `$B6` | TILE_FLASH | 3 | 10 | 37 |
| `$88` | SHOP_CLEAR | 3 | 18 | 70 |
| `$AB` | ? | 2 | 16 | 70 |
| `$50` | SHOW_TEXT_UNWIN | 2 | 1 | 109 |
| `$BB` | ? | 2 | 1 | 116 |
| `$8F` | IF_MONEY_LT_SUB | 1 | 1 | 12 |
| `$54` | CLEAR_TEXT_VRAM | 1 | 1 | 109 |

## Je Karte, in Spielreihenfolge

| Karte | Sprünge | Befehle | fehlend (Stellen/Arten) | Flüge | Zauber | Alchemie-Schirm | neu hier |
|---|---|---|---|---|---|---|---|
| 70  | 0 | 4120 | 257/13 | 3 | 0 | 3 | `$0A` `$0B` `$7E` `$88` `$89` `$9A` `$9F` `$A0` `$A1` `$AB` `$AF` `$B0` `$B4` |
| 37  | 1 | 2747 | 84/5 | 1 | 0 | 0 | `$B6` |
| 91  | 1 | 1666 | 96/4 | 1 | 0 | 0 | `$C2` |
| 8  | 1 | 2258 | 91/6 | 1 | 0 | 0 | `$62` |
| 17  | 1 | 1976 | 77/4 | 1 | 0 | 0 |  |
| 55  | 1 | 2574 | 105/10 | 1 | 3 | 1 | `$0E` `$4E` `$92` `$94` `$AC` |
| 99  | 1 | 1967 | 65/3 | 1 | 0 | 0 |  |
| 54  | 1 | 1417 | 21/3 | 4 | 0 | 0 | `$B2` |
| 4  | 1 | 1207 | 5/1 | 3 | 0 | 0 |  |
| 58  | 1 | 1338 | 18/3 | 4 | 0 | 0 |  |
| 57  | 1 | 1874 | 25/3 | 4 | 0 | 0 |  |
| 56  | 1 | 1667 | 17/2 | 0 | 0 | 0 |  |
| 25  | 1 | 1542 | 25/2 | 0 | 0 | 0 |  |
| 72  | 1 | 1402 | 31/3 | 0 | 0 | 0 | `$93` |
| 50  | 1 | 1417 | 0/0 | 0 | 0 | 0 |  |
| 3  | 1 | 521 | 65/3 | 1 | 0 | 0 |  |
| 65  | 2 | 1342 | 0/0 | 0 | 0 | 0 |  |
| 38  | 2 | 1158 | 0/0 | 0 | 0 | 2 |  |
| 81  | 2 | 3704 | 280/9 | 0 | 0 | 2 | `$7D` |
| 10  | 2 | 5517 | 263/16 | 0 | 0 | 1 | `$85` `$8E` `$9C` |
| 16  | 2 | 1383 | 26/3 | 0 | 0 | 0 | `$1E` |
| 84  | 2 | 2366 | 308/11 | 0 | 0 | 0 |  |
| 89  | 2 | 2498 | 8/3 | 0 | 0 | 0 |  |
| 76  | 2 | 1240 | 0/0 | 0 | 0 | 0 |  |
| 12  | 2 | 1917 | 180/11 | 0 | 0 | 1 | `$8F` |
| 30  | 2 | 1526 | 1/1 | 0 | 0 | 0 | `$98` |
| 13  | 2 | 1478 | 0/0 | 0 | 0 | 0 |  |
| 64  | 2 | 1239 | 14/4 | 0 | 0 | 0 |  |
| 122  | 2 | 1372 | 0/0 | 0 | 0 | 0 |  |
| 98  | 2 | 1587 | 2/2 | 0 | 0 | 0 |  |
| 102  | 2 | 1257 | 0/0 | 0 | 0 | 0 |  |
| 79  | 2 | 1692 | 107/2 | 0 | 0 | 1 |  |
| 20  | 2 | 2150 | 107/2 | 0 | 0 | 3 |  |
| 92  | 2 | 1691 | 0/0 | 0 | 0 | 0 |  |
| 51  | 2 | 1082 | 0/0 | 0 | 0 | 0 |  |
| 112  | 2 | 1215 | 8/2 | 0 | 0 | 0 |  |
| 15  | 2 | 1214 | 16/2 | 0 | 0 | 2 |  |
| 26  | 2 | 1540 | 131/5 | 0 | 0 | 2 |  |
| 73  | 2 | 1509 | 13/2 | 0 | 0 | 3 |  |
| 68  | 2 | 1298 | 3/2 | 0 | 0 | 0 |  |
| 67  | 2 | 1408 | 0/0 | 0 | 0 | 0 |  |
| 0  | 2 | 1586 | 0/0 | 0 | 0 | 0 |  |
| 71  | 2 | 1506 | 7/2 | 0 | 0 | 0 |  |
| 126  | 2 | 1512 | 2/1 | 0 | 0 | 0 |  |
| 66  | 2 | 1515 | 4/1 | 0 | 0 | 0 |  |
| 74  | 2 | 2289 | 69/10 | 1 | 2 | 0 | `$B9` |
| 60  | 3 | 2114 | 177/9 | 0 | 0 | 2 |  |
| 39  | 3 | 1770 | 12/3 | 0 | 0 | 2 |  |
| 1  | 3 | 1574 | 10/3 | 0 | 0 | 0 |  |
| 28  | 3 | 1683 | 0/0 | 0 | 0 | 0 |  |
| 9  | 3 | 1264 | 8/3 | 0 | 0 | 0 |  |
| 27  | 3 | 2519 | 57/8 | 0 | 0 | 2 | `$96` |
| 103  | 3 | 1524 | 28/1 | 0 | 0 | 0 |  |
| 53  | 3 | 2445 | 280/9 | 0 | 0 | 5 |  |
| 90  | 3 | 1507 | 107/2 | 0 | 0 | 2 |  |
| 105  | 3 | 2132 | 13/4 | 0 | 0 | 0 |  |
| 11  | 3 | 1481 | 11/3 | 0 | 0 | 0 |  |
| 29  | 3 | 1027 | 7/4 | 0 | 0 | 0 |  |
| 14  | 3 | 1100 | 0/0 | 0 | 0 | 0 |  |
| 94  | 3 | 1349 | 21/3 | 0 | 3 | 0 |  |
| 116  | 3 | 1909 | 17/5 | 0 | 0 | 0 | `$BB` |
| 19  | 3 | 1153 | 2/1 | 0 | 0 | 0 |  |
| 121  | 3 | 1283 | 18/2 | 0 | 0 | 2 |  |
| 78  | 3 | 2258 | 72/10 | 0 | 0 | 0 |  |
| 101  | 3 | 1684 | 39/1 | 0 | 0 | 0 |  |
| 46  | 3 | 1620 | 107/2 | 0 | 0 | 2 |  |
| 104  | 3 | 1827 | 1/1 | 0 | 0 | 0 |  |
| 52  | 3 | 1521 | 107/2 | 0 | 0 | 3 |  |
| 111  | 3 | 1682 | 7/2 | 0 | 0 | 0 |  |
| 113  | 3 | 2387 | 112/4 | 0 | 0 | 2 |  |
| 114  | 3 | 1489 | 3/2 | 0 | 0 | 0 |  |
| 120  | 3 | 1567 | 0/0 | 0 | 0 | 0 |  |
| 33  | 3 | 1217 | 0/0 | 0 | 0 | 0 |  |
| 69  | 3 | 1388 | 13/3 | 0 | 8 | 0 |  |
| 59  | 4 | 1615 | 14/1 | 0 | 0 | 0 |  |
| 5  | 4 | 1676 | 14/4 | 0 | 0 | 0 |  |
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
| 48  | 4 | 2177 | 182/9 | 0 | 0 | 0 |  |
| 115  | 4 | 281 | 2/2 | 0 | 0 | 0 |  |
| 119  | 4 | 1919 | 9/4 | 0 | 2 | 0 |  |
| 34  | 4 | 2031 | 107/2 | 0 | 0 | 2 |  |
| 62  | 5 | 1728 | 0/0 | 0 | 0 | 0 |  |
| 6  | 5 | 1741 | 48/3 | 0 | 0 | 0 |  |
| 47  | 5 | 2206 | 120/8 | 0 | 0 | 3 |  |
| 43  | 5 | 1245 | 10/1 | 0 | 0 | 0 |  |
| 24  | 5 | 2046 | 87/8 | 0 | 3 | 0 |  |
| 80  | 5 | 80 | 0/0 | 0 | 0 | 0 |  |
| 118  | 5 | 1311 | 20/1 | 0 | 0 | 0 |  |
| 125  | 5 | 3522 | 288/9 | 0 | 0 | 4 |  |
| 31  | 5 | 1643 | 37/5 | 0 | 4 | 0 | `$9E` |
| 61  | 6 | 1293 | 0/0 | 0 | 0 | 0 |  |
| 63  | 6 | 1799 | 21/5 | 1 | 2 | 0 |  |
| 100  | 6 | 1147 | 0/0 | 0 | 0 | 0 |  |
| 85  | 6 | 2271 | 55/3 | 0 | 2 | 0 |  |
| 86  | 6 | 1515 | 46/2 | 0 | 0 | 0 |  |
| 88  | 6 | 1477 | 9/2 | 0 | 7 | 0 |  |
| 107  | 6 | 1174 | 7/1 | 0 | 0 | 0 |  |
| 41  | 6 | 1607 | 19/1 | 0 | 0 | 0 |  |
| 108  | 6 | 1690 | 0/0 | 0 | 0 | 0 |  |
| 83  | 7 | 1180 | 0/0 | 0 | 0 | 0 |  |
| 87  | 7 | 1756 | 43/4 | 0 | 0 | 0 |  |
| 75  | 7 | 1853 | 51/1 | 0 | 0 | 0 |  |
| 36  | 7 | 1516 | 32/1 | 0 | 0 | 0 |  |
| 35  | 7 | 1259 | 9/1 | 0 | 0 | 0 |  |
| 44  | 7 | 1261 | 4/2 | 0 | 0 | 0 |  |
| 45  | 7 | 1748 | 23/1 | 0 | 0 | 2 |  |
| 42  | 7 | 1367 | 16/5 | 0 | 3 | 0 |  |
| 106  | 8 | 1098 | 0/0 | 0 | 0 | 0 |  |
| 109  | 8 | 1572 | 18/8 | 0 | 3 | 0 | `$50` `$54` |
| 40  | 8 | 1633 | 20/2 | 0 | 0 | 0 |  |
| 2  | - | 84 | 0/0 | 0 | 0 | 0 |  |
| 21  | - | 0 | 0/0 | 0 | 0 | 0 |  |
| 49  | - | 1182 | 0/0 | 0 | 0 | 0 |  |
| 97  | - | 171 | 0/0 | 0 | 0 | 0 |  |
