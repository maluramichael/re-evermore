// Nachbau des Soundtreibers, Teil 2: Lied- und Klangstart, Stimmenvergabe, Instrumente, Software-Hüllkurve.
// Schreibweise wie in driver.cpp (Taktzahl je Originalbefehl, Zugriffe auf den Takt genau).
#include "audio/driver.h"
#include "audio/driver_ram.h"

#include <initializer_list>

namespace evermore {
namespace audio {

// $1063: Zeiger aus der Tabelle [$1EE0+Y] an Stelle A lesen; Ergebnis in YA und $29/$2A
void Driver::table_ptr(std::uint8_t a, std::uint8_t y) {
    mark(0x1063);
    t(8);
    poll();
    m(0x1F) = 0;
    t(5);
    t(2 + 4 + 2);  // ASL A; ROL $1F; CLRC
    const std::uint16_t base = w16(static_cast<std::uint16_t>(0x1EE0 + y));
    const std::uint16_t p = static_cast<std::uint16_t>(base + (a << 1));
    m(0x1E) = static_cast<std::uint8_t>(p);
    m(0x1F) = static_cast<std::uint8_t>(p >> 8);
    t(5 + 4 + 3 + 5 + 4);
    Y = 1;
    t(2);
    m(ram::kTable + 1) = m(static_cast<std::uint16_t>(p + 1));
    t(6 + 4);
    Y = 0;
    t(2);
    m(ram::kTable) = m(p);
    t(6 + 4);
    A = m(ram::kTable);
    Y = m(ram::kTable + 1);
    t(3 + 5);
}

// $0D1B: Kommando 06 (Lied starten): Stimmen frei machen, Spuren aufsetzen
void Driver::song_start() {
    t(8);
    song_tracks();
    A = m(0x1EFC);
    t(4);
    m(0x068B) = A;
    t(5);
    A = m(0x1EFD);
    t(4);
    m(0x068C) = A;
    t(5);
    A |= m(0x068B);
    t(4);
    if (!br(A == 0)) {
        unsupported(0x0D2F);
        return;
    }
    t(5);
}

// $1C91: Lied A: alle Stimmen abschalten, Spurtabelle über [$1EFA] holen, jede Spur aufsetzen
void Driver::song_tracks() {
    mark(0x1C91);
    const std::uint8_t param = A;
    t(4);  // PUSH A
    t(8);  // CALL $0D50
    voice_keyoff_music();
    A = param;
    t(4);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x10);
    t(4);
    Y = 0x1A;
    t(2);
    t(8);
    table_ptr(A, Y);
    s16(0x8D, ya());
    t(5);
    Y = 0;
    t(2);
    A = m(w16(0x8D));
    t(6);
    m(0x88) = A;
    t(4);
    m(0x89) = A;
    t(4);
    if (br(A == 0)) {
        unsupported(0x1CC4);
        return;
    }
    m(ram::kTrack) = Y;
    t(4);
    for (;;) {
        t(8);
        track_init();
        ++m(ram::kTrack);
        t(4);
        A = 0;
        t(2);
        if (m(ram::kState8) & 0x40) {
            t(5);
            unsupported(0x1CB5);
            return;
        }
        t(7);
        X = m(ram::kTrack);
        t(3);
        A &= m(static_cast<std::uint16_t>(0x037A + X));
        t(5);
        m(static_cast<std::uint16_t>(0x037A + X)) = A;
        t(6);
        t(6);  // CMP $8B,$88
        if (!br(m(ram::kTrack) != m(0x88))) break;
    }
    t(5);
}

// $0D50: alle belegten Stimmen abschalten (Y=$FF)
void Driver::voice_keyoff_music() {
    mark(0x0D50);
    Y = 0xFF;
    t(2);
    voice_keyoff_all(Y);
}

// $0D52: Stimmen abschalten. Y=$80: alle Stimmen ohne Prüfung (vor dem Hochladen), Y=$FF: alle belegten (Musik und
// Klänge), Y=0: nur die Stimmen, deren Klang ($011B+X) gleich A ist, sonst die Stimmen der Musik ($D2+X positiv).
// Bei Y=$80 und Y=$FF wird außerdem die Musik angehalten ($07.4).
void Driver::voice_keyoff_all(std::uint8_t y) {
    mark(0x0D52);
    X = 7;
    t(2);
    t(2);                      // CMP Y,#$80
    bool all = br(y == 0x80);  // BEQ $0D5C
    if (!all) {
        t(2);                  // CMP Y,#$FF
        all = !br(y != 0xFF);  // BNE $0D64
    }
    if (all) {  // $0D5C
        m(ram::kState7) |= 0x10;
        t(4);
        m(0x89) = 0;
        t(5);
        m(0x0C) = 0xFF;
        t(5);
    }
    m(0x77) = A;  // $0D64
    t(4);
    for (;;) {
        t(2);                      // CMP Y,#$80
        bool off = br(y == 0x80);  // BEQ $0D85
        if (!off) {
            A = m(static_cast<std::uint16_t>(0xD2 + X));
            t(4 + 2);                   // MOV A,$D2+X; CMP A,#$FF
            if (!br(A == 0xFF)) {       // BEQ $0DA0: Stimme frei
                t(2);                   // CMP A,#$00
                if (br(!(A & 0x80))) {  // BPL $0D7A
                    t(2);               // CMP Y,#$00
                    if (br(y != 0)) {   // BNE $0D85
                        off = true;
                    } else {
                        A = m(static_cast<std::uint16_t>(0x011B + X));
                        t(5 + 3);                 // MOV A,!$011B+X; CMP A,$77
                        off = !br(A != m(0x77));  // BNE $0DA0
                    }
                } else {
                    t(2);                 // CMP Y,#$FF
                    off = br(y == 0xFF);  // BEQ $0D85
                    if (!off) t(4);       // BRA $0DA0
                }
            }
        }
        if (off) {  // $0D85
            A = m(static_cast<std::uint16_t>(0x07E7 + X));
            t(5);
            iow(4, 4, io::kDspAddr, A);
            iow(5, 5, io::kDspData, 0x9F);  // GAIN: schnell abwärts
            A = m(static_cast<std::uint16_t>(0x07EF + X));
            t(5);
            A = 0;
            t(2);
            m(static_cast<std::uint16_t>(0x0123 + X)) = 0;
            t(6);
            m(static_cast<std::uint16_t>(tab::kVoiceState + X)) = 0;
            t(5);
            m(static_cast<std::uint16_t>(tab::kVoiceFlags + X)) = 0;
            t(5);
            A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x0814 + X)) | m(0x5E));
            t(5 + 3);
            m(0x5E) = A;
            t(4);
        }
        --X;  // $0DA0
        t(2);
        if (!br(!(X & 0x80))) break;
    }
    t(5);
}

// $1CC5: Spur $8B aufsetzen
void Driver::track_init() {
    mark(0x1CC5);
    A = m(ram::kTrack);
    t(3);
    X = A;
    t(2);
    Y = static_cast<std::uint8_t>((A << 1) + 1);
    t(2 + 2 + 2);
    const std::uint16_t base = w16(0x8D);
    m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X)) = m(static_cast<std::uint16_t>(base + Y));
    t(6 + 5);
    ++Y;
    t(2);
    m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X)) = m(static_cast<std::uint16_t>(base + Y));
    t(6 + 5);
    m(0xCE) = 0xFF;
    t(2 + 4);
    m(static_cast<std::uint16_t>(0x024E + X)) = 0x05;
    t(2 + 6);
    m(static_cast<std::uint16_t>(tab::kTrackState + X)) = 0x04;
    t(2 + 6);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x08);
    t(4);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x80);
    t(4);
    X = m(ram::kTrack);
    t(3);
    m(static_cast<std::uint16_t>(0x05EB + X)) = 0x08;
    t(2 + 6);
    m(static_cast<std::uint16_t>(0x05FF + X)) = X;
    t(2 + 6);
    t(2);
    for (const std::uint16_t a :
         std::initializer_list<std::uint16_t>{0x0276, 0x02C6, 0x02DA, 0x063B, 0x064F, 0x0663, 0x0677, 0x02EE, 0x0302,
                                              0x0316, 0x0262, 0x0352, 0x033E, 0x032A, 0x029E}) {
        m(static_cast<std::uint16_t>(a + X)) = 0;
        t(6);
    }
    t(2);
    m(static_cast<std::uint16_t>(0x0627 + X)) = 0xFF;
    t(6);
    m(static_cast<std::uint16_t>(0x028A + X)) = 0xFF;
    t(6);
    m(static_cast<std::uint16_t>(0x02B2 + X)) = 0x40;
    t(2 + 6);
    m(static_cast<std::uint16_t>(tab::kTrackVolume + X)) = 0x7F;
    t(2 + 6);
    m(ram::kState7) |= 0x40;
    t(4);
    m(ram::kPtr) = 0x6F;
    t(5);
    m(ram::kPtr + 1) = 0x00;
    t(5);
    A = static_cast<std::uint8_t>(X | 0x80);
    t(2 + 2);
    Y = 0;
    t(2);
    t(3);  // JMP $1D7D
    track_slot_find(A, Y);
}

// $1D7D: Stimmen suchen, die noch zur Spur A gehören
void Driver::track_slot_find(std::uint8_t a, std::uint8_t y) {
    m(ram::kTemp) = a;
    t(4);
    X = y;
    t(2 + 2);
    A = 7;
    Y = 7;
    t(2 + 2);
    for (;;) {
        A = m(static_cast<std::uint16_t>(0x00D2 + Y));
        t(5);
        if (A == m(ram::kTemp)) {  // CBNE $3A,$1D8D: Stimme gehört zum Klang, Wert X in [$00]+Y
            t(5);
            A = X;
            t(2);
            m(static_cast<std::uint16_t>(w16(ram::kPtr) + Y)) = A;
            t(7);
        } else {
            t(7);
        }
        --Y;
        t(2);
        if (!br(!(Y & 0x80))) break;
    }
    t(5);
}

// $0DAE: Klang A starten (Kommando 04)
void Driver::sfx_start(std::uint8_t a) {
    mark(0x0DAE);
    Y = 0x0E;
    t(2);
    m(0x77) = a;
    t(4);
    t(8);
    table_ptr(a, Y);
    s16(ram::kSfx, ya());
    t(5);
    Y = 0;
    t(2);
    m(0x54) = m(w16(ram::kSfx));
    t(6 + 4);
    s16(ram::kSfx, static_cast<std::uint16_t>(w16(ram::kSfx) + 1));
    t(6);
    for (;;) {
        mark(0x0DBF);
        const std::uint16_t p = w16(ram::kSfx);
        Y = 7;
        t(2);
        m(0x55) = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(p + 7)) & m(0x0C));
        t(6 + 3 + 4);
        Y = 6;
        t(2);
        m(0x56) = m(static_cast<std::uint16_t>(p + 6));
        t(6 + 4);
        m(0x57) = 0x80;
        t(5);
        X = 7;
        t(2);
        t(8);
        A = voice_alloc_entry();
        if (unsupported_) return;
        if (br(!(A & 0x80))) {  // BPL $0DDA: Stimme gefunden
            sfx_voice(p);
            if (unsupported_) return;
        } else {
            t(3);  // JMP $0E5B: kein Platz, Teil des Klangs entfällt
        }
        t(2);  // CLRC
        const int sum = m(ram::kSfx) + 8;
        m(ram::kSfx) = static_cast<std::uint8_t>(sum);
        t(5);
        if (!br(sum < 0x100)) {  // BCC $0E63
            ++m(ram::kSfx + 1);
            t(4);
        }
        --m(0x54);
        t(4);
        if (br(m(0x54) == 0)) break;
        t(3);
    }
    A = 0;
    t(2);
    for (const std::uint16_t a2 :
         std::initializer_list<std::uint16_t>{0x023E, 0x0241, 0x0242, 0x0240, 0x038E, 0x0390, 0x038F, 0x0391}) {
        m(a2) = 0;
        t(5);
    }
    A = 0xFF;
    t(2);
    m(0x023F) = A;
    t(5 + 5);
}

// $0DDA: Teil p des Klangs auf Stimme X legen ($08.4: Klang über Kommando 04, sonst $0246+X Bit 1 setzen)
void Driver::sfx_voice(std::uint16_t p) {
    if (m(ram::kState8) & 0x10) {  // BBS $08.4,$0DE4
        t(7);
        m(static_cast<std::uint16_t>(tab::kVoiceCtl + X)) &= 0xFD;
        t(2 + 5 + 6);
    } else {
        t(5);
        m(static_cast<std::uint16_t>(tab::kVoiceCtl + X)) |= 0x02;
        t(2 + 5 + 4 + 6);
    }

    m(static_cast<std::uint16_t>(tab::kVoiceState + X)) = 0x80;
    t(2 + 5);
    m(static_cast<std::uint16_t>(0xD2 + X)) = m(0x023E);
    t(4 + 5);
    m(static_cast<std::uint16_t>(0x0392 + X)) = m(0x023F);
    t(4 + 6);
    m(static_cast<std::uint16_t>(0x039A + X)) = m(0x0240);
    t(4 + 6);
    m(0x0F) = m(0x038E);
    t(4 + 4);
    m(0x0E) = m(0x0390);
    t(4 + 4);
    m(0x10) = m(0x038F);
    t(4 + 4);
    m(0x11) = m(0x0391);
    t(4 + 4);
    Y = static_cast<std::uint8_t>(X << 1);
    t(2 + 2 + 2);
    A = 0;
    t(2);
    m(static_cast<std::uint16_t>(0x015B + Y)) = 0;
    t(6);
    m(static_cast<std::uint16_t>(0x015C + Y)) = 0;
    t(6);
    m(0x023D) = 0;
    t(5);
    m(static_cast<std::uint16_t>(0x00DA + Y)) = m(0x0241);
    t(4 + 6);
    m(static_cast<std::uint16_t>(0x00DB + Y)) = m(0x0242);
    t(4 + 6);
    m(static_cast<std::uint16_t>(0x011B + X)) = m(0x77);
    t(3 + 6);
    Y = 2;
    t(2);
    m(0x50) = m(static_cast<std::uint16_t>(p + 2));
    t(6 + 4);
    ++Y;
    t(2);
    m(0x51) = m(static_cast<std::uint16_t>(p + 3));
    t(6 + 4);
    Y = 4;
    t(2);
    m(0x52) = m(static_cast<std::uint16_t>(p + 4));
    t(6 + 4);
    ++Y;
    t(2);
    m(0x53) = m(static_cast<std::uint16_t>(p + 5));
    t(6 + 4);
    Y = 1;
    t(2);
    const std::uint8_t pushed = m(static_cast<std::uint16_t>(p + 1));
    t(6 + 4);
    Y = 0;
    t(2);
    A = m(p);
    t(6);
    m(ram::kState7) |= 0x01;
    t(4);
    Y = pushed;
    t(4);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x08);
    t(4);
    t(8);
    voice_setup(A);
    if (unsupported_) return;
}

// $0E89: freie Stimme suchen (Einsprung für Klänge; $09.0 behält die Suchart $0B = 1)
std::uint8_t Driver::voice_alloc_entry() {
    m(0x0B) = 0x01;
    t(5);
    if (!br(m(ram::kState9) & 0x01, 5, 7)) {  // BBS $09.0,$0E92
        m(0x0B) = 0x00;
        t(5);
    }
    return voice_alloc();
}

// $0E92: Stimme für Priorität $56 suchen, ab Stimme X über die Maske $57 (Richtung $0B.2), nur Stimmen in $55. Frei
// oder niedriger belegt: nehmen. Mit $0B.0 statt der ersten passenden die mit der niedrigsten Priorität darüber
// ($3A/$3B). $0B.3: nur Stimme X prüfen. Ergebnis A = 0 (X = Stimme) oder $FF.
std::uint8_t Driver::voice_alloc() {
    mark(0x0E92);
    if (br(m(0x0B) & 0x10, 5, 7)) return voice_none();  // BBS $0B.4,$0EEF
    Y = 7;
    t(2);
    m(ram::kTemp) = 0xFF;
    t(5);
    m(ram::kTemp + 1) = 0xFF;
    t(5);
    bool single = false;
    if (m(0x0B) & 0x08) {  // BBC $0B.3,$0EA8
        t(5);
        t(2);  // CMP X,#$08
        if (br(X >= 0x08)) return voice_none();
        Y = 0;
        t(2 + 4);
        single = true;
    } else {
        t(7);
    }
    for (;;) {
        bool consider = true;
        if (!single) {
            mark(0x0EA8);
            t(8);
            poll();
            A = static_cast<std::uint8_t>(m(0x57) & m(0x55));
            t(3 + 3);
            consider = !br(A == 0);  // BEQ $0ED0
        }
        single = false;
        if (consider && voice_alloc_check()) return voice_take();
        voice_alloc_next();
        --Y;
        t(2);
        if (!br(!(Y & 0x80))) break;
    }
    if (br(m(0x0B) & 0x01, 5, 7)) {  // BBS $0B.0,$0EF2: beste Kandidatin
        X = m(ram::kTemp);
        t(3);
        if (br(X & 0x80)) return voice_none();
        return voice_take();
    }
    return voice_none();
}

// $0EB1: Stimme X prüfen; true = sofort nehmen ($0EF6), sonst Kandidatin merken
bool Driver::voice_alloc_check() {
    A = m(static_cast<std::uint16_t>(tab::kVoiceState + X));
    t(4);
    if (br(A == 0)) return true;  // BEQ $0EF6: frei
    A = m(0x56);
    t(3);
    const std::uint8_t prio = m(static_cast<std::uint16_t>(0x12 + X));
    if (!(m(0x0B) & 0x01)) {             // BBS $0B.0,$0EC0
        t(5 + 4);                        // CMP A,$12+X
        if (br(A >= prio)) return true;  // BCS $0EF6
        t(4);                            // BRA $0ED0
        return false;
    }
    t(7 + 4);
    if (br(A == prio) || br(A < prio)) return false;  // BEQ $0ED0; BCC $0ED0
    A = prio;
    t(4 + 3);                           // MOV A,$12+X; CMP A,$3B
    if (!br(A >= m(ram::kTemp + 1))) {  // BCS $0ED0
        m(ram::kTemp + 1) = A;
        t(4);
        m(ram::kTemp) = X;
        t(4);
    }
    return false;
}

// $0ED0: nächste Stimme, Maske $57 und X laufen mit ($0B.2: aufwärts)
void Driver::voice_alloc_next() {
    if (m(0x0B) & 0x04) {  // BBC $0B.2,$0EDF
        t(5);
        m(0x57) = static_cast<std::uint8_t>(m(0x57) << 1);
        t(4);
        if (!br(m(0x57) != 0)) {
            m(0x57) = 0x01;
            t(5);
            X = 0xFF;
            t(2);
        }
        ++X;
        t(2 + 4);
    } else {
        t(7);
        m(0x57) = static_cast<std::uint8_t>(m(0x57) >> 1);
        t(4);
        if (!br(m(0x57) != 0)) {
            m(0x57) = 0x80;
            t(5);
            X = 0x08;
            t(2);
        }
        --X;
        t(2);
    }
}

// $0EF6: Stimme X mit Priorität $56 belegen ($0B.1: nur, wenn sie frei ist)
std::uint8_t Driver::voice_take() {
    mark(0x0EF6);
    if (m(0x0B) & 0x02) {  // BBC $0B.1,$0EFD
        t(5);
        A = m(static_cast<std::uint16_t>(tab::kVoiceState + X));
        t(4);
        if (br(A != 0)) return voice_none();
    } else {
        t(7);
    }
    A = m(0x56);
    t(3);
    m(static_cast<std::uint16_t>(0x12 + X)) = A;
    t(5);
    A = 0;
    t(2 + 5);
    return A;
}

// $0EEF: keine Stimme
std::uint8_t Driver::voice_none() {
    A = 0xFF;
    t(2 + 5);
    return A;
}

// $0F04: Stimme X mit Instrument A belegen (Y = Lautstärke, $50..$53 Haltezeit und Tonhöhe)
void Driver::voice_setup(std::uint8_t a) {
    mark(0x0F04);
    m(ram::kVoice) = X;
    t(4);
    m(ram::kVoiceNum) = X;
    t(4);
    const std::uint8_t pushed = a;
    t(4);
    m(static_cast<std::uint16_t>(tab::kVoiceCtl + X)) &= 0xFE;
    t(5 + 2 + 6);
    if (m(ram::kState7) & 0x08) {  // BBS $07.3,$0F1C: Stimme ohne schnelles Ausklingen übernehmen
        t(7);
    } else {
        t(5);
        A = m(static_cast<std::uint16_t>(0x07E7 + X));
        t(5);
        iow(4, 4, io::kDspAddr, A);
        iow(5, 5, io::kDspData, 0x9F);
    }
    A = Y;
    t(2);
    m(static_cast<std::uint16_t>(0x0143 + X)) = A;
    t(6);
    A = static_cast<std::uint8_t>(X << 1);
    t(2 + 2);
    X = A;
    t(2);
    m(static_cast<std::uint16_t>(0xFCD4 + X)) = m(0x52);
    t(3 + 6);
    m(static_cast<std::uint16_t>(0xFCD5 + X)) = m(0x53);
    t(3 + 6);
    m(static_cast<std::uint16_t>(0x78 + X)) = m(0x50);
    t(3 + 5);
    m(static_cast<std::uint16_t>(0x79 + X)) = m(0x51);
    t(3 + 5);
    A = pushed;
    t(4);
    Y = 2;
    t(2);
    t(8);
    table_ptr(A, Y);
    // Übertrag der letzten Addition in $1063 (BCS bei $0F71 prüft ihn)
    const bool carry = (w16(0x1EE2) + (pushed << 1)) > 0xFFFF;
    s16(0x20, ya());
    t(5);
    X = m(ram::kVoiceNum);
    t(3);
    A = m(static_cast<std::uint16_t>(0x0814 + X));
    t(5);
    m(0x65) = A;
    t(4);
    A ^= 0xFF;
    t(2);
    m(0x66) = A;
    t(4);
    A = m(0x59);
    t(3);
    if (m(ram::kState7) & 0x08) {  // BBS $07.3,$0F52: Stimme in $59 setzen statt löschen
        t(7);
        A |= m(static_cast<std::uint16_t>(0x0814 + X));
        t(5);
    } else {
        t(5);
        A &= m(static_cast<std::uint16_t>(0x081C + X));
        t(5 + 4);
    }
    m(0x59) = A;
    t(4);
    Y = 0;
    t(2);
    const std::uint16_t ins = w16(0x20);
    A = m(ins);
    t(6);
    m(static_cast<std::uint16_t>(tab::kVoiceFlags + X)) = A;
    t(5);
    m(ram::kInstrFlags) = A;
    t(4);
    iow(5, 5, io::kDspAddr, dsp::kPmon);
    A &= 0x20;
    t(2);
    if (!br(A == 0)) {  // BEQ $0F6B: Bit 5 des Instruments schaltet die Tonhöhenmodulation (PMON) ein
        t(5);
        const std::uint8_t r = apu_.io_read(io::kDspData);
        t(1);
        apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r | m(0x65)));
        t(4);
    } else {
        t(5);
        const std::uint8_t r = apu_.io_read(io::kDspData);
        t(1);
        apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r & m(0x66)));
    }
    voice_setup_echo(carry);
    voice_setup_envelopes();
    if (unsupported_) return;
    voice_setup_sound();
}

// $0F6E: Echo-Einstellungen des Instruments (Bit 4) in die DSP-Register, sonst Echo der Stimme aus
void Driver::voice_setup_echo(bool carry) {
    const std::uint16_t ins = w16(ram::kInstr);
    // BBS $07.3,$0FC1; BCS $0FC1: Echo-Einstellungen nur ohne $07.3 und ohne Übertrag aus $1063
    bool skip_echo = true;
    if (m(ram::kState7) & 0x08) {
        t(7);
    } else {
        t(5);
        skip_echo = br(carry);
    }
    if (skip_echo) {
    } else if (m(ram::kInstrFlags) & 0x10) {  // Echo-Einstellungen aus dem Instrument
        t(5);
        if (m(ram::kState8) & 0x01) {  // BBC $08.0,$0F7E: Echo-Satz fest aus $0106 (Kommando $40)
            t(5);
            A = m(0x0106);
            t(4 + 4);
        } else {
            t(7);
            Y = 5;
            t(2);
            A = m(static_cast<std::uint16_t>(ins + 5));
            t(6);
        }
        Y = 0x0C;
        t(2);
        t(8);
        table_ptr(A, Y);
        Y = 0;
        t(2);
        for (;;) {
            A = m(static_cast<std::uint16_t>(0x0824 + Y));
            t(5);
            iow(4, 4, io::kDspAddr, A);
            A = m(static_cast<std::uint16_t>(w16(ram::kTable) + Y));
            t(6);
            t(2);  // CMP Y,#$01
            bool store = br(Y == 1);
            bool keep = false;
            if (!store) {
                t(2);  // CMP Y,#$03
                keep = br(Y == 3);
                if (!keep) {
                    t(2);  // CMP Y,#$02
                    store = !br(Y != 2);
                }
            }
            if (store) {
                m(static_cast<std::uint16_t>(0x0243 + Y)) = A;
                t(6);
                t(4);                      // CMP A,$023B
                if (!br(A < m(0x023B))) {  // BCC $0FA7: höchstens die Echo-Lautstärke $023B
                    A = m(0x023B);
                    t(4);
                }
                keep = true;
            }
            if (keep) {
                m(static_cast<std::uint16_t>(0x0237 + Y)) = A;
                t(6 + 4);
            } else {
                iow(4, 4, io::kDspData, A);
            }
            ++Y;
            t(2 + 2);
            if (!br(Y < 0x0C)) break;
        }
        iow(5, 5, io::kDspAddr, dsp::kEon);
        t(5);  // OR $F3,$65: Echo an
        {
            const std::uint8_t r = apu_.io_read(io::kDspData);
            t(1);
            apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r | m(0x65)));
        }
        t(4);
    } else {
        t(7);
        iow(5, 5, io::kDspAddr, dsp::kEon);
        t(5);  // AND $F3,$66: Echo aus
        const std::uint8_t r = apu_.io_read(io::kDspData);
        t(1);
        apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r & m(0x66)));
    }
}

// $0FC1: Lautstärke- und Tonhöhen-Hüllkurve des Instruments
void Driver::voice_setup_envelopes() {
    const std::uint16_t ins = w16(ram::kInstr);
    mark(0x0FC1);
    A = m(ram::kVoiceNum);
    t(3 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    Y = 1;
    t(2);
    A = m(static_cast<std::uint16_t>(ins + 1));
    t(6);
    if (!(m(ram::kInstrFlags) & 0x01)) {
        t(5);
        X = m(ram::kVoiceNum);
        t(3);
        m(static_cast<std::uint16_t>(0x0123 + X)) = A;
        t(6 + 3);
    } else {
        t(7);
        Y = 4;
        t(2);
        t(8);
        table_ptr(A, Y);
        m(0x0D) = m(0x0F);
        t(5);
        t(8);
        lfo_setup();
        if (unsupported_) return;
    }
    A = static_cast<std::uint8_t>(m(ram::kVoiceNum) + 0x08);
    t(3 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    if (m(ram::kInstrFlags) & 0x04) {  // BBC $4F.2,$0FFF: zweite Hüllkurve (Tonhöhe) aus dem Instrument
        t(5);
        Y = 3;
        t(2);
        A = m(static_cast<std::uint16_t>(w16(0x20) + 3));
        t(6);
        Y = 6;
        t(2);
        t(8);
        table_ptr(A, Y);
        m(0x0D) = m(0x10);
        t(5);
        m(ram::kState8) |= 0x04;
        t(4);
        t(8);
        lfo_setup();
        if (unsupported_) return;
        m(ram::kState8) &= static_cast<std::uint8_t>(~0x04);
        t(4);
    } else {
        t(7);
    }
}

// $0FFF: Panorama und Sample des Instruments, Stimme zum Anschlag vormerken
void Driver::voice_setup_sound() {
    const std::uint16_t ins = w16(ram::kInstr);
    A = static_cast<std::uint8_t>(m(ram::kVoiceNum) + 0x18);
    t(3 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    if (m(ram::kState7) & 0x08) {  // BBS $07.3,$1060: nur Hüllkurven übernehmen, Stimme nicht neu anschlagen
        t(7);
        m(ram::kState7) &= static_cast<std::uint8_t>(~0x08);
        t(4 + 5);
        return;
    }
    t(5);
    Y = 4;
    t(2);
    A = m(static_cast<std::uint16_t>(ins + 4));
    t(6);
    if (m(ram::kInstrFlags) & 0x08) {  // BBS $4F.3,$1018: Panorama-Hüllkurve aus dem Instrument
        t(7);
        Y = 8;
        t(2);
        t(8);
        table_ptr(A, Y);
        m(0x0D) = m(0x11);
        t(5);
        t(8);
        lfo_setup();
        if (unsupported_) return;
        Y = m(ram::kVoiceField);
        t(3);
        A = m(static_cast<std::uint16_t>(0x04E3 + Y));
        t(5);
        // Richtung der Panorama-Hüllkurve ($03C3+Y) wechselt bei jedem Anschlag, wenn $04E3+Y gesetzt ist
        bool flip = !br(A == 0);  // BEQ $1034
        if (flip) {
            A = m(static_cast<std::uint16_t>(0x03C3 + Y));
            t(5);
            flip = !br(A != 0);  // BNE $1034
        }
        A = flip ? 0xFF : 0x00;
        t(flip ? 2 + 3 : 2);
        m(static_cast<std::uint16_t>(0x03C3 + Y)) = A;
        t(6);
    } else {
        t(5);
        X = m(ram::kVoiceNum);
        t(3);
        m(static_cast<std::uint16_t>(0xFCE4 + X)) = A;  // Panorama
        t(6 + 3);
    }
    A = static_cast<std::uint8_t>(m(ram::kVoiceNum) + 0x10);
    t(3 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    Y = 2;
    t(2);
    A = m(static_cast<std::uint16_t>(ins + 2));
    t(6);
    if (m(ram::kInstrFlags) & 0x02) {  // BBS $4F.1,$104F: Sample-Folge (dritte Hüllkurve) aus dem Instrument
        t(7);
        Y = 0x0A;
        t(2);
        t(8);
        table_ptr(A, Y);
        m(0x0D) = m(0x0E);
        t(5);
        t(8);
        lfo_setup();
        if (unsupported_) return;
    } else {
        t(5);
        X = m(ram::kVoiceNum);
        t(3);
        m(static_cast<std::uint16_t>(0xFCEC + X)) = A;  // Sample
        t(6 + 3);
    }
    m(0x5E) |= m(0x65);
    t(6);
    m(0x58) |= m(0x65);
    t(6);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x08);
    t(4 + 5);
}

// $11AC: Software-Hüllkurve der Stimme $2D aufsetzen, Daten über $29/$2A
void Driver::lfo_setup() {
    mark(0x11AC);
    t(8);
    poll();
    X = m(ram::kVoiceField);
    t(3);
    const std::uint16_t p = w16(ram::kTable);
    Y = 7;
    t(2);
    m(static_cast<std::uint16_t>(0x04E3 + X)) = m(static_cast<std::uint16_t>(p + 7));
    t(6 + 6);
    static const std::uint16_t dst[] = {0x0403, 0x04C3, 0x0423, 0x0443, 0x0483, 0x0463};
    t(2 + 2);
    for (int i = 0; i < 6; ++i) {
        m(static_cast<std::uint16_t>(dst[i] + X)) = m(static_cast<std::uint16_t>(p + 5 - i));
        t(6 + 6);
        if (i < 5) t(2);
    }
    Y = m(ram::kVoiceField);
    t(3);
    {
        const int lo = m(ram::kTable) + 8;
        A = static_cast<std::uint8_t>(lo);
        t(3 + 2 + 2);
        m(static_cast<std::uint16_t>(0x0543 + Y)) = A;
        t(6);
        A = static_cast<std::uint8_t>(m(ram::kTable + 1) + (lo > 0xFF ? 1 : 0));
        t(3 + 2);
        m(static_cast<std::uint16_t>(0x0563 + Y)) = A;
        t(6);
    }
    A = m(static_cast<std::uint16_t>(0x0423 + Y));
    t(5);
    X = 0;
    t(2);
    Y = m(0x0D);
    t(3);
    if (!br(Y == 0)) {  // BEQ $121A: Faktor $0D skaliert den Wert, (A * $0D) >> 5, höchstens $FF
        mul_ya(A, Y);
        t(9);
        m(ram::kTemp) = Y;
        t(4);
        m(ram::kTemp + 1) = A;
        t(4);
        X = 5;
        t(2);
        do {
            const bool c = m(ram::kTemp) & 1;
            m(ram::kTemp) = static_cast<std::uint8_t>(m(ram::kTemp) >> 1);
            t(4);
            A = static_cast<std::uint8_t>(A >> 1 | (c ? 0x80 : 0));
            t(2);
            --X;
            t(2);
        } while (br(X != 0));
        Y = m(ram::kTemp);
        t(3 + 2);
        if (br(Y != 0)) {  // BNE $1212
            X = 1;
            t(2);
            A = 0xFF;
            t(2 + 4);
        } else {
            t(2);              // CMP A,#$00
            if (br(A == 0)) {  // BEQ $1218
                X = A;
                t(2);
                ++A;
                t(2);
            } else {
                X = m(ram::kTemp + 1);
                t(3 + 4);
            }
        }
    }
    Y = m(ram::kVoiceField);
    t(3);
    m(static_cast<std::uint16_t>(0x0423 + Y)) = A;
    t(6);
    const std::uint8_t keep_a = A;
    A = static_cast<std::uint8_t>((X ^ 0xFF) | 0xE0);
    t(2 + 2 + 2);
    m(static_cast<std::uint16_t>(0x03A3 + Y)) = A;
    t(6);
    A = 0xFF;
    t(2);
    m(static_cast<std::uint16_t>(0x03E3 + Y)) = A;
    t(6);
    t(8);
    poll();
    (void)keep_a;
    X = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x0443 + Y));
    t(5);
    Y = A;
    t(2);
    A = X;
    t(2);
    mul_ya(A, Y);
    t(9);
    s16(0x47, ya());
    t(5);
    if (!(m(ram::kState7) & 0x01)) {
        t(5);
        set_ya(w16(0x05));
        t(5);
        s16(0x47, ya());
        t(5 + 4);
    } else {
        t(7);
        set_ya(w16(0x50));
        t(5);
        const std::uint16_t sub = w16(0x47);
        const bool nb = ya() >= sub;
        set_ya(static_cast<std::uint16_t>(ya() - sub));
        t(5);
        if (!br(nb)) {  // BCS $1249
            set_ya(w16(0x50));
            t(5);
        }
        m(0x48) = Y;
        t(4);
    }
    Y = m(ram::kVoiceField);
    t(3);
    m(static_cast<std::uint16_t>(0x0583 + Y)) = A;
    t(6);
    A = m(0x48);
    t(3);
    m(static_cast<std::uint16_t>(0x05A3 + Y)) = A;
    t(6);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x0423 + Y)) + 1);
    t(5 + 2);
    if (!br(A != 0)) {  // BNE $125C: höchstens $FF
        --A;
        t(2);
    }
    m(static_cast<std::uint16_t>(0x0503 + Y)) = A;
    t(6);
    t(2);  // CMP A,#$03
    if (!br(A >= 0x03)) {
        A = 0;
        t(2);
        m(static_cast<std::uint16_t>(0x04C3 + Y)) = 0;
        t(6);
    }
    A = 1;
    t(2);
    m(static_cast<std::uint16_t>(0x04A3 + Y)) = A;
    t(6);
    A = 0;
    t(2);
    m(static_cast<std::uint16_t>(0x0523 + Y)) = 0;
    t(6);
    m(static_cast<std::uint16_t>(0xFF44 + Y)) = 0;
    t(6);
    m(static_cast<std::uint16_t>(0xFF64 + Y)) = 0;
    t(6);
    m(0x37) = 0;
    t(4);
    t(3);  // JMP $134E
    env_tail();
}

// $127C: Software-Hüllkurve der Stimme $2D einen Schritt weiter; Ergebnis A = Lautstärke. Ein Teiler ($03A3/$03E3+Y)
// bestimmt, in welchen Ticks die Hüllkurve weiterläuft; $0503+Y zählt die Ticks bis zum nächsten Datenpunkt.
void Driver::env_step() {
    mark(0x127C);
    Y = m(ram::kVoiceField);
    t(3);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x20);
    t(4);
    A = m(static_cast<std::uint16_t>(0x04C3 + Y));
    t(5);
    m(0x37) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0x04A3 + Y));
    t(5);
    if (br(A == 0)) {  // BEQ $12CC: Hüllkurve steht
        env_hold();
        return;
    }
    const int sum = m(static_cast<std::uint16_t>(0x03A3 + Y)) + m(static_cast<std::uint16_t>(0x03E3 + Y));
    A = static_cast<std::uint8_t>(sum);
    t(5 + 2 + 5);
    m(static_cast<std::uint16_t>(0x03E3 + Y)) = A;
    t(6);
    if (br(sum < 0x100)) {  // BCC $12AE: in diesem Tick nicht weiter
        m(0x37) = 0;
        t(5 + 4 + 3);
        env_tail();
        return;
    }
    A = m(static_cast<std::uint16_t>(0x0503 + Y));
    t(5);
    m(0x38) = A;
    t(4);
    bool reload = br(A == 0);  // BEQ $12A0
    if (!reload) {
        --A;
        t(2);
        reload = !br(A != 0);  // BNE $12A3
    }
    if (reload) {
        A = m(static_cast<std::uint16_t>(0x0423 + Y));
        t(5);
    }
    m(static_cast<std::uint16_t>(0x0503 + Y)) = A;
    t(6);
    t(5);                       // CMP $38,#$02
    if (!br(m(0x38) < 0x02)) {  // BCC $12B3
        t(3);
        env_tail();
        return;
    }
    env_advance();
}

// $12CC: Hüllkurve steht, letzter Wert ($FF04/$FF24+Y)
void Driver::env_hold() {
    mark(0x12CC);
    m(ram::kState7) |= 0x20;
    t(4);
    const std::uint8_t hi = m(static_cast<std::uint16_t>(0xFF24 + Y));
    t(5 + 4);
    A = m(static_cast<std::uint16_t>(0xFF04 + Y));
    t(5);
    Y = hi;
    t(4 + 3);
    env_finish();
}

// $12B3: nächster Datenpunkt ($0523+Y); am Ende der Daten halten oder auf den Schleifenpunkt ($0463+Y) springen
void Driver::env_advance() {
    mark(0x12B3);
    Y = m(ram::kVoiceField);
    t(3);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x0523 + Y)) + 1);
    t(5 + 2);
    t(5);                                                      // CMP A,!$0403+Y
    if (!br(A < m(static_cast<std::uint16_t>(0x0403 + Y)))) {  // BCC $12D9
        --A;
        t(2);
        t(5);                                                       // CMP A,!$0483+Y
        if (!br(A != m(static_cast<std::uint16_t>(0x0483 + Y)))) {  // BNE $12C7
            t(3);                                                   // JMP $1348
            env_loop();
            return;
        }
        A = 0;
        t(2);
        m(static_cast<std::uint16_t>(0x04A3 + Y)) = 0;
        t(6);
        env_hold();
        return;
    }
    m(static_cast<std::uint16_t>(0x0523 + Y)) = A;
    t(6);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x05A3 + Y)) |
                                  m(static_cast<std::uint16_t>(0x0583 + Y)));
    t(5 + 5);
    if (br(A == 0)) {  // BEQ $134E
        env_tail();
        return;
    }
    env_release();
}

// $12E4: Haltezeit ($0583/$05A3+Y) herunterzählen; Stimme losgelassen ($0246+X) beendet sie sofort
void Driver::env_release() {
    X = m(ram::kVoice);
    t(3);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kVoiceCtl + X)) & 0x02);
    t(5 + 2);
    bool at_1332 = false;
    if (!br(A == 0)) {  // BEQ $1311
        A = 1;
        t(2);
        t(4);  // CMP A,$6F+X
        bool clear = false;
        if (!br(A != m(static_cast<std::uint16_t>(tab::kVoiceState + X)))) {  // BNE $12F6
            clear = br(m(ram::kState7) & 0x10, 5, 7);                         // BBS $07.4,$12FF: Musik angehalten
        }
        if (!clear) {  // $12F6
            Y = m(ram::kVoice);
            t(3);
            A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kVoiceCtl + Y)) & 0x01);
            t(5 + 2);
            clear = !br(A == 0);  // BEQ $133C
        }
        if (clear) {  // $12FF; Y ist hier je nach Weg $2D oder $28 wie im Original
            A = 0;
            t(2);
            m(static_cast<std::uint16_t>(0x0078 + Y)) = 0;
            t(6);
            m(static_cast<std::uint16_t>(0x0079 + Y)) = 0;
            t(6);
            Y = m(ram::kVoiceField);
            t(3);
            m(static_cast<std::uint16_t>(0x0583 + Y)) = 0;
            t(6);
            m(static_cast<std::uint16_t>(0x05A3 + Y)) = 0;
            t(6 + 4);
            at_1332 = true;
        }
    } else {
        mark(0x1311);
        const int lo = m(static_cast<std::uint16_t>(0x0583 + Y)) - m(static_cast<std::uint16_t>(0x0423 + Y));
        A = static_cast<std::uint8_t>(lo);
        t(5 + 2 + 5);
        m(static_cast<std::uint16_t>(0x0583 + Y)) = A;
        t(6);
        m(0x47) = A;
        t(4);
        const int hi = m(static_cast<std::uint16_t>(0x05A3 + Y)) - (lo < 0 ? 1 : 0);
        A = static_cast<std::uint8_t>(hi);
        t(5 + 2);
        if (!br(hi >= 0)) {  // BCS $132B: unter null -> 0
            A = 0;
            t(2);
            m(static_cast<std::uint16_t>(0x0583 + Y)) = 0;
            t(6);
            m(0x47) = 0;
            t(4);
        }
        m(static_cast<std::uint16_t>(0x05A3 + Y)) = A;
        t(6);
        A |= m(0x47);
        t(3);
        at_1332 = !br(A != 0);  // BNE $133C
    }
    if (at_1332) {
        mark(0x1332);
        A = m(static_cast<std::uint16_t>(0x0483 + Y));
        t(5 + 5);
        if (br(A < m(static_cast<std::uint16_t>(0x0403 + Y)))) {  // BCC $134B
            m(static_cast<std::uint16_t>(0x0523 + Y)) = A;
            t(6);
            env_tail();
            return;
        }
        m(ram::kState7) |= 0x20;
        t(4);
    }
    mark(0x133C);
    Y = m(ram::kVoiceField);
    t(3);
    A = m(static_cast<std::uint16_t>(0x0523 + Y));
    t(5 + 5);
    const std::uint8_t lim = m(static_cast<std::uint16_t>(0x0483 + Y));
    if (br(A < lim) || br(A == lim)) {  // BCC $134E; BEQ $134E
        env_tail();
        return;
    }
    env_loop();
}

// $1348: auf den Schleifenpunkt der Hüllkurve ($0463+Y) zurück
void Driver::env_loop() {
    A = m(static_cast<std::uint16_t>(0x0463 + Y));
    t(5);
    m(static_cast<std::uint16_t>(0x0523 + Y)) = A;
    t(6);
    env_tail();
}

// $134E
void Driver::env_tail() {
    mark(0x134E);
    Y = m(ram::kVoiceField);
    t(3);
    X = m(0x37);
    t(3);
    bool step_from_33 = false;
    if (!br(X == 0)) {
        t(5);  // CMP $38,#$03
        if (!br(m(0x38) < 0x03)) {
            m(0x33) = m(static_cast<std::uint16_t>(0xFF04 + Y));
            t(5 + 4);
            m(0x34) = m(static_cast<std::uint16_t>(0xFF24 + Y));
            t(5 + 4);
            m(0x35) = m(static_cast<std::uint16_t>(0xFF44 + Y));
            t(5 + 4);
            m(0x36) = m(static_cast<std::uint16_t>(0xFF64 + Y));
            t(5 + 4 + 3);
            step_from_33 = true;
        }
    }
    if (!step_from_33) {
        mark(0x1370);
        m(0x2B) = m(static_cast<std::uint16_t>(0x0543 + Y));
        t(5 + 4);
        m(0x2C) = m(static_cast<std::uint16_t>(0x0563 + Y));
        t(5 + 4);
        A = m(static_cast<std::uint16_t>(0x0523 + Y));
        t(5);
        Y = A;
        t(2);
        if (m(ram::kState8) & 0x04) {  // BBS $08.2,$1388: Tonhöhen-Hüllkurve, 16-Bit-Werte statt Byte * $40
            t(7);
            Y = 2;
            t(2);
            mul_ya(A, Y);
            t(9);
            s16(0x2B, static_cast<std::uint16_t>(ya() + w16(0x2B)));
            t(5 + 5);
            Y = 1;
            t(2);
            const std::uint8_t hi = m(static_cast<std::uint16_t>(w16(0x2B) + 1));
            t(6 + 2 + 4);  // MOV A,[$2B]+Y; DEC Y; PUSH A
            A = m(w16(0x2B));
            t(6);
            Y = hi;
            t(4);  // POP Y
        } else {
            t(5);
            A = m(static_cast<std::uint16_t>(w16(0x2B) + Y));
            t(6);
            Y = 0x40;
            t(2);
            mul_ya(A, Y);
            t(9 + 4);
        }
        X = m(0x37);
        t(3);
        bool direct = br(X == 0);
        if (!direct) {
            t(5);  // CMP $38,#$02
            direct = br(m(0x38) == 0x02);
        }
        if (direct) {
            mark(0x13F1);
            s16(0x33, ya());
            t(5);
            Y = m(ram::kVoiceField);
            t(3);
            m(static_cast<std::uint16_t>(0xFF04 + Y)) = A;
            t(6);
            A = m(0x34);
            t(3);
            m(static_cast<std::uint16_t>(0xFF24 + Y)) = A;
            t(6);
            set_ya(w16(0x33));
            t(5);
            env_finish();
            return;
        }
        // Verlauf: Abstand zum Ziel durch die Schrittzahl teilen
        s16(ram::kTemp, ya());
        t(5);
        Y = m(ram::kVoiceField);
        t(3);
        m(0x34) = m(static_cast<std::uint16_t>(0xFF24 + Y));
        t(5 + 4);
        m(0x33) = m(static_cast<std::uint16_t>(0xFF04 + Y));
        t(5 + 4);
        Y = m(0x34);
        t(3);
        A = m(0x33);
        t(2);  // SETC
        const std::uint16_t cur = ya(), sub = w16(ram::kTemp);
        const bool nb = cur >= sub;
        s16(0x35, static_cast<std::uint16_t>(cur - sub));
        t(5 + 5);
        A = nb ? 1 : 0;
        t(2 + 2);
        m(ram::kTemp) = A;
        t(4);
        if (!br(A != 0)) {
            m(0x35) ^= 0xFF;
            t(5);
            m(0x36) ^= 0xFF;
            t(5);
            s16(0x35, static_cast<std::uint16_t>(w16(0x35) + 1));
            t(6);
        }
        Y = m(ram::kVoiceField);
        t(3);
        A = m(static_cast<std::uint16_t>(0x0423 + Y));
        t(5);
        X = A;
        t(2);
        set_ya(w16(0x35));
        t(5);
        t(8);
        div16(X);
        if (unsupported_) return;
        m(0x35) = A;
        t(4);
        m(0x36) = X;
        t(4);
        t(5);  // CMP $3A,#$01
        if (!br(m(ram::kTemp) != 0x01)) {
            m(0x35) ^= 0xFF;
            t(5);
            m(0x36) ^= 0xFF;
            t(5);
            s16(0x35, static_cast<std::uint16_t>(w16(0x35) + 1));
            t(6);
        }
        Y = m(ram::kVoiceField);
        t(3);
        A = m(0x35);
        t(3);
        m(static_cast<std::uint16_t>(0xFF44 + Y)) = A;
        t(6);
        A = m(0x36);
        t(3);
        m(static_cast<std::uint16_t>(0xFF64 + Y)) = A;
        t(6);
    }
    mark(0x13ED);
    set_ya(static_cast<std::uint16_t>(w16(0x33) + w16(0x35)));
    t(5 + 5);
    mark(0x13F1);
    s16(0x33, ya());
    t(5);
    Y = m(ram::kVoiceField);
    t(3);
    m(static_cast<std::uint16_t>(0xFF04 + Y)) = A;
    t(6);
    A = m(0x34);
    t(3);
    m(static_cast<std::uint16_t>(0xFF24 + Y)) = A;
    t(6);
    set_ya(w16(0x33));
    t(5);
    env_finish();
}

// $13FF: Wert / 64
void Driver::env_finish() {
    mark(0x13FF);
    if (m(ram::kState8) & 0x04) {  // BBS $08.2,$1409: Tonhöhen-Hüllkurve ohne Teilung
        t(7 + 5);
        return;
    }
    t(5);
    X = 0x40;
    t(2);
    div_ya(A, Y, X);
    t(12);
    Y = 0;
    t(2);
    s16(0x33, ya());
    t(5 + 5);
}

// $140A: YA / X (16 durch 8 Bit), Ergebnis A (niedrig), X (hoch); Hilfsvariablen auf Seite 1
void Driver::div16(std::uint8_t xv) {
    mark(0x140A);
    X = xv;
    t(2);
    if (!br(X != 0)) {
        unsupported(0x140E);
        return;
    }
    t(2);  // SETP
    m(0x0101) = Y;
    t(4);
    t(3);  // CMP X,$01
    const std::uint8_t hi = m(0x0101);
    if (!br(X == hi) && br(X >= hi)) {
        div_ya(A, Y, X);
        t(12);
        X = 0;
        t(2 + 2 + 5);
        return;
    }
    m(0x0100) = A;
    t(4);
    A = Y;
    t(2);
    Y = 0;
    t(2);
    div_ya(A, Y, X);
    t(12);
    m(0x0102) = A;
    t(4);
    Y = A;
    t(2);
    A = X;
    t(2);
    mul_ya(A, Y);
    t(9);
    m(0x0103) = A;
    t(4);
    A = static_cast<std::uint8_t>(m(0x0101) - m(0x0103));
    t(3 + 2 + 3);
    Y = A;
    t(2);
    A = m(0x0100);
    t(3);
    div_ya(A, Y, X);
    t(12);
    X = m(0x0102);
    t(3 + 2 + 5);
}

}  // namespace audio
}  // namespace evermore
