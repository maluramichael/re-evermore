# Tod

Der Orakellauf stirbt nie. Die Mitschnitte macht `tools/oracle/death_probe.py` (re-evermore) ab einem Prüfpunkt: das Lua-Skript setzt KP im WRAM auf 1, ein Roboter trifft (Karte 70) oder das Skript setzt den Treffer selbst (Dschungel). Ablage `.local/death/<Fall>`, Kommandos im Kopf von `tests/test_death.cpp`.

**Wenn eine Figur auf 0 KP fällt** (Opcode `$4F` der Reaktionsfolge, `$9084AC`):

- Hat die Figur ein Todesskript (`+$68` Bit `$0200`, Adresse `+$66`), läuft nur das Skript, und das Bit ist weg. Auf Karte 70 heilt es den Jungen um 30 (`$1B6C`, Opcode `$95`, `$8FC03A`): der erste Tod im ersten Kampf ist keiner. Im Dschungel (Karte 56, `$17AC`) setzt es Flag `$496`.
- Die Folge ruft `$4F` ein zweites Mal. Ohne Skript (`$9084E4`) folgt der Tod: Wiederbelebung, wenn `+$AC` gesetzt ist (`$919759`), sonst Palette zurück und Zustände weg (`$91BA16`). Der Junge schreibt `$143E` (`$908559`).
- Der Hund bleibt liegen (`$8FD236`: Verhalten `$0A`, Aktion `$1449`) und läuft dem Jungen nach, wenn der weit weg ist, mit den Abständen 13/10/8/4 (enge Räume 4/3/3/1). Er bleibt tot.

**Warning at low HP** (`$8F8A55`, only the boy, only while his HUD box is visible): with at most 50 HP and at most a quarter of the maximum, a counter (`$6E`) runs with every pass. Every 18th pass plays a sound (command `$30` with 0, then `$04` with the word at `$8C87C0`, sound `$3D`). After the fifth the original notes the HP (`$70`) and is silent until they change. The dog has no warning. In the recordings `death/boy` (two sounds) and `fight/ambush` (five, twice).

**Game Over** (`$8EE124`, beginnt mit dem nächsten Durchlauf, `$8EE41F`):

1. HUD, Meldungen und Beben weg, ein Hund ohne eigenen Namen heißt "his dog", die Musik blendet aus.
2. 32 Schritte lang Farben 16 bis 223 nach Schwarz, gerechnet aus einer Kopie des Palettenpuffers (`$7FB400`) zurück in den Puffer. Läufer und Figuren stehen.
3. Nur BG3 und Sprites, Lied `$17`, Junge und Hund liegen, Text `$C50723` "Sadly, ... never came back...".
4. 32 Schritte lang Junge, Hund und HUD-Farben nach Schwarz, dann Warten auf einen Knopf, dann dunkel (`$8EE53B`).
5. Mit Flag `$496`: Flags `$493` bis `$495`, Namenseingabe mit dem alten Namen (`$808C02`), neues Spiel mit Flag `$499`, das gleich wieder im Dschungel beginnt. Sonst Neustart (`$8084C9`): Logo, mit Knopf überspringbar, Titel.

Stirbt erst der Hund und dann der Junge, ist es dasselbe Game Over.

**Ohne sichtbares Bild** (Helligkeit 0 oder abgeschaltet, `$8EE12A`) gibt es kein Game Over: das Original springt gleich in den Neustart (`$8EE120`: `JML $8084C9`), auch mit Flag `$496`. Die Engine geht dann zum Titel. Aus dem Code, in keinem Mitschnitt.

**Wann das Game Over beginnt:** Als Code liest `$143E` nur `$8EE41F` am Anfang eines Durchlaufs (Bytesuche der ROM nach absoluten, indizierten und langen Zugriffen; Zugriffe über Zeiger findet sie nicht). Durchläufe gibt es auch aus Pausen und Knopfwarten der Texte (`$8CA5E2`, `$8CA62C`), ein Siegesskript hält es also nicht auf. Ein im selben Durchlauf angefordertes Ringmenü geht vorher auf (`$8EE4D9` vor `$8EE514`). Beim Beginn macht die Engine es ebenso.

**Offen, Ende mit Neuversuch:** Das Original springt dort nicht, sondern kehrt zurück (`$8EE3EC`: `RTL`). Der Durchlauf läuft zu Ende, ein unterbrochener Text oder ein Skript auch (bei schwarzem Bild, ein wartender Text vermutlich auf einen weiteren Knopf), erst dann verlässt es die Karte (`$8EE518`). Die Engine geht gleich zur Namenseingabe. In keinem Mitschnitt. Der Weg zum Titel hat den Unterschied nicht, `JML $8084C9` verwirft den Stapel.

**Was die Mitschnitte vergleichen:** Junge und Hund je Durchlauf (Lage, Pose, KP, Flags), die Stufen der Blenden, die Musikkommandos, die Dauer des Texts, je zwei Bilder des Game Over und das neue Spiel nach dem Neuversuch (Palettenpuffer, Karte und HUD ohne Sprites). Das Logo nach dem Neustart, die Namenseingabe beim Neuversuch und Tasten während des Game Over sind nur aus dem Code.
