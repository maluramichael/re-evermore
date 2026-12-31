#pragma once
// Adressen im Arbeitsspeicher ($7E), die Skript-VM, Kamera und Szenen gemeinsam benutzen. Herleitung:
// secret-of-evermore-re/docs/scripts.md und docs/memory-map.md.
#include <cstddef>
#include <cstdint>
#include "core/span.h"

#include "core/bytes.h"
#include "core/shop_list.h"

namespace evermore::script {

// 16-Bit-Wert wie in einem 16-Bit-Register des Originals (Überlauf abgeschnitten)
constexpr std::uint16_t u16(unsigned v) {
    return static_cast<std::uint16_t>(v);
}

// Bitmasken in der ROM für die Flag-Befehle und -Ausdrücke
constexpr std::uint32_t kBitMask = 0x80A87E;   // $80:A87E: 01 02 04 .. 80
constexpr std::uint32_t kBitClear = 0x80A886;  // $80:A886: FE FD FB .. 7F

// Variablen der Skripte
constexpr std::uint16_t kVarsA = 0x2258;  // Flags und Wörter, Befehle *_2258
constexpr std::uint16_t kVarsB = 0x2834;  // Flags und Wörter, Befehle *_2834
constexpr std::uint16_t kArgs = 0x0E82;   // 10 Argumentwörter für den nächsten Slot ($8CD6FE)
constexpr unsigned kArgCount = 10;

// Slots ($28FC + n * $4F, 20 Stück) und ihre Felder
constexpr std::uint16_t kSlotBase = 0x28FC;
constexpr std::uint16_t kSlotSize = 0x4F;
constexpr std::uint16_t kList = 0x2F28;  // Liste der laufenden Slots, mit 0 beendet
enum SlotField : std::uint16_t {
    kSlotPc = 0x00,      // 24 Bit
    kSlotState = 0x03,   // SlotState
    kSlotArg = 0x05,     // Weckzeit (32 Bit, +5/+7) oder Wartewert
    kSlotEvents = 0x09,  // Ereignisbits für Zustand 6, auch zuletzt geladene Figur
    kSlotParent = 0x0B,  // rufender Slot (CALL), 0 = keiner
    kSlotEntity = 0x0D,  // Figur des Skripts
    kSlotLocals = 0x0F,  // lokale Variablen bis +$4E
};
enum class SlotState : std::uint16_t {
    Free = 0,
    Run = 2,
    Sleep = 4,          // bis $0B19 >= +5/+7
    WaitEvents = 6,     // bis +5 & +9
    WaitChange = 8,     // bis $2429 != +5
    WaitObject = 0x0A,  // bis Kartenobjekt +5 sein Ziel erreicht hat ($1080,X == $10D0,X)
    WaitCamera = 0x0C   // bis die Kamera einen Durchlauf steht
};

// Spielzustand, den Ausdrücke und Befehle lesen
constexpr std::uint16_t kMoney = 0x0AC6;     // vier Währungen zu je 24 Bit
constexpr std::uint16_t kCurrency = 0x2348;  // byte: offset of the area's currency in kMoney (0, 3, 6 or 9)
constexpr std::uint16_t kBoyExperience = 0x0A49, kBoyLevel = 0x0A50, kDogExperience = 0x0A93, kDogLevel = 0x0A9A;
constexpr std::uint16_t kPurseShown = 0x0CB5;  // not 0: the main loop draws the coin beside the purse ($8EE455)
using evermore::kShopItems, evermore::kShopKinds, evermore::kShopPrices;
constexpr std::uint16_t kTick = 0x0B19;  // Zähler der Hauptschleife, 32 Bit
constexpr std::uint16_t kRng = 0x0133;   // Zufall, 4 Wörter
// Parallaxe von BG2: Faktoren (Byte), Abzug und Zuschlag; Lader und Skripte setzen sie, der Grundwert ist $0F3A.
constexpr std::uint16_t kParallaxX = 0x22FA, kParallaxY = 0x22FB, kParallaxSubX = 0x2417, kParallaxSubY = 0x2419,
                        kParallaxAddX = 0x241B, kParallaxAddY = 0x241D;
constexpr std::uint16_t kBoy = 0x0F40;                             // Zeiger auf die Figur des Jungen
constexpr std::uint16_t kDog = 0x0F42;                             // Zeiger auf den Hund
constexpr std::uint16_t kPlayer = 0x0F44;                          // gesteuerte Figur
constexpr std::uint16_t kLastNpc = 0x0341;                         // zuletzt geladene Figur
constexpr std::uint16_t kEntityRefs = 0x3E;                        // Feld einer Figur: Zahl der Skripte, die sie halten
constexpr std::uint16_t kEntityX = 0x1A, kEntityY = 0x1C;          // Lage eines Figurenblocks
constexpr std::uint16_t kBoyEntity = 0x4E89, kDogEntity = 0x4F37;  // feste Figurenblöcke ($8CF33F)
constexpr std::uint16_t kWaitChange = 0x2429;
constexpr std::uint16_t kMap = 0x0ADB;        // laufende Karte
constexpr std::uint16_t kMapLayers = 0x0F82;  // TM, TS, CGADSUB, CGWSEL aus dem Kartenkopf ($90901E)

// Families of the map that the background palettes leave out: what the scripts want ($2437), and what is loaded
// ($0F8C). When the two differ, the palette pass loads them again ($90CBB8).
constexpr std::uint16_t kFamiliesSkipped = 0x2437, kFamiliesLoaded = 0x0F8C;

// Kamera ($909E98)
constexpr std::uint16_t kCamTargetX = kVarsA + 0x1D3;  // $242B, negativ = folgt der Figur
constexpr std::uint16_t kCamTargetY = kVarsA + 0x1D5;  // $242D
constexpr std::uint16_t kCamSpeed = kVarsA + 0x1D7;    // $242F, 1/16 Pixel je Durchlauf
// Toter Bereich der Kamera um die Spielerfigur: links, rechts, oben, unten (Wörter, Pixel vom Fensterrand); der Lader
// setzt sie bei jeder Karte ($90:8ECB-$8EE0, Mesen-Schreibzugriff ab Prüfpunkt 5), die Figurenschleife liest sie.
constexpr std::uint16_t kCamNear = kVarsA + 0x1B7;  // $240F
constexpr std::uint16_t kCamNearDefault[4] = {0x48, 0x48, 0x68, 0x38};
constexpr std::uint16_t kCamX = 0x00BF, kCamY = 0x00C1;        // Kamera ohne Wackeln
constexpr std::uint16_t kShakeX = 0x00C5, kShakeY = 0x00C7;    // Versatz (Beben)
constexpr std::uint16_t kShakeOn = 0x00C3;                     // Beben an (SCREEN_SHAKE $8D zählt hoch)
constexpr std::uint16_t kShakeAmount = 0x2409;                 // Ausschlag x, $240B y
constexpr std::uint16_t kShakeExtra = 0x00C9;                  // $909893 leert es mit, Bedeutung offen
constexpr std::uint16_t kScrollX = 0x0059, kScrollY = 0x005B;  // sichtbarer Ausschnitt
constexpr std::uint16_t kScrollMaxX = 0x08F6, kScrollMaxY = 0x08F8;
constexpr std::uint16_t kCamFraction = 0x0F3A;
constexpr std::uint16_t kCamView = 0x2401;    // links, rechts, oben, unten des Ausschnitts
constexpr std::uint16_t kMapBounds = 0x23E9;  // links, oben, rechts, unten der Karte in Pixeln
constexpr std::uint16_t kMapCells = 0x08EE;   // Breite der Karte in Zellen (Wort), $08F0 die Höhe
// Grenzen der Figurenbewegung ($0F4A x min, $0F4C y min, $0F4E x max, $0F50 y max), vom Kartenlader gesetzt ($908FDA)
constexpr std::uint16_t kMoveBounds = 0x0F4A;
// Tastenbelegung des Spiels ($0B23 Laufen, $0B25 Angriff und Ansprechen) als Bits des Pads ($4218): Standard A und B.
constexpr std::uint16_t kRunButton = 0x0B23, kAttackButton = 0x0B25;
constexpr std::uint16_t kRunButtonDefault = 0x0080, kAttackButtonDefault = 0x8000;
// Optionen der Fenster (Seite Window Preferences): Hintergrundmuster (Kachel in Bank $C4) und Rahmenstil.
constexpr std::uint16_t kWindowPatternOption = 0x0B15, kWindowStyleOption = 0x0B17;
// Zählt der NMI je Bild hoch; Schadenszahlen und die Weiter-Marke lesen seine untersten Bits.
constexpr std::uint16_t kNmiCount = 0x0100;
// Versatz der Auslöserlisten zur Kartenzelle ($0F88, $0F8A): die ersten zwei Bytes des Raum-Blobs (Karte 70: 19 und 4).
constexpr std::uint16_t kTriggerOffsetX = 0x0F88, kTriggerOffsetY = 0x0F8A;
// Auslöserlisten der Karte (der Lader $908E95 setzt sie aus dem Raum-Blob): Länge in Byte (Wort) und Adresse (24 Bit).
constexpr std::uint16_t kStepTriggerBytes = 0x1064, kStepTriggerList = 0x1066;
constexpr std::uint16_t kButtonTriggerBytes = 0x1069, kButtonTriggerList = 0x106B;

// Arbeitsspeicher als Ganzes: $7E0000 bei 0, $7F0000 bei 0x10000 (wie die WRAM-Abzüge des Orakels).
constexpr std::size_t kWramSize = 0x20000;

// Palettenpuffer $7E:6187 (Field::palette), Quelle der Farbblende; der Kartenlader füllt nur die Zeilen der eigenen
// Palettenfamilien, die übrigen bleiben von der Karte davor.
constexpr std::uint16_t kPaletteBuffer = 0x6187;
constexpr std::uint16_t kColorQueueWrite = 0x1290, kColorQueueRead = 0x1292;  // CGRAM-DMA-Warteschlange ($8085FA)

// Ton ($8C84F1, $8C89B7): Musiklautstärke, Schritt je Durchlauf, Zähler der Kommandos an den Treiber (Port 2).
constexpr std::uint16_t kMusicVolume = 0x009A, kVolumeStep = 0x009B, kApuCounter = 0x009F;

// Zähler, den $8EE4C1 nach jedem Laden einer Karte aus der Hauptschleife erhöht (Titelkarte 1, neues Spiel 2; die
// Kartenwechsel der Skripte gehen nicht darüber). Bedeutung offen; die HUD-Figur ($8FC5CD) zeichnet nur, wenn er nicht
// 0 ist.
constexpr std::uint16_t kMainLoads = 0x0B77;
// BG3-Versatz, den die HUD-Figur von ihrer Zeile abzieht ($8FC5CD); seit dem Einschalten $00FF (alle Prüfpunkte).
constexpr std::uint16_t kBg3Scroll = 0x011E;
constexpr std::uint16_t kBg3ScrollAtBoot = 0x00FF;

// Namen aus der Namenseingabe (docs/slice.md, Abzug 20): ASCII mit 0 dahinter, Puffer bis zum nächsten Namen.
constexpr std::uint16_t kBoyName = 0x2210, kDogName = 0x2234;
// Waffenübung ($8F9714): je Waffe ein Wort ab $0ADD (Stufe oben, Punkte unten), beim Hund eines.
constexpr std::uint16_t kBoyPractice = 0x0ADD, kDogPractice = 0x0B07;

// Helligkeit ($8EE5AE)
constexpr std::uint16_t kBrightness = 0x0106;     // Schatten von INIDISP
constexpr std::uint16_t kFadeRequest = 0x0B83;    // Bit 15 = Blende läuft, unteres Byte = Ziel
constexpr std::uint16_t kFadeInRequest = 0x800F;  // $0B83: einblenden bis Helligkeit 15
constexpr std::uint16_t kFadeMax = 0x0B8B;
constexpr std::uint16_t kFadeRunning = 0x8000;                       // Bit 15 von $0B83
constexpr std::uint8_t kForcedBlank = 0x80, kFullBrightness = 0x0F;  // INIDISP

// $8CD3D9: der Slot bekommt Ereignisbits in +9, auf die er im Zustand 6 wartet (Ende einer Animation oder Bewegung).
inline void wake_slot(evermore::span<std::uint8_t> wram, std::uint16_t slot, std::uint16_t bits) {
    const std::size_t at = static_cast<std::size_t>(slot) + kSlotEvents;
    write_u16(wram, at, static_cast<std::uint16_t>(peek_u16(wram, at) | bits));
}

}  // namespace evermore::script
