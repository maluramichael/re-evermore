#pragma once
// Adressen des Soundtreibers im Ton-RAM und die Register von SPC700 und S-DSP, wie sie der Nachbau (audio/driver)
// benutzt. Bedeutung soweit verfolgt (secret-of-evermore-re docs/audio.md); reine Zwischenspeicher einer Routine
// stehen dort als Kommentar, wo sie benutzt werden.
#include <cstdint>

namespace evermore {
namespace audio {

// Register des SPC700 ($F0-$FF)
namespace io {
constexpr std::uint16_t kControl = 0xF1;  // Timer an/aus, Ports löschen, IPL-ROM einblenden
constexpr std::uint16_t kDspAddr = 0xF2;
constexpr std::uint16_t kDspData = 0xF3;
constexpr std::uint16_t kPort0 = 0xF4;  // Parameter (niedrig)
constexpr std::uint16_t kPort1 = 0xF5;  // Parameter (hoch)
constexpr std::uint16_t kPort2 = 0xF6;  // Zähler der Kommandos
constexpr std::uint16_t kPort3 = 0xF7;  // Kommando
constexpr std::uint16_t kTimer0Target = 0xFA;
constexpr std::uint16_t kTimer1Target = 0xFB;
constexpr std::uint16_t kTimer2Target = 0xFC;
constexpr std::uint16_t kTimer0Out = 0xFD;  // DSP-Tick, 50 Hz
constexpr std::uint16_t kTimer1Out = 0xFE;  // Sequenzer, 50 Hz
constexpr std::uint16_t kTimer2Out = 0xFF;  // Lautstärkerampe, 2 kHz
}  // namespace io

// Globale Register des S-DSP (Stimmenregister: Stimme * $10 + 0..9, Tabellen $07DF-$0824 im Treiber)
namespace dsp {
constexpr std::uint8_t kPmon = 0x2D;
constexpr std::uint8_t kNon = 0x3D;
constexpr std::uint8_t kKon = 0x4C;
constexpr std::uint8_t kEon = 0x4D;
constexpr std::uint8_t kKoff = 0x5C;
constexpr std::uint8_t kDir = 0x5D;
constexpr std::uint8_t kFlg = 0x6C;
constexpr std::uint8_t kEsa = 0x6D;
constexpr std::uint8_t kEndx = 0x7C;
}  // namespace dsp

// Variablen des Treibers (direkte Seite, beim Einsprung gelöscht)
namespace ram {
constexpr std::uint16_t kPtr = 0x00;     // $00/$01: Zeiger für [$00]+Y
constexpr std::uint16_t kState7 = 0x07;  // Zustandsbits: .0 Klang, .1 Sequenzer an, .3 nur Hüllkurven, .4 keine Musik
constexpr std::uint16_t kState8 = 0x08;  // .1 Warteschlange voll, .2 Tonhöhen-Hüllkurve, .3 Ports abfragen, .4 Klang
constexpr std::uint16_t kState9 = 0x09;  // .1 Kommando angenommen
constexpr std::uint16_t kInstr = 0x20;   // $20/$21: Zeiger auf das Instrument
constexpr std::uint16_t kSfx = 0x22;     // $22/$23: Zeiger in die Klangtabelle
constexpr std::uint16_t kVoice = 0x28;   // aktuelle Stimme
constexpr std::uint16_t kTable = 0x29;   // $29/$2A: Zeiger aus $1063
constexpr std::uint16_t kVoiceField = 0x2D;  // Stimme + Feld (Hüllkurven-Index)
constexpr std::uint16_t kTemp = 0x3A;        // $3A/$3B: Zwischenspeicher
constexpr std::uint16_t kVoiceBit = 0x4C;    // Bit der aktuellen Stimme
constexpr std::uint16_t kVoiceMask = 0x4D;   // ~Bit der aktuellen Stimme
constexpr std::uint16_t kVoiceNum = 0x4E;    // Stimme beim Belegen
constexpr std::uint16_t kInstrFlags = 0x4F;  // Flags des Instruments der Stimme
constexpr std::uint16_t kTrack = 0x8B;       // aktuelle Spur
constexpr std::uint16_t kCounter = 0xED;     // letzter angenommener Zähler (Port 2)
}  // namespace ram

// Tabellen je Stimme (+X) bzw. je Spur (+X)
namespace tab {
constexpr std::uint16_t kVoiceFlags = 0x0067;  // Flags des Instruments
constexpr std::uint16_t kVoiceState = 0x006F;  // 0 frei, $80 belegt
constexpr std::uint16_t kTrackPtrLo = 0x008F;  // Spurzeiger
constexpr std::uint16_t kTrackPtrHi = 0x00A3;
constexpr std::uint16_t kTrackWait = 0x00B7;   // Wartezeit der Spur
constexpr std::uint16_t kVolTargetL = 0x0228;  // Ziel der Lautstärkerampe links
constexpr std::uint16_t kVolTargetR = 0x0230;  // ... rechts
constexpr std::uint16_t kVoiceCtl = 0x0246;    // .0 losgelassen, .1 Klang
constexpr std::uint16_t kTrackState = 0x0366;  // 0 aus, 2 wartet, 4 liest
constexpr std::uint16_t kTrackVolume = 0x05C3;
constexpr std::uint16_t kQueueCmd = 0x1087;  // Kommando-Warteschlange (24 Plätze)
constexpr std::uint16_t kQueueP0 = 0xFD04;
constexpr std::uint16_t kQueueP1 = 0xFD1C;
}  // namespace tab

// Tabellen im Treiber-Abbild
namespace drv {
constexpr std::uint16_t kAccept = 0x0BA5;   // Annahme je Kommando
constexpr std::uint16_t kExecute = 0x1DFC;  // Ausführung je Kommando
constexpr std::uint16_t kOpcodes = 0x1C51;  // Sequenzbefehle $E0-$FF
constexpr std::uint16_t kLoader = 0xFE80;   // Lader, wird nach $0000 kopiert
}  // namespace drv

}  // namespace audio
}  // namespace evermore
