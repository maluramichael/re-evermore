// Nachbau des Soundtreibers, Teil 3: Sequenzer (Spuren, Ereignisse, Noten, Schleifen).
// Schreibweise wie in driver.cpp (Taktzahl je Originalbefehl, Zugriffe auf den Takt genau).
//
// Spurformat (Lieddaten im Ton-RAM): Byte $80-$BF Note (Tonhöhe = Byte - $60, danach ein Byte Dauer in
// Sequenzer-Ticks), $C0-$DF Pause (Byte - $BF Ticks), $E0-$FF Befehle über die Sprungtabelle $1C51 (die hier
// nachgebauten: $EF Note mit eigenem Tonhöhenbyte, $F0 Spurende, $F2 Lautstärke, $F3 Priorität, $F5 Instrument,
// $F6 Schleifenanfang, $F8/$FD/$FF feste Pausen, $FA Tempo-Schritt, $FB Panorama).
#include "audio/driver.h"
#include "audio/driver_ram.h"

namespace evermore::audio {

// $16F0: Sequenzer-Tick (Timer 1): Spuren in Prioritätsreihenfolge abarbeiten
void Driver::seq_tick() {
    mark(0x16F0);
    t(8);
    seq_priority();
    if (unsupported_) return;
    m(0x8A) = 0;
    t(5);
    A = m(0x89);
    t(3);
    if (br(A == 0)) {
        t(5);
        return;
    }
    A = static_cast<std::uint8_t>(m(0x88) - 1);
    t(3 + 2);
    m(ram::kTrack) = A;
    t(4);
    for (;;) {
        mark(0x16FF);
        t(8);
        poll();
        X = m(0x8A);
        t(3);
        A = m(static_cast<std::uint16_t>(0x0107 + X));
        t(5);
        if (br((A & 0x80) != 0)) {  // BMI $1713: empty place, the list holds 20 tracks and the song has more
            if (!seq_next()) break;
            continue;
        }
        X = A;
        t(2);
        m(ram::kTrack) = A;
        t(4);
        A = m(static_cast<std::uint16_t>(tab::kTrackState + X));
        t(5);
        X = A;
        t(2);
        t(6);  // JMP [$1DF4+X]
        const std::uint16_t target = w16(static_cast<std::uint16_t>(0x1DF4 + X));
        if (target == 0x1746) {  // Spur wartet
            mark(0x1746);
            t(8);
            poll();
            X = m(ram::kTrack);
            t(3);
            --m(static_cast<std::uint16_t>(tab::kTrackWait + X));
            t(5);
            if (!br(m(static_cast<std::uint16_t>(tab::kTrackWait + X)) != 0)) {
                A = 4;
                t(2);
                m(static_cast<std::uint16_t>(tab::kTrackState + X)) = A;
                t(6 + 3);
                seq_track(X);
            }
        } else if (target == 0x1856) {
            seq_track(X);
        } else if (target == 0x173B) {
            if (seq_slide_wait()) seq_track(X);
        } else if (target != 0x1713) {
            // The table has five states. $17E8 is never seen here, the slide leaves it within the same tick. Any other
            // target means that the track state was overwritten: the original runs data as code there
            // (Sound::effect_missing).
            unsupported(target);
        }
        if (unsupported_) return;
        if (!seq_next()) break;
    }
    t(5);
}

// $1713: next place of the track list; false after the last one
bool Driver::seq_next() {
    mark(0x1713);
    ++m(0x8A);
    t(4);
    t(6);  // CMP $8A,$88
    return br(m(0x8A) != m(0x88));
}

// $176A: Spuren nach Priorität ($02B2+X) in die Liste $0107 einsortieren, wenn sich etwas geändert hat
void Driver::seq_priority() {
    mark(0x176A);
    if (!(m(ram::kState7) & 0x40)) {
        t(7);
        t(5);
        return;
    }
    t(5);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x40);
    t(4);
    X = m(0x88);
    t(3);
    if (br(X == 0)) {
        unsupported(0x179C);
        return;
    }
    A = 0xFF;
    t(2);
    --X;
    t(2);
    for (;;) {
        m(static_cast<std::uint16_t>(0x0107 + X)) = A;
        t(6);
        --X;
        t(2);
        if (!br(!(X & 0x80))) break;
    }
    X = static_cast<std::uint8_t>(m(0x88) - 1);
    t(3 + 2);
    for (;;) {
        m(ram::kTemp) = 0;
        t(5);
        bool insert = false;
        for (;;) {
            Y = m(ram::kTemp);
            t(3);
            A = m(static_cast<std::uint16_t>(0x0107 + Y));
            t(5);
            if (br((A & 0x80) != 0)) {
                insert = true;
                break;
            }
            Y = A;
            t(2);
            A = m(static_cast<std::uint16_t>(0x02B2 + X));
            t(5 + 5);
            if (br(A >= m(static_cast<std::uint16_t>(0x02B2 + Y)))) {
                insert = true;
                break;
            }
            ++m(ram::kTemp);
            t(4 + 5);
            if (!br(m(ram::kTemp) != 0x14)) break;
        }
        if (insert) {
            Y = m(ram::kTemp);
            t(3 + 4 + 2);  // MOV Y,$3A; PUSH X; SETP
            std::uint8_t xx = X;
            for (;;) {
                A = m(static_cast<std::uint16_t>(0x0107 + Y));
                t(5);
                m(static_cast<std::uint16_t>(0x0107 + Y)) = xx;
                t(5);
                xx = A;
                t(2);
                ++Y;
                t(2 + 2);
                if (!br(A != 0xFF)) break;
            }
            t(4 + 2 + 4);  // POP X; CLRP; BRA $1799
        }
        --X;
        t(2);
        if (!br(!(X & 0x80))) break;
    }
    t(5);
}

// $17B0: Ton der Spur X loslassen
void Driver::seq_release(std::uint8_t xv) {
    mark(0x17B0);
    X = xv;
    A = m(static_cast<std::uint16_t>(0x0627 + X));
    t(5);
    if (br((A & 0x80) != 0)) {
        t(5);
        return;
    }
    Y = A;
    t(2);
    A = static_cast<std::uint8_t>(X | 0x80);
    t(2 + 2 + 5);
    if (br(A != m(static_cast<std::uint16_t>(0x00D2 + Y)))) {
        t(5);
        return;
    }
    A = static_cast<std::uint8_t>(0x01 | m(static_cast<std::uint16_t>(tab::kVoiceCtl + Y)));
    t(2 + 5);
    m(static_cast<std::uint16_t>(tab::kVoiceCtl + Y)) = A;
    t(6);
    A = 1;
    t(2);
    t(8);
    seq_reduce(A, Y);
    if (unsupported_) return;
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x037A + X)) & 0x02);
    t(5 + 2 + 2 + 5);
}

// $171B
void Driver::seq_reduce(std::uint8_t a, std::uint8_t y) {
    m(ram::kTemp) = a;
    t(4);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kVoiceFlags + y)) & 0x80);
    t(5 + 2);
    if (!br(A == 0)) {
        unsupported(0x1724);
        return;
    }
    A = m(static_cast<std::uint16_t>(tab::kVoiceState + y));
    t(5 + 3);
    if (!br(A != m(ram::kTemp))) {
        A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x0012 + y)) >> 1);
        t(5 + 2);
        m(static_cast<std::uint16_t>(0x0012 + y)) = A;
        t(6);
    }
    t(5);
}

// $17D3: Y = X*5 + A (Platz in den Schleifentabellen), auch nach $02
std::uint8_t Driver::seq_idx5(std::uint8_t a) {
    m(0x02) = a;
    t(4);
    A = X;
    t(2);
    Y = 5;
    t(2);
    mul_ya(A, Y);
    t(9);
    A = static_cast<std::uint8_t>(A + m(0x02));
    t(2 + 3);
    Y = A;
    t(2);
    m(0x02) = Y;
    t(4 + 5);
    return Y;
}

// $1A27: nächstes Byte der Spur $8B
std::uint8_t Driver::seq_byte() {
    t(8);
    poll();
    X = m(ram::kTrack);
    t(3);
    return seq_byte_x();
}

// $1A2C: liest über einen selbstverändernden Befehl bei $1A36 (die Adresse wird nach $1A37/$1A38 geschrieben)
std::uint8_t Driver::seq_byte_x() {
    A = m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X));
    t(4);
    m(0x1A37) = A;
    t(5);
    A = m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X));
    t(4);
    m(0x1A38) = A;
    t(5);
    A = m(w16(0x1A37));
    t(4);
    ++m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X));
    t(5);
    if (!br(m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X)) != 0)) {
        ++m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X));
        t(5);
    }
    t(5);
    return A;
}

// $1A7F: A mit den zwei nächsten Spurbytes (16 Bit, Festkomma) multiplizieren
std::uint16_t Driver::seq_mul_ya(std::uint8_t a, std::uint8_t) {
    const std::uint8_t sx = X;
    t(4);  // PUSH X
    Y = a;
    t(2);
    const std::uint8_t sy = Y;
    t(4);  // PUSH Y
    t(8);
    A = seq_byte();
    Y = sy;
    mul_ya(A, Y);
    t(9);
    s16(ram::kTemp, ya());
    t(5);
    Y = sy;
    t(4);  // POP Y
    t(8);
    A = seq_byte();
    Y = sy;
    mul_ya(A, Y);
    t(9);
    const std::uint8_t py = Y;
    t(4);  // PUSH Y
    const bool c1 = (m(ram::kTemp) & 0x80) != 0;
    m(ram::kTemp) = static_cast<std::uint8_t>(m(ram::kTemp) << 1);
    t(4);
    const int s1 = A + m(ram::kTemp + 1) + (c1 ? 1 : 0);
    A = static_cast<std::uint8_t>(s1);
    t(3);
    X = A;
    t(2);
    A = py;
    t(4);  // POP A
    A = static_cast<std::uint8_t>(A + (s1 > 0xFF ? 1 : 0));
    t(2);
    Y = A;
    t(2);
    bool saturate = br(Y != 0);  // BNE $1A9C
    if (!saturate) {
        A = X;
        t(2);
        saturate = !br(!(A & 0x80));  // BPL $1A9E
    }
    if (saturate) {  // Ergebnis über $7F: $7F
        A = 0x7F;
        t(2);
    }
    X = sx;
    t(4 + 5);
    return A;
}

// Sequenzbefehle, die nur Parameter der Spur X setzen und mit JMP $1856 weiterlesen. Gibt false zurück, wenn die
// Spur danach wartet (Pause) oder der Befehl nicht nachgebaut ist.
bool Driver::seq_command(std::uint16_t target) {
    // Befehle mit einem Parameterbyte, das in eine Tabelle je Spur geht ($xxxx+X), danach BRA $1BD0 oder $1C2C
    struct Store {
        std::uint16_t handler, table;
        int bra;  // Takte der Sprünge bis $1856 (BRA, ggf. weiteres BRA, JMP)
    };
    static constexpr Store kStores[] = {
        {0x1BFA, 0x028A, 4 + 3},      // $ED
        {0x1C16, 0x0316, 4 + 3},      // $E1
        {0x1C26, 0x0352, 4 + 3},      // $E2
        {0x1C2E, 0x032A, 4 + 4 + 3},  // $E4
        {0x1C36, 0x033E, 4 + 4 + 3},  // $E3
    };
    for (const Store& st : kStores) {
        if (st.handler != target) continue;
        t(8);
        A = seq_byte();
        m(static_cast<std::uint16_t>(st.table + X)) = A;
        t(6 + st.bra);
        return true;
    }
    switch (target) {
        case 0x1BE2:  // $E0: zwei Bytes nach $02EE/$0302+X
            t(8);
            A = seq_byte();
            m(static_cast<std::uint16_t>(0x02EE + X)) = A;
            t(6);
            t(8);
            A = seq_byte();
            m(static_cast<std::uint16_t>(0x0302 + X)) = A;
            t(6 + 4 + 3);
            return true;
        case 0x1C43:  // $F7: zwei Bytes nach $0663/$0677+X
            t(8);
            A = seq_byte();
            m(static_cast<std::uint16_t>(0x0663 + X)) = A;
            t(6);
            t(8);
            A = seq_byte();
            m(static_cast<std::uint16_t>(0x0677 + X)) = A;
            t(6 + 4 + 4 + 3);
            return true;
        case 0x1A53:  // $E5: drei Bytes nach $05EB/$05FF/$0613+X
            for (std::uint16_t table : {std::uint16_t{0x05EB}, std::uint16_t{0x05FF}, std::uint16_t{0x0613}}) {
                t(8);
                A = seq_byte();
                m(static_cast<std::uint16_t>(table + X)) = A;
                t(6);
            }
            t(4 + 3);
            return true;
        case 0x1A47:  // $E6: $05EB+X = 8, $05FF+X = X
            A = 0x08;
            t(2);
            m(static_cast<std::uint16_t>(0x05EB + X)) = A;
            t(6);
            A = X;
            t(2);
            m(static_cast<std::uint16_t>(0x05FF + X)) = A;
            t(6 + 3);
            return true;
        case 0x1A40:  // $E9: $0C
            t(8);
            A = seq_byte();
            m(0x0C) = A;
            t(4 + 4 + 3);
            return true;
        case 0x1A74:  // $F1: Lautstärke der Spur mit 16-Bit-Faktor skalieren
            A = m(static_cast<std::uint16_t>(tab::kTrackVolume + X));
            t(5);
            t(8);
            A = static_cast<std::uint8_t>(seq_mul_ya(A, 0));
            m(static_cast<std::uint16_t>(tab::kTrackVolume + X)) = A;
            t(6 + 4 + 3);
            return true;
        case 0x1C02:  // $FC: $07.3
            m(ram::kState7) |= 0x08;
            t(4 + 4 + 3);
            return true;
        case 0x1C06:  // $F4: $07.7
            m(ram::kState7) |= 0x80;
            t(4 + 4 + 3);
            return true;
        case 0x1BC8:  // $EA: Note der Spur loslassen
            t(8);
            seq_release(X);
            t(4 + 3);
            return !unsupported_;
        case 0x1BCD:  // $F9: Spur neu aufsetzen
            t(8);
            track_init();
            t(3);
            return !unsupported_;
        case 0x1757:  // $EC: release the note, then slide
            t(8);
            seq_release(X);
            if (unsupported_) return false;
            mark(0x175A);
            [[fallthrough]];
        case 0x175A:  // $EB: slide
            A = 0;
            t(2);
            m(static_cast<std::uint16_t>(0x02C6 + X)) = 0;
            t(6);
            m(static_cast<std::uint16_t>(0x02DA + X)) = 0;
            t(6);
            return seq_slide_start();
        case 0x1C3E:  // $E7
            t(8);
            unsupported(0x1CE2);
            return false;
        default:
            unsupported(target);
            return false;
    }
}

// $1856 und folgende: Ereignisse der Spur X lesen, bis eine Note oder Pause die Spur warten lässt
// $1AC6: Befehl $F5, Instrument der Spur X (in Schleifen nur beim ersten Durchgang); false, wenn der Pfad nicht
// nachgebaut ist.
bool Driver::seq_instrument() {
    t(8);
    A = seq_byte();
    m(static_cast<std::uint16_t>(0x05D7 + X)) = A;
    t(6);
    A = m(static_cast<std::uint16_t>(0x024E + X));
    t(5 + 2);
    if (!br(A == 0x05)) {
        t(8);
        seq_idx5(A);
        m(ram::kPtr) = m(static_cast<std::uint16_t>(0xFD98 + Y));
        t(5 + 4);
        m(ram::kPtr + 1) = m(static_cast<std::uint16_t>(0xFD34 + Y));
        t(5 + 4);
        A = m(static_cast<std::uint16_t>(0xFC04 + Y));
        t(5);
        Y = 9;
        t(2 + 6);  // CMP A,[$00]+Y
        if (!br(A < m(static_cast<std::uint16_t>(w16(ram::kPtr) + 9)))) {
            A = 0;
            t(2);
        }
        ++A;
        t(2);
        Y = m(0x02);
        t(3);
        m(static_cast<std::uint16_t>(0xFC04 + Y)) = A;
        t(6);
        A = static_cast<std::uint8_t>(A + 9);
        t(2 + 2);
        Y = A;
        t(2);
        A = m(static_cast<std::uint16_t>(w16(ram::kPtr) + Y));
        t(6 + 2);
        if (!br(A == 0xFF)) {
            unsupported(0x1AFB);
            return false;
        }
    }
    t(3);
    return true;
}

// $1B01: Befehl $F6, Schleifenanfang der Spur X; false, wenn der Pfad nicht nachgebaut ist.
bool Driver::seq_loop_start() {
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x024E + X)) - 1);
    t(5 + 2);
    m(static_cast<std::uint16_t>(0x024E + X)) = A;
    t(6);
    t(8);
    seq_idx5(A);
    m(static_cast<std::uint16_t>(0xFD98 + Y)) = m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X));
    t(4 + 6);
    m(static_cast<std::uint16_t>(0xFD34 + Y)) = m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X));
    t(4 + 6);
    A = 0;
    t(2);
    m(static_cast<std::uint16_t>(0xFC68 + Y)) = 0;
    t(6);
    t(8);
    const std::uint8_t b0 = seq_byte();
    t(4);
    t(8);
    const std::uint8_t b1 = seq_byte_x();
    t(4);
    for (int i = 0; i < 4; ++i) {
        t(8);
        seq_byte_x();
    }
    Y = A;
    t(2);
    t(8);
    const std::uint8_t b6 = seq_byte_x();
    t(4);
    A = Y;
    t(2 + 2);
    const int s0 = A + m(static_cast<std::uint16_t>(0x063B + X));
    m(static_cast<std::uint16_t>(0x063B + X)) = static_cast<std::uint8_t>(s0);
    t(5 + 6);
    A = b6;
    t(4);
    const int s1 = A + m(static_cast<std::uint16_t>(0x064F + X)) + (s0 > 0xFF ? 1 : 0);
    m(static_cast<std::uint16_t>(0x064F + X)) = static_cast<std::uint8_t>(s1);
    t(5 + 6);
    A = m(static_cast<std::uint16_t>(tab::kTrackVolume + X));
    t(5);
    Y = m(0x02);
    t(3);
    m(static_cast<std::uint16_t>(0xFE00 + Y)) = A;
    t(6);
    t(8);
    A = static_cast<std::uint8_t>(seq_mul_ya(A, 0));
    if (unsupported_) return false;
    m(static_cast<std::uint16_t>(tab::kTrackVolume + X)) = A;
    t(6);
    Y = m(0x02);
    t(3);
    A = 0;
    t(2);
    m(static_cast<std::uint16_t>(0xFC04 + Y)) = 0;
    t(6);
    m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X)) = b1;
    t(4 + 5);
    m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X)) = b0;
    t(4 + 5 + 3);
    return true;
}

// $1858: Schleife der Spur X am Ende? true: fertig, hinter die Schleife ($1BC5 JMP $1856, dort neu prüfen), false:
// nächstes Ereignis lesen ($187D), auch nach dem Rücksprung an den Schleifenanfang ($1B82 JMP $187D).
bool Driver::seq_loop_check() {
    X = m(ram::kTrack);
    t(3);
    A = m(static_cast<std::uint16_t>(0x024E + X));
    t(5 + 2);
    if (!br(A == 0x05)) {  // in einer Schleife: Ende erreicht?
        t(8);
        seq_idx5(A);
        m(ram::kPtr) = m(static_cast<std::uint16_t>(0xFD98 + Y));
        t(5 + 4);
        m(ram::kPtr + 1) = m(static_cast<std::uint16_t>(0xFD34 + Y));
        t(5 + 4);
        Y = 2;
        t(2);
        A = m(static_cast<std::uint16_t>(w16(ram::kPtr) + 2));
        t(6);
        if (A == m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X))) {
            t(6);
            Y = 3;
            t(2);
            A = m(static_cast<std::uint16_t>(w16(ram::kPtr) + 3));
            t(6);
            if (A != m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X))) {  // CBNE $A3+X,$187D
                t(8);
                return false;
            }
            t(6 + 3);
            // $1B60: Schleifenende
            mark(0x1B60);
            Y = m(0x02);
            t(3);
            A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0xFC68 + Y)) + 1);
            t(5 + 2);
            m(static_cast<std::uint16_t>(0xFC68 + Y)) = A;
            t(6);
            Y = 4;
            t(2);
            A = m(static_cast<std::uint16_t>(w16(ram::kPtr) + 4));
            t(6);
            bool again = br(A == 0);  // BEQ $1B76: Zahl 0 heißt endlos
            if (!again) {
                Y = m(0x02);
                t(3 + 5);
                again = !br(A == m(static_cast<std::uint16_t>(0xFC68 + Y)));
            }
            if (again) {
                // noch einmal: zurück an den Schleifenanfang
                Y = 0;
                t(2);
                m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X)) = m(w16(ram::kPtr));
                t(6 + 5);
                Y = 1;
                t(2);
                m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X)) = m(static_cast<std::uint16_t>(w16(ram::kPtr) + 1));
                t(6 + 5 + 3);
                return false;
            }
            // Schleife fertig: Verschiebung zurücknehmen, hinter die Schleife springen
            mark(0x1B85);
            const std::uint16_t lp = w16(ram::kPtr);
            const int d0 = m(static_cast<std::uint16_t>(0x063B + X)) - m(static_cast<std::uint16_t>(lp + 5));
            m(static_cast<std::uint16_t>(0x063B + X)) = static_cast<std::uint8_t>(d0);
            t(5 + 2 + 2 + 6 + 6);
            const int d1 =
                m(static_cast<std::uint16_t>(0x064F + X)) - m(static_cast<std::uint16_t>(lp + 6)) - (d0 < 0 ? 1 : 0);
            m(static_cast<std::uint16_t>(0x064F + X)) = static_cast<std::uint8_t>(d1);
            t(5 + 2 + 6 + 6);
            Y = m(0x02);
            t(3);
            m(static_cast<std::uint16_t>(tab::kTrackVolume + X)) = m(static_cast<std::uint16_t>(0xFE00 + Y));
            t(5 + 6);
            const int l0 = m(ram::kPtr) + 0x0A;
            m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X)) = static_cast<std::uint8_t>(l0);
            t(3 + 2 + 2 + 5);
            m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X)) =
                static_cast<std::uint8_t>(m(ram::kPtr + 1) + (l0 > 0xFF ? 1 : 0));
            t(3 + 2 + 5);
            Y = 9;
            t(2);
            const int l1 = m(static_cast<std::uint16_t>(lp + 9)) + m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X));
            m(static_cast<std::uint16_t>(tab::kTrackPtrLo + X)) = static_cast<std::uint8_t>(l1);
            t(6 + 2 + 4 + 5);
            m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X)) =
                static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kTrackPtrHi + X)) + (l1 > 0xFF ? 1 : 0));
            t(4 + 2 + 5);
            ++m(static_cast<std::uint16_t>(0x024E + X));
            t(5 + 2 + 6 + 3);
            return true;
        }
        t(8);
    }
    return false;
}

void Driver::seq_track(std::uint8_t) {
    std::uint16_t pc = 0x1856;
    for (;;) {
        if (unsupported_) return;
        if (pc == 0x1856) {
            mark(0x1856);
            if (seq_loop_check()) continue;
            // Kein Befehl springt nach $187D zurück, alle nach $1856 ($1754, $1A50, $1AA6, $1AFE, $1B5D, $1BC5, $1BD0);
            // nach $187D führen nur $185D, $1870, $1877 und $1B82, alle in seq_loop_check. Der Wert wird deshalb nie
            // gelesen und hält nur die Adresse des Treibers fest.
            // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
            pc = 0x187D;
        }
        // $187D: Ereignis lesen
        mark(0x187D);
        t(8);
        poll();
        t(8);
        A = seq_byte();
        Y = A;
        t(2 + 2);
        if (!br(Y < 0xE0)) {
            // Befehl über die Sprungtabelle $1C51 (selbstverändernder JMP bei $189B)
            A = static_cast<std::uint8_t>((Y & 0x1F) << 1);
            t(2 + 2 + 2);
            Y = A;
            t(2);
            m(0x189C) = m(static_cast<std::uint16_t>(drv::kOpcodes + Y));
            t(5 + 5);
            m(0x189D) = m(static_cast<std::uint16_t>(0x1C52 + Y));
            t(5 + 5);
            Y = m(ram::kTemp);
            t(3 + 3);
            const std::uint16_t target = w16(0x189C);
            mark(target);
            switch (target) {
                case 0x18C4: {  // $EF: Note mit eigenem Tonhöhenbyte
                    t(8);
                    A = seq_byte();
                    Y = A;
                    t(2);
                    break;  // weiter bei $18C8
                }
                case 0x1A67:  // $F0: Spurende
                    t(8);
                    seq_release(X);
                    A = 0;
                    t(2);
                    m(static_cast<std::uint16_t>(tab::kTrackState + X)) = 0;
                    t(6);
                    --m(0x89);
                    t(4 + 3);
                    return;
                case 0x1AA0:  // $F2: Lautstärke der Spur
                    t(8);
                    A = seq_byte();
                    m(static_cast<std::uint16_t>(tab::kTrackVolume + X)) = A;
                    t(6 + 3);
                    pc = 0x1856;
                    continue;
                case 0x1BF0:  // $F3: Priorität
                    t(8);
                    A = seq_byte();
                    m(static_cast<std::uint16_t>(0x02B2 + X)) = A;
                    t(6);
                    m(ram::kState7) |= 0x40;
                    t(4 + 4 + 3);
                    pc = 0x1856;
                    continue;
                case 0x1BD3:  // $FA: Tempo-Schritt
                    t(8);
                    A = seq_byte();
                    m(0xCD) = A;
                    t(4 + 4 + 3);
                    pc = 0x1856;
                    continue;
                case 0x1BDA:  // $FB: Panorama-Versatz
                    t(8);
                    A = seq_byte();
                    m(static_cast<std::uint16_t>(0x029E + X)) = A;
                    t(6 + 4 + 3);
                    pc = 0x1856;
                    continue;
                case 0x1AB6:  // $FD: Pause 64
                case 0x1ABA:  // $F8: Pause 32
                case 0x1AC2:  // $FF: Pause 0
                case 0x1ABE:  // $FE: Pause 128
                    A = target == 0x1AB6 ? 0x40 : target == 0x1ABA ? 0x20 : target == 0x1ABE ? 0x80 : 0x00;
                    t(2 + 4);
                    m(static_cast<std::uint16_t>(tab::kTrackWait + X)) = A;
                    t(5);
                    t(8);  // CALL $1C0A
                    A = 2;
                    t(2);
                    m(static_cast<std::uint16_t>(tab::kTrackState + X)) = A;
                    t(6 + 5 + 3);
                    return;
                case 0x1AC6:  // $F5: Instrument
                    if (!seq_instrument()) return;
                    pc = 0x1856;
                    continue;
                case 0x1B01:  // $F6: Schleifenanfang
                    if (!seq_loop_start()) return;
                    pc = 0x1856;
                    continue;
                default:
                    if (!seq_command(target)) return;
                    pc = 0x1856;
                    continue;
            }
        } else {
            t(2);                 // CMP Y,#$C0
            if (!br(Y < 0xC0)) {  // Pause
                A = static_cast<std::uint8_t>(A - 0xBF);
                t(2 + 2 + 3);
                mark(0x1AA9);
                const std::uint8_t len = A;
                t(4);
                t(8);
                seq_release(X);
                if (unsupported_) return;
                A = len;
                t(4);
                m(static_cast<std::uint16_t>(tab::kTrackWait + X)) = A;
                t(5);
                t(8);
                A = 2;
                t(2);
                m(static_cast<std::uint16_t>(tab::kTrackState + X)) = A;
                t(6 + 5 + 3);
                return;
            }
            t(2);                   // CMP Y,#$00
            if (br(!(Y & 0x80))) {  // BPL $18B2: kurze Note, Tonhöhe relativ, Dauer in den unteren 3 Bit
                const std::uint8_t ev = A;
                t(4);  // PUSH A
                A = static_cast<std::uint8_t>((ev >> 3) - 8 + m(static_cast<std::uint16_t>(0x0276 + X)));
                t(2 + 2 + 2 + 2 + 2 + 2 + 5);
                Y = A;
                t(2);
                A = static_cast<std::uint8_t>((ev & 0x07) + 1);
                t(4 + 2 + 2 + 4);  // POP A; AND A,#$07; INC A; BRA $18CB
                seq_note(A);
                return;
            }
            A = static_cast<std::uint8_t>(A - 0x60);
            t(2 + 2);
            Y = A;
            t(2 + 4);
        }
        // $18C8: Note Y mit Dauer aus dem nächsten Byte
        mark(0x18C8);
        t(8);
        A = seq_byte();
        seq_note(A);
        return;
    }
}

// $18CB: Note Y mit Dauer A anschlagen, danach wartet die Spur
void Driver::seq_note(std::uint8_t dur) {
    t(4);  // PUSH A
    A = 0;
    t(2);
    m(static_cast<std::uint16_t>(0x02C6 + X)) = 0;
    t(6);
    m(static_cast<std::uint16_t>(0x02DA + X)) = 0;
    t(6);
    A = Y;
    t(2);
    m(static_cast<std::uint16_t>(0x0276 + X)) = A;
    t(6);
    m(0x8C) = 0x01;
    t(5);
    if (br(m(ram::kState7) & 0x80, 7, 5)) {  // BBC $07.7,$18E0: nach Befehl $F4 ohne neuen Anschlag
        --m(0x8C);
        t(4);
    }
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x80);
    t(4);
    A = dur;
    t(4);
    t(8);
    seq_note_on(A);
    t(3);  // JMP $1713
}

// $18E9: Note anschlagen: Dauer A, Stimme nach Priorität vergeben, Instrument und Tonhöhe setzen
void Driver::seq_note_on(std::uint8_t a) {
    mark(0x18E9);
    m(static_cast<std::uint16_t>(tab::kTrackWait + X)) = a;
    t(5);
    t(8);  // CALL $1C0A
    A = 2;
    t(2);
    m(static_cast<std::uint16_t>(tab::kTrackState + X)) = A;
    t(6 + 5);
    seq_sound();
}

// $18EE: sound the note of the track, $8C = 0: without a new attack
void Driver::seq_sound() {
    mark(0x18EE);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x037A + X)) & 0x01);
    t(5 + 2);
    if (br(A != 0)) {
        unsupported(0x1956);
        return;
    }
    A = m(0x8C);
    t(3);
    bool keep = br(A == 0);
    if (!keep) {
        t(8);
        seq_release(X);
        if (unsupported_) return;
        keep = !br(!(m(ram::kState7) & 0x08), 5, 7);  // $07.3: event $FC
    }
    if (keep && seq_keep_voice()) return;
    mark(0x1915);
    A = 0xFF;
    t(2);
    m(static_cast<std::uint16_t>(0x0627 + X)) = A;
    t(6);
    A = m(static_cast<std::uint16_t>(0x02B2 + X));
    t(5);
    m(0x56) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0x05EB + X));
    t(5);
    m(0x0B) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0x0613 + X));
    t(5);
    m(0x55) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0x05FF + X));
    t(5);
    X = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x17E0 + X));
    t(5);
    m(0x57) = A;
    t(4);
    t(8);
    A = voice_alloc();
    if (unsupported_) return;
    if (br((A & 0x80) != 0)) {  // keine Stimme frei
        t(3);                   // JMP $1A22
        seq_sound_end();
        return;
    }
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x037A + X)) & 0xFD);
    t(5 + 2);
    if (!(m(0x0B) & 0x20)) {
        t(7);
    } else {
        t(5);
        unsupported(0x193F);
        return;
    }
    m(static_cast<std::uint16_t>(0x037A + X)) = A;
    t(6);
    if (m(0x0B) & 0x40) {
        t(5);
        unsupported(0x1947);
        return;
    }
    t(7);
    mark(0x1959);
    A = X;
    t(2);
    Y = A;
    t(2);
    seq_note_voice();
}

// $1A22: the note is set
void Driver::seq_sound_end() {
    mark(0x1A22);
    ++m(0x8C);
    t(4);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x08);
    t(4 + 5);
}

// $195B: Stimme A (auch in Y) für die Note der Spur $8B belegen: Instrument, Tonhöhe, Lautstärke
void Driver::seq_note_voice() {
    X = m(ram::kTrack);
    t(3);
    m(static_cast<std::uint16_t>(0x0627 + X)) = A;
    t(6);
    A = static_cast<std::uint8_t>(X | 0x80);
    t(2 + 2);
    m(static_cast<std::uint16_t>(0x00D2 + Y)) = A;
    t(6);
    A = m(0x8C);
    t(3);
    br(A == 0);  // BEQ $196A (Ziel gleich der Folgeadresse)
    m(0xCB) = Y;
    t(4);
    A = 1;
    t(2);
    m(static_cast<std::uint16_t>(tab::kVoiceState + Y)) = A;
    t(6);
    A = m(static_cast<std::uint16_t>(0x02B2 + X));
    t(5);
    m(static_cast<std::uint16_t>(0x0012 + Y)) = A;
    t(6);
    A = static_cast<std::uint8_t>(Y << 1);
    t(2 + 2);
    Y = A;
    t(2);
    m(static_cast<std::uint16_t>(0x015B + Y)) = m(static_cast<std::uint16_t>(0x02EE + X));
    t(5 + 6);
    m(static_cast<std::uint16_t>(0x015C + Y)) = m(static_cast<std::uint16_t>(0x0302 + X));
    t(5 + 6);
    // Tonhöhe in 1/20 Halbton: Note*20 - 900 + Feinstimmung + Transposition (Schleife) + Versatz
    A = m(static_cast<std::uint16_t>(0x0276 + X));
    t(5);
    Y = 0x14;
    t(2);
    mul_ya(A, Y);
    t(9);
    {
        const std::uint16_t v = static_cast<std::uint16_t>(ya() - 0x0384);
        t(2 + 2 + 4 + 2 + 2 + 4);
        s16(0x52, v);
    }
    set_ya(static_cast<std::uint16_t>(
        (m(static_cast<std::uint16_t>(0x02DA + X)) << 8 | m(static_cast<std::uint16_t>(0x02C6 + X))) + w16(0x52)));
    t(5 + 2 + 5 + 5);
    s16(0x52, ya());
    t(5);
    set_ya(static_cast<std::uint16_t>(
        (m(static_cast<std::uint16_t>(0x064F + X)) << 8 | m(static_cast<std::uint16_t>(0x063B + X))) + w16(0x52)));
    t(5 + 2 + 5 + 5);
    s16(0x52, ya());
    t(5);
    set_ya(static_cast<std::uint16_t>(
        (m(static_cast<std::uint16_t>(0x0677 + X)) << 8 | m(static_cast<std::uint16_t>(0x0663 + X))) + w16(0x52)));
    t(5 + 2 + 5 + 5);
    A = Y;
    t(2);
    Y = m(0x8C);
    t(3);
    if (!br(Y != 0)) {
        seq_voice_pitch(A);
        seq_sound_end();
        return;
    }
    A = m(static_cast<std::uint16_t>(tab::kTrackVolume + X));
    t(5);
    if (!br(!(A & 0x80))) {
        unsupported(0x19D2);
        return;
    }
    m(0xCC) = A;
    t(4);
    A = static_cast<std::uint8_t>(m(0xCB) << 1);
    t(3 + 2);
    Y = A;
    t(2);
    A = 0;
    t(2);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x01);
    t(4);
    m(static_cast<std::uint16_t>(0x00DA + Y)) = 0;
    t(6);
    m(static_cast<std::uint16_t>(0x00DB + Y)) = 0;
    t(6);
    A = m(0xCB);
    t(3);
    Y = A;
    t(2);
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kVoiceCtl + Y)) | 0x02);
    t(5 + 2);
    m(static_cast<std::uint16_t>(tab::kVoiceCtl + Y)) = A;
    t(6);
    A = 0xFF;
    t(2);
    m(static_cast<std::uint16_t>(0x0392 + Y)) = A;
    t(6);
    m(static_cast<std::uint16_t>(0x039A + Y)) = m(static_cast<std::uint16_t>(0x029E + X));
    t(5 + 6);
    m(0x0F) = m(static_cast<std::uint16_t>(0x0316 + X));
    t(5 + 4);
    m(0x023D) = m(static_cast<std::uint16_t>(0x0262 + X));
    t(5 + 5);
    m(0x0E) = m(static_cast<std::uint16_t>(0x033E + X));
    t(5 + 4);
    m(0x11) = m(static_cast<std::uint16_t>(0x0352 + X));
    t(5 + 4);
    m(0x10) = m(static_cast<std::uint16_t>(0x032A + X));
    t(5 + 4);
    Y = m(0xCC);
    t(3);
    A = m(static_cast<std::uint16_t>(0x028A + X));
    t(5);
    mul_ya(A, Y);
    t(9);
    A = m(static_cast<std::uint16_t>(0x05D7 + X));
    t(5);
    X = m(0xCB);
    t(3);
    t(8);
    voice_setup(A);
    if (unsupported_) return;
    seq_sound_end();
}

}  // namespace evermore::audio
