# Prüfpunkte

Die Tabelle hat 166 Prüfpunkte: 1 bis 123 aus dem Lauf vom 06.12.2026 (Runde 2) vom Einschalten bis zu den ersten Schritten im Dschungel (Frame 27328, gut 9 Minuten Spielzeit), 124 bis 133 aus einem späteren Lauf bis vor den Hinterhalt auf Karte 92, 153 bis 185 aus einem Lauf ab Prüfpunkt 152 durch das Dorf ([dorf.md](dorf.md)). Die Prüfpunkte 134 bis 152 stehen nicht in der Tabelle ([hinterhalt.md](hinterhalt.md), [speichern-laden.md](speichern-laden.md)). Die Namen der Szenen stammen aus dem Lauf: Texte stehen so, wie sie im Bild zu lesen sind. "Karte" ist `$0ADB`, "Lied" `$0E4D`, "BG-Modus" die unteren 3 Bit von `$2105` am Bildanfang. Frame-Angaben gelten für genau diese Eingaben.

Prüfpunkte am besten über den Namen ansprechen: die Nummern verschieben sich, sobald ein Prüfpunkt eingefügt wird (in Runde 2 haben sich nur die Nummern ab 74 und die Namen `vorspann-podunk-totale`, `vorspann-blitz`, `vorspann-30-jahre`, `vorspann-eingang-offen`, `vorspann-teleport-blitz`, `vorspann-ankunft` geändert; Frames bis Prüfpunkt 73 sind gleich geblieben). Die Namen sind ASCII-Bezeichner für Ordner und vermeiden deshalb Wörter mit Umlaut oder ß. Ab 100 sind die Nummern dreistellig; `soe.slice` sortiert numerisch.

| Prüfpunkt | Frame | seit vorigem | Karte | Lied | BG-Modus | INIDISP | Inhalt |
|---|---|---|---|---|---|---|---|
| `01-squaresoft-einblenden-1` | 68 |  | 0 | 0 | 1 | `0F` | Squaresoft-Logo, erster Frame der Paletten-Einblendung |
| `02-squaresoft-einblenden-mitte` | 104 | 36 | 0 | 0 | 1 | `0F` | Logo halb eingeblendet |
| `03-squaresoft-voll` | 144 | 40 | 0 | 0 | 1 | `0F` | Logo voll (Palettenmaximum) |
| `04-squaresoft-ausblenden-mitte` | 218 | 74 | 0 | 0 | 1 | `0F` | Logo halb ausgeblendet |
| `05-squaresoft-schwarz` | 298 | 80 | 0 | 0 | 1 | `0F` | Palette wieder schwarz |
| `06-titel-einblenden-1` | 507 | 209 | 97 | 1 | 1 | `01` | Titelszene Karte 97, Helligkeit 1 |
| `07-titel-einblenden-mitte` | 514 | 7 | 97 | 1 | 1 | `08` | Helligkeit 8 |
| `08-titel-schwenk-start` | 521 | 7 | 97 | 1 | 1 | `0F` | volle Helligkeit, Kamera fährt nach oben |
| `09-titel-schwenk-mitte` | 1281 | 760 | 97 | 1 | 1 | `0F` | Kamera auf halbem Weg (cam_y 264) |
| `10-titel-schwenk-ende` | 1545 | 264 | 97 | 1 | 1 | `0F` | Kamera oben (cam_y 0) |
| `11-titel-blitz-1` | 1635 | 90 | 97 | 1 | 1 | `0F` | Skript $93E42B: Blitz und Logo-Sprites beginnen |
| `12-titel-blitz-mitte` | 1676 | 41 | 97 | 1 | 1 | `0F` | Blitz zeichnet den Schriftzug (Anker + 40) |
| `13-titel-logo` | 1795 | 119 | 97 | 1 | 1 | `0F` | Schriftzug SECRET of EVERMORE fertig |
| `14-titel-copyright` | 1884 | 89 | 97 | 1 | 1 | `0F` | Copyright-Zeilen sichtbar |
| `15-titel-copyright-weg` | 2033 | 149 | 97 | 1 | 1 | `0F` | Copyright-Zeilen verschwinden |
| `16-titel-press-start` | 2121 | 88 | 97 | 1 | 1 | `0F` | "Press START", Skript wartet auf START |
| `17-titel-ausblenden-mitte` | 2163 | 42 | 97 | 1 | 1 | `08` | nach START, Helligkeit 8 |
| `18-name-junge-einblenden-1` | 2273 | 110 | 97 | 22 | 4 | `01` | Namenseingabe (BG-Modus 4), Helligkeit 1, Lied 22 |
| `19-name-junge` | 2287 | 14 | 97 | 22 | 4 | `0F` | Namenseingabe leer, Cursor auf Ok |
| `20-name-junge-eingegeben` | 2598 | 311 | 97 | 22 | 4 | `0F` | Name "Boy" eingegeben |
| `21-vorspann-podunk-usa` | 2934 | 336 | 49 | 29 | 1 | `0F` | Text "Podunk, U.S.A." |
| `22-vorspann-herbst-1965` | 3228 | 294 | 49 | 29 | 1 | `0F` | Text "Fall, 1965" |
| `23-vorspann-podunk-einblenden` | 3407 | 179 | 49 | 29 | 1 | `07` | Straße in Podunk (Sepia) blendet ein |
| `24-vorspann-podunk-totale` | 3432 | 25 | 49 | 29 | 1 | `0F` | Straße, volle Helligkeit |
| `25-vorspann-podunk-schwenk` | 4065 | 633 | 49 | 29 | 1 | `0F` | Kamera fährt nach rechts zum Kino |
| `26-vorspann-experiment` | 5041 | 976 | 49 | 29 | 1 | `0F` | Text "An experiment is about to conclude..." |
| `27-vorspann-villa-schwenk` | 5271 | 230 | 2 | 29 | 1 | `0F` | Villa (Karte 2), Kamera fährt nach oben |
| `28-vorspann-villa-schwenk-mitte` | 5772 | 501 | 2 | 29 | 1 | `0F` | Villa, Anker + 500 Frames |
| `29-vorspann-professor-rede` | 6670 | 898 | 2 | 29 | 1 | `0F` | "My friends, prepare to be a part of history!" |
| `30-vorspann-professor-knopf` | 6963 | 293 | 2 | 29 | 1 | `0F` | "With a twist of a knob here... and a flip of a switch there..." |
| `31-vorspann-professor-panne` | 7174 | 211 | 2 | 29 | 1 | `0F` | "Wait a minute... that's not right." |
| `32-vorspann-explosion` | 7305 | 131 | 2 | 40 | 1 | `0F` | Lied 40 beginnt |
| `33-vorspann-blitz` | 7452 | 147 | 2 | 40 | 1 | `0F` | weißer Blitz |
| `34-vorspann-30-jahre` | 7700 | 248 | 2 | 40 | 1 | `0F` | Text "Thirty years later..." |
| `35-vorspann-kino-einblenden` | 7902 | 202 | 50 | 38 | 1 | `0F` | Kino Bijou (Karte 50) blendet ein |
| `36-vorspann-kino` | 8051 | 149 | 50 | 38 | 1 | `0F` | Kino, volle Helligkeit |
| `37-vorspann-kino-klassiker` | 8247 | 196 | 50 | 38 | 1 | `0F` | "What a classic!" |
| `38-vorspann-kino-lieblingsszene` | 8469 | 222 | 50 | 38 | 1 | `0F` | "My favorite part is the battle of the slime beast in the toxic swamp." |
| `39-vorspann-kino-gartenschlauch` | 8688 | 219 | 50 | 38 | 1 | `0F` | "...a bunch of old tires and a garden hose." |
| `40-vorspann-wohin-kumpel` | 9006 | 318 | 50 | 38 | 1 | `0F` | "Where are you going, buddy? That's not the way home!" |
| `41-vorspann-hund-jagt-katze` | 9104 | 98 | 50 | 38 | 1 | `0F` | Kamera folgt dem Hund |
| `42-vorspann-warte-auf-mich` | 9222 | 118 | 50 | 38 | 1 | `0F` | "Wait for me!" vor Doughead Software |
| `43-vorspann-villa-garten` | 9399 | 177 | 3 | 38 | 1 | `0F` | Villengarten (Karte 3) |
| `44-vorspann-wo-ist-er-hin` | 9699 | 300 | 3 | 38 | 1 | `0F` | "Now, where did he go?" |
| `45-vorspann-eingang-offen` | 10165 | 466 | 3 | 38 | 1 | `0F` | "Hmmm... the door is open." |
| `46-vorspann-mal-nachsehen` | 10370 | 205 | 3 | 38 | 1 | `0F` | "I'd better take a look inside." |
| `47-vorspann-da-bist-du` | 10748 | 378 | 3 | 38 | 1 | `0F` | "There you are! You know, I think that cat is long gone!" |
| `48-vorspann-wohin-gehst-du` | 10919 | 171 | 3 | 38 | 1 | `0F` | "Hey! Where are you going?" |
| `49-vorspann-mumie` | 11742 | 823 | 3 | 38 | 1 | `0F` | "Hey! Look! A mummy... a chainsaw... and a balloon animal!" |
| `50-vorspann-wandpaneel` | 12027 | 285 | 3 | 38 | 1 | `0F` | "Hmmm... this wall panel is kind of loose..." |
| `51-vorspann-geheimeingang` | 12289 | 262 | 3 | 38 | 1 | `0F` | "Wow! I think we've found some sort of secret entrance!" |
| `52-vorspann-labor` | 12794 | 505 | 70 | 23 | 1 | `0F` | Labor (Karte 70), Lied 23 |
| `53-vorspann-plasma-antrieb` | 13302 | 508 | 70 | 23 | 1 | `0F` | "This looks like the P25 Plasma Drive in 'When Consonants Collide.'" |
| `54-vorspann-ob-er-geht` | 13493 | 191 | 70 | 23 | 1 | `0F` | "I wonder if it works!" |
| `55-vorspann-raus-hier` | 14243 | 750 | 70 | 23 | 1 | `0F` | "We should get out of here before something goes terribly wrong!" |
| `56-vorspann-teleport` | 14989 | 746 | 70 | 40 | 1 | `0F` | Lied 40, die Maschine springt an |
| `57-vorspann-teleport-blitz` | 15130 | 141 | 70 | 40 | 1 | `0F` | weißer Blitz |
| `58-vorspann-ankunft` | 15265 | 135 | 70 | 29 | 1 | `0F` | Lied 29, Bild noch weiß |
| `59-vorspann-was-haben-wir-hier` | 15738 | 473 | 70 | 29 | 1 | `0F` | Omnitopia: "What have we here?" |
| `60-vorspann-eindringling` | 15965 | 227 | 70 | 29 | 1 | `0F` | "What have we here? An intruder, I fear!" |
| `61-vorspann-wer-bist-du` | 16533 | 568 | 70 | 29 | 1 | `0F` | "Who... who are you?" |
| `62-vorspann-nicht-wichtig` | 16894 | 361 | 70 | 29 | 1 | `0F` | "That's not important! We've got to get you out of here." |
| `63-vorspann-roboter-einmischen` | 17221 | 327 | 70 | 29 | 1 | `0F` | "We can't have you meddling with the Professor's experiments." |
| `64-vorspann-komm-mit` | 17314 | 93 | 70 | 29 | 1 | `0F` | "Come along." |
| `65-vorspann-carltron` | 17793 | 479 | 70 | 29 | 1 | `0F` | "Who's that, Carltron? Do we have a visitor?" |
| `66-vorspann-niemand` | 17998 | 205 | 70 | 29 | 1 | `0F` | "It's no one... no one at all." |
| `67-vorspann-weiterarbeiten` | 18167 | 169 | 70 | 29 | 1 | `0F` | "Continue with your work, Professor." |
| `68-vorspann-nach-ihnen` | 18523 | 356 | 70 | 29 | 1 | `0F` | "After you." |
| `69-vorspann-korridor` | 18881 | 358 | 70 | 29 | 1 | `0F` | Kamera fährt den Gang hoch, HUD mit 30/30 sichtbar |
| `70-vorspann-allein` | 18964 | 83 | 70 | 23 | 1 | `0F` | Lied 23, der Junge allein |
| `71-vorspann-und-jetzt` | 19171 | 207 | 70 | 23 | 1 | `0F` | "Now what?" |
| `72-erste-spielbare-karte` | 19182 | 11 | 70 | 23 | 1 | `0F` | Skript zu Ende, Spieler hat die Kontrolle (Textbox noch sichtbar) |
| `73-erste-spielbare-karte-ruhe` | 19233 | 51 | 70 | 23 | 1 | `0F` | 50 Frames ohne Eingabe, Textbox weg |
| `74-bazooka-kugel` | 19273 | 40 | 70 | 23 | 1 | `0F` | Junge neben dem Behälter rechts der Plattform |
| `75-bazooka-erhalten` | 19471 | 198 | 70 | 61 | 1 | `0F` | "Received Bazooka", Lied 61 |
| `76-kampf-musik` | 19739 | 268 | 70 | 45 | 1 | `0F` | Lied 45, die Bodenklappen gehen auf |
| `77-kampf-roboter-erscheinen` | 19909 | 170 | 70 | 45 | 1 | `0F` | zwei Guardbots aus den Klappen, "This does not look good!" |
| `78-kampf-beginn` | 20155 | 246 | 70 | 45 | 1 | `0F` | Skript zu Ende, Kampf beginnt (Roboter in den Monster-Slots 2 und 3) |
| `79-ring-player-status` | 20203 | 48 | 70 | 45 | 1 | `0F` | Ringmenü (Y), Statusring, Eintrag Player Status |
| `80-ring-seite-player-status` | 20267 | 64 | 70 | 45 | 4 | `0F` | Seite "Boy's Stats" (BG-Modus 4) |
| `81-ring-weapon-skill` | 20396 | 129 | 70 | 45 | 1 | `0F` | Eintrag Weapon Skill |
| `82-ring-seite-weapon-skill-swords` | 20452 | 56 | 70 | 45 | 4 | `0F` | Seite Weapon Skill: Swords |
| `83-ring-seite-weapon-skill-axes` | 20493 | 41 | 70 | 45 | 4 | `0F` | Seite Weapon Skill: Axes (R) |
| `84-ring-seite-weapon-skill-spears` | 20534 | 41 | 70 | 45 | 4 | `0F` | Seite Weapon Skill: Spears (R) |
| `85-ring-targeting` | 20662 | 128 | 70 | 45 | 1 | `0F` | Eintrag Targeting |
| `86-ring-seite-targeting` | 20684 | 22 | 70 | 45 | 1 | `0F` | Zielwahl auf einem Guardbot |
| `87-ring-window-edit` | 20792 | 108 | 70 | 45 | 1 | `0F` | Eintrag Window Edit |
| `88-ring-seite-window-edit` | 20852 | 60 | 70 | 45 | 4 | `0F` | Seite "Window Prefs" |
| `89-ring-control-prefs` | 20981 | 129 | 70 | 45 | 1 | `0F` | Eintrag Control Prefs |
| `90-ring-seite-control-prefs` | 21042 | 61 | 70 | 45 | 4 | `0F` | Seite "Control Prefs", Configuration 1 |
| `91-ring-waffe-bazooka` | 21183 | 141 | 70 | 45 | 1 | `0F` | Waffenring (unten), Bazooka |
| `92-ring-seite-bazooka-munition` | 21209 | 26 | 70 | 45 | 1 | `0F` | Munition "Thunder Ball x100", 200 auf 200 |
| `93-kampf-roboter-1-besiegt` | 21581 | 372 | 70 | 45 | 1 | `0F` | Treffer auf Roboter 1 (Slot 2), HP 0, siehe hits |
| `94-kampf-roboter-2-besiegt` | 22228 | 647 | 70 | 45 | 1 | `0F` | Roboter 2 (Slot 3) besiegt |
| `95-kampf-sieg` | 22390 | 162 | 70 | 26 | 1 | `0F` | Lied 26, der Junge hält die Bazooka hoch |
| `96-roboter-welle-2` | 22608 | 218 | 70 | 46 | 1 | `0F` | Lied 46, weitere Guardbots |
| `97-fluchtkapsel-weg-raus` | 22875 | 267 | 70 | 46 | 1 | `0F` | "This looks like a way out." |
| `98-fluchtkapsel-buddy` | 23120 | 245 | 70 | 46 | 1 | `0F` | "Is that you, Buddy?" |
| `99-fluchtkapsel-dunkel` | 23326 | 206 | 70 | 46 | 1 | `0F` | "I can't see very well. It's dark in here!" |
| `100-fluchtkapsel-kapsel` | 23577 | 251 | 70 | 46 | 1 | `0F` | "Hey! I think this is some sort of futuristic escape pod!" |
| `101-fluchtkapsel-steuerpad` | 23837 | 260 | 70 | 46 | 1 | `0F` | "Oops! There goes the Control Pad!" |
| `102-flug-einblenden` | 24337 | 500 | 70 | 39 | 7 | `01` | Flug der Kapsel über die Landschaft, BG-Modus 7, Lied 39, Helligkeit 1 |
| `103-flug` | 24417 | 80 | 70 | 39 | 7 | `0E` | Flug, Helligkeit steht (14) |
| `104-flug-mitte` | 24618 | 201 | 70 | 39 | 7 | `0E` | Flug, Anker + 200 Frames |
| `105-absturz` | 24846 | 228 | 70 | 40 | 1 | `8F` | Lied 40, Bild ausgetastet |
| `106-dschungel-einblenden` | 25081 | 235 | 56 | 9 | 1 | `01` | Karte 56, Lied 9, Helligkeit 1 |
| `107-dschungel` | 25097 | 16 | 56 | 9 | 1 | `0F` | Dschungel, volle Helligkeit |
| `108-dschungel-landung-text` | 25453 | 356 | 56 | 9 | 1 | `0F` | "Whoa! That was some landing! I think the pod and bazooka are shot!" |
| `109-dschungel-wo-bin-ich` | 25601 | 148 | 56 | 9 | 1 | `0F` | "Wh... Where am I, anyway? And, where's my dog?" |
| `110-dschungel-hier-buddy` | 25749 | 148 | 56 | 9 | 1 | `0F` | "Here, buddy!" |
| `111-dschungel-hier-pupster` | 25897 | 148 | 56 | 9 | 1 | `0F` | "Here, pupster! Where are you, boy?" |
| `112-dschungel-bist-du-das` | 26045 | 148 | 56 | 9 | 1 | `0F` | "Wow! Is that really you?" (der Hund als Wolf) |
| `113-dschungel-anders` | 26193 | 148 | 56 | 9 | 1 | `0F` | "You've changed!" |
| `114-dschungel-hmmm` | 26341 | 148 | 56 | 9 | 1 | `0F` | "Hmmm..." |
| `115-dschungel-stock` | 26489 | 148 | 56 | 9 | 1 | `0F` | "If you're really my dog, you'll fetch this stick." |
| `116-dschungel-hol-es` | 26637 | 148 | 56 | 9 | 1 | `0F` | "OK! Go get it!" |
| `117-dschungel-hund-rennt-los` | 26785 | 148 | 56 | 9 | 1 | `0F` | ohne Textbox: der Hund rennt los |
| `118-dschungel-hund-bringt-knochen` | 26933 | 148 | 56 | 9 | 1 | `0F` | ohne Textbox: der Hund kommt mit einem Knochen zurück |
| `119-dschungel-knochen` | 27081 | 148 | 56 | 9 | 1 | `0F` | "Well, this isn't the stick. But it'll do!" |
| `120-dschungel-schauen-wir-uns-um` | 27229 | 148 | 56 | 9 | 1 | `0F` | "C'mon buddy, let's look around." |
| `121-dschungel-kontrolle` | 27236 | 7 | 56 | 9 | 1 | `0F` | Skript zu Ende, Spieler hat die Kontrolle |
| `122-dschungel-schritte-1` | 27254 | 18 | 56 | 9 | 1 | `0F` | Junge bei (552, 1080) |
| `123-dschungel-schritte-2` | 27328 | 74 | 56 | 9 | 1 | `0F` | Junge bei (552, 968), Kamera nach oben gescrollt |
| `124-dschungel-wittern` | 27429 | 101 | 56 | 9 | 1 | `0F` | L gehalten: der Hund wittert |
| `125-dschungel-wittern-r` | 27490 | 61 | 56 | 9 | 1 | `0F` | R gehalten |
| `126-dschungel-weg-west` | 27895 | 405 | 56 | 9 | 1 | `0F` | Weg zum Ausgang, Junge bei (520, 728), ein Flieger greift den Hund an |
| `127-dschungel-weg-mitte` | 28200 | 305 | 56 | 9 | 1 | `0F` | Junge bei (696, 432) |
| `128-dschungel-ausgang` | 28632 | 432 | 56 | 9 | 1 | `0F` | unterhalb des Ausgangs |
| `129-raptor-einblenden` | 28728 | 96 | 92 | 9 | 1 | `01` | Karte 92, Helligkeit 1 |
| `130-raptor-karte` | 28742 | 14 | 92 | 9 | 1 | `0F` | volle Helligkeit |
| `131-raptor-szene` | 28803 | 61 | 92 | 9 | 1 | `0F` | Junge und Hund sind hereingelaufen |
| `132-raptor-kontrolle` | 28952 | 149 | 92 | 9 | 1 | `0F` | Skriptliste leer, der Spieler steuert |
| `133-raptor-schritte` | 28979 | 27 | 92 | 9 | 1 | `0F` | Junge bei (232, 321), vor dem Hinterhalt (Auslöser y 240 bis 255) |
| `153-village-talons` | 51624 | 1099 | 81 | 6 | 1 | `0F` | "Found 30 talons": the right gourd of the hut at (656, 384) |
| `154-inn` | 52194 | 570 | 81 | 6 | 1 | `0F` | map 81, the inn, the innkeeper at the left |
| `155-inn-welcome` | 52411 | 217 | 81 | 6 | 1 | `0F` | "Hello, friend. Welcome to my inn." |
| `156-inn-purse-open` | 52542 | 131 | 81 | 6 | 1 | `0F` | "Would you like to rest for 10 talons?", pointer on "Sure.", purse window open with 30 |
| `157-inn-purse-paid` | 52565 | 23 | 81 | 6 | 1 | `0F` | text box gone, purse window with 20, the boy walks to the bed |
| `158-inn-purse-closed` | 52797 | 232 | 81 | 27 | 1 | `0F` | purse window closed, boy and dog in bed |
| `159-inn-rested` | 53480 | 683 | 81 | 6 | 1 | `0F` | "I hope you had a good rest." |
| `160-inn-save-question` | 53633 | 153 | 81 | 6 | 1 | `0F` | "Would you like for me to record your progress?", pointer on "OK." |
| `161-inn-control` | 53819 | 186 | 81 | 6 | 1 | `0F` | the player has control again, nothing saved |
| `162-inn-nectar` | 53971 | 152 | 81 | 6 | 1 | `0F` | "Found some Nectar": the left pot of the inn |
| `163-shop` | 54866 | 895 | 81 | 6 | 1 | `0F` | map 81, the item shop, the shopkeeper at the left |
| `164-shop-welcome` | 55211 | 345 | 81 | 6 | 1 | `0F` | "Hello, traveler. I'm the source for goods in this village." |
| `165-shop-question` | 55364 | 153 | 81 | 6 | 1 | `0F` | "What can I do for you?", pointer on "Buy items." |
| `166-shop-buy-ring` | 55517 | 153 | 81 | 6 | 1 | `0F` | buy ring open: Petals x0, 15, purse 20 |
| `167-shop-buy-ring-turned` | 55580 | 63 | 81 | 6 | 1 | `0F` | after one turn of the ring: Pixie Dust x0, 150 |
| `168-shop-buy-marked` | 55695 | 115 | 81 | 6 | 1 | `0F` | back on Petals, the item is marked, nothing bought yet |
| `169-shop-bought` | 55758 | 63 | 81 | 6 | 1 | `0F` | one Petal bought: Petals x1, purse 5, the ring stays open |
| `170-shop-too-poor` | 56013 | 255 | 81 | 6 | 1 | `0F` | "I'm sorry. You don't have enough talons to purchase that item." |
| `171-shop-buy-ring-again` | 56166 | 153 | 81 | 6 | 1 | `0F` | the buy ring is open again |
| `172-shop-buy-closed` | 56240 | 74 | 81 | 6 | 1 | `0F` | ring closed, the talk is over |
| `173-shop-question-sell` | 56588 | 348 | 81 | 6 | 1 | `0F` | "What can I do for you?", pointer on "Sell items." |
| `174-shop-sell-ring` | 56741 | 153 | 81 | 6 | 1 | `0F` | sell ring open: Petals x1, 7, purse 5 |
| `175-shop-sell-ring-turned` | 56804 | 63 | 81 | 6 | 1 | `0F` | after one turn of the ring: Nectar x1, 10 |
| `176-shop-sold` | 56919 | 115 | 81 | 6 | 1 | `0F` | the Nectar sold: purse 15, only the Petals left in the ring |
| `177-shop-sell-closed` | 56993 | 74 | 81 | 6 | 1 | `0F` | ring closed, the talk is over |
| `178-shop-left` | 57188 | 195 | 37 | 6 | 1 | `0F` | map 37 in front of the shop, 15 talons and one Petal |
| `179-jungle` | 58023 | 835 | 56 | 9 | 1 | `0F` | map 56 at its north entry |
| `180-jungle-hit` | 58526 | 503 | 56 | 9 | 1 | `0F` | a plant has bitten the boy: 21 of 30 HP, the dog has killed it |
| `181-item-ring-weapon` | 58769 | 243 | 56 | 9 | 1 | `0F` | ring open on the weapons: Bone Crusher |
| `182-item-ring` | 58832 | 63 | 56 | 9 | 1 | `0F` | ring open on items: Petals x1 |
| `183-item-target` | 58915 | 83 | 56 | 9 | 1 | `0F` | "Boy", pointer above the boy |
| `184-item-effect` | 59038 | 123 | 56 | 9 | 1 | `0F` | the Petal at work: the boy is blue, a ring around him |
| `185-item-used` | 59210 | 172 | 56 | 9 | 1 | `0F` | 30 of 30 HP, the number "40" below the boy |

Die Prüfpunkte 124 bis 133 stammen aus einem Lauf ab dem Spielstand von Prüfpunkt 123 (`soe.slice --from dschungel-schritte-2`). Weil jeder `--from`-Lauf `trace.csv` neu schreibt, liegt er in einem eigenen Ordner und seine Ablage unter `.local/oracle/s11/` (Prüfpunkte, `trace.csv`, `hits.csv`); der Ablauftest hängt sie an. Ein ganzer Lauf ab dem Einschalten legt alle Prüfpunkte direkt in `.local/oracle/`.

```
uv run python -m soe.slice --from dschungel-schritte-2 --out <re-evermore>/.local/oracle-s11   # vorher 123-dschungel-schritte-2 dorthin kopieren
```

Prüfpunkte innerhalb einer Textbox liegen eine gemessene Zahl von Frames nach dem Beginn des Skript-Abschnitts, wenn der Text vollständig dasteht. Im Dschungel warten die Textboxen auf einen Knopf; dort drückt das Orakel alle 148 Frames B und legt den Prüfpunkt kurz vor jedem Druck ab. Die übrigen Prüfpunkte hängen an Zuständen: Palettensumme (Squaresoft), Karte, Lied, Helligkeit, Kameraposition, Position des Jungen, Cursor der Event-Skript-VM (DP `$82`-`$84`), Cursor der Namenseingabe, Text des Menütitels (`$7E05B1`), HP der Gegner.
