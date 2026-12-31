// Reimplementation of the sound driver, see driver.h. Each routine carries the original address in its name or in the
// comment; the number after each step is the cycle count of the original instruction; ior/iow occur on the bus-access
// cycle. Meaning of the variables (tone RAM):
//   $07/$08/$09 state bits, $24/$25 pointer to the sample table ($1F00), $28 voice, $2D voice+field index,
//   $4C/$4D voice bit and mask, $58..$63 voice masks (KON, KOFF, Echo, free, ...), $67+X voice flags,
//   $6F+X voice state, $0228/$0230+X target volume left/right (ramp at 2 kHz), $0133/$013B+X pitch,
//   $FCCC+X last GAIN value, $FCF4+X current sample, $1087/$FD04/$FD1C command queue (24 slots),
//   $88/$89 number of tracks, $8B track, $8F/$A3+X track pointer, $B7+X track wait time, $0366+X track state.
#include "audio/driver.h"
#include "audio/driver_ram.h"

#include <initializer_list>

namespace evermore::audio {
namespace {

// The jump to the loader ($0000) never returns in the original, regardless of call depth (commands are also accepted in
// the ramp and in the DSP tick). In the reimplementation this exception unwinds the call stack down to step()/enter().
struct LoaderJump {};

}  // namespace

// $0700: Entry point after loading
void Driver::enter() {
    loader_ = false;
    try {
        entry();
    } catch (const LoaderJump&) {  // NOLINT(bugprone-empty-catch): Exit to the loader
    }
}

void Driver::entry() {
    mark(0x0700);
    t(2 + 2 + 2);                        // CLRP; MOV X,#$FF; MOV SP,X
    iow(5, 5, io::kTimer0Target, 0xA0);  // Timer 0: 8 kHz / 160 = 50 Hz
    iow(5, 5, io::kTimer1Target, 0xA0);  // Timer 1: 50 Hz (Sequenzer)
    iow(5, 5, io::kTimer2Target, 0x20);  // Timer 2: 64 kHz / 32 = 2 kHz (Rampe)
    iow(5, 5, io::kControl, 0x87);       // Timer on, IPL-ROM mapped in
    t(8);
    init();
    m(0x24) = 0x00;
    t(5);
    m(0x25) = 0x1F;
    t(5);  // Sample table at $1F00
    iow(5, 5, io::kPort2, 0x01);
    m(ram::kState8) |= 0x08;
    t(4);
}

void Driver::step() {
    if (loader_) {  // in the loader: only APU ticks, driver code does not run
        t(32);
        return;
    }
    try {
        main_loop();
    } catch (const LoaderJump&) {  // NOLINT(bugprone-empty-catch): Exit to the loader
    }
}

void Driver::main_loop() {
    mark(0x071E);
    t(8);
    poll();
    t(8);
    queue_run();
    if (!(m(ram::kState7) & 0x02)) {  // BBC $07.1
        t(7);
        return;
    }
    t(5);
    Y = 0x10;
    t(2);
    t(8);
    ramp();
    if (m(ram::kState7) & 0x10) {  // BBS $07.4,$0741: no song active, skip sequencer
        t(7);
    } else {
        t(5);
        A = ior(3, 3, io::kTimer1Out);  // Timer 1
        if (!br(A == 0)) {
            A = m(0xCD);
            t(3);
            bool due = br(A == 0);  // BEQ $073E: no tempo step, the sequencer runs on every timer tick
            if (!due) {
                // $0737: with a tempo step (event $FA) $CE += $CD, and the sequencer runs only when that overflows
                const int sum = A + m(0xCE);
                A = static_cast<std::uint8_t>(sum);
                t(2 + 3);
                m(0xCE) = A;
                t(4);
                due = !br(sum <= 0xFF);  // BCC $0741
            }
            if (due) {
                t(8);
                seq_tick();
            }
        }
    }
    mark(0x0741);
    A = ior(3, 3, io::kTimer0Out);  // Timer 0
    if (br(A == 0)) return;
    t(8);
    dsp_tick();
    t(4);  // BRA $071E
}

void Driver::run_samples(std::size_t n) {
    while (apu_.samples.size() < n * 2 && !unsupported_) step();
}

// $0BF3: Poll Port 2 (SNES CPU counter); accept new commands immediately (preserves A, X, Y)
void Driver::poll() {
    for (;;) {
        mark(0x0BF3);
        if (!(m(ram::kState8) & 0x08)) {  // BBC $08.3,$0C02
            t(7);
            t(5);
            return;
        }
        t(5);
        t(4);  // PUSH A
        m(ram::kState9) &= static_cast<std::uint8_t>(~0x02);
        t(4);
        std::uint8_t a;
        for (;;) {
            a = ior(3, 3, io::kPort2);
            const std::uint8_t again = ior(3, 3, io::kPort2);  // CBNE $F6: read the same value twice?
            if (a == again) {
                t(2);
                break;
            }
            t(4);
        }
        if (a == m(0x03)) {  // CBNE $03,$0C03: no command
            t(5);
            t(4 + 5);  // POP A; RET
            return;
        }
        t(7);
        if (a == m(ram::kCounter)) {  // CBNE $ED,$0C08: counter already known
            t(5);
            t(4 + 5);  // POP A; RET
            return;
        }
        t(7);
        m(ram::kState9) |= 0x02;
        t(4);
        m(0xEE) = m(ram::kCounter);
        t(5);
        m(ram::kCounter) = a;
        t(4);
        for (std::uint16_t p : {std::uint16_t(0xF4), std::uint16_t(0xF5), std::uint16_t(0xF7)}) {
            t(3);  // MOV $F4,$F4 etc.: Reflect port
            const std::uint8_t v = apu_.io_read(p);
            t(2);
            apu_.io_write(p, v);
        }
        a = ior(3, 3, io::kPort3);  // Kommando
        if (br(a == 0)) {           // BEQ $0C01: no command, counter only
            t(4 + 5);               // POP A; RET
            return;
        }
        const std::uint8_t sa = A, sx = X, sy = Y;
        t(4 + 4);  // PUSH Y; PUSH X
        X = a;
        t(2);
        m(0x30) = a;
        t(4);
        t(2);                  // CMP A,#$4D
        if (!br(a >= 0x4D)) {  // BCS $0C31: Numbers from $4D onward are not accepted
            t(3);              // MOVW YA,$F4
            A = apu_.io_read(io::kPort0);
            t(2);
            Y = apu_.io_read(io::kPort1);
            m(0x31) = A;
            m(0x32) = Y;
            t(5);
            t(3);  // CMP $ED,$F6: Counter changed in the meantime?
            const std::uint8_t cnt = apu_.io_read(io::kPort2);
            t(3);
            if (!br(m(ram::kCounter) != cnt)) {  // BNE $0C31
                t(8);
                cmd_dispatch();
            }
        }
        A = sa;
        X = sx;
        Y = sy;
        t(4 + 4 + 4);                     // POP X; POP Y; POP A
        if (!(m(ram::kState9) & 0x02)) {  // BBS $09.1,$0BF3: After accepting a command, poll again
            t(5 + 5);
            return;
        }
        t(7);
    }
}

// $0C38: JMP [$0BA5+X]
void Driver::cmd_dispatch() {
    t(6);
    const std::uint16_t target = w16(static_cast<std::uint16_t>(drv::kAccept + X));
    switch (target) {
        case 0x0C40:
            cmd_enqueue();
            break;
        case 0x0C79:
            cmd_02();
            break;
        case 0x078C:  // Command 0E, handled immediately upon acceptance
            mark(0x078C);
            cmd_upload();
            break;
        default:
            unsupported(target);
            break;
    }
}

// $0C40: Confirm command and place in the queue
void Driver::cmd_enqueue() {
    mark(0x0C40);
    if (!br(m(ram::kState8) & 0x02, 5, 7)) {  // BBS $08.1,$0C4B: queue full
        A = ior(3, 3, io::kPort2);
        iow(5, 5, io::kControl, 0xB7);  // Clear ports
        iow(4, 4, io::kPort2, A);       // Report counter
        A = X;
        t(2);
    }
    cmd_enqueue_tail();
}

// $0C4B: Append command A with parameter $31/Y; if the queue is full, roll back the counter ($0C73)
void Driver::cmd_enqueue_tail() {
    if (br(m(ram::kState8) & 0x02, 5, 7)) {  // BBS $08.1,$0C73
        m(ram::kCounter) = m(0xEE);
        t(5);
        m(ram::kState9) &= static_cast<std::uint8_t>(~0x02);
        t(4 + 5);
        return;
    }
    X = m(0xEB);
    t(3);
    m(static_cast<std::uint16_t>(tab::kQueueCmd + X)) = A;
    t(6);
    A = m(0x31);
    t(3);
    m(static_cast<std::uint16_t>(tab::kQueueP0 + X)) = A;
    t(6);
    A = Y;
    t(2);
    m(static_cast<std::uint16_t>(tab::kQueueP1 + X)) = A;
    t(6);
    ++X;
    t(2 + 2);
    if (!br(X != 0x18)) {  // BNE $0C63
        X = 0;
        t(2);
    }
    m(0xEB) = X;
    t(4);
    A = static_cast<std::uint8_t>(m(0xEA) + 1);
    t(3 + 2);
    m(0xEA) = A;
    t(4 + 2);
    if (!br(A != 0x18)) {         // BNE $0C78
        m(ram::kState8) |= 0x02;  // full
        t(4);
        m(ram::kState9) &= static_cast<std::uint8_t>(~0x02);
        t(4);
    }
    t(5);  // RET
}

// $0C79: Command 2 (after upload): Clear echo buffer, ramp volumes to 0
void Driver::cmd_02() {
    mark(0x0C79);
    A = ior(3, 3, io::kPort2);
    iow(5, 5, io::kControl, 0xB7);
    const std::uint8_t saved = A;
    t(4);  // PUSH A
    m(ram::kState8) &= static_cast<std::uint8_t>(~0x08);
    t(4);
    t(8);  // CALL $0CE2
    t(8);
    echo_clear();
    t(8);  // CALL $1108
    A = 0x7F;
    t(2);
    m(0x023B) = A;
    t(5);
    m(0x023C) = A;
    t(5);
    t(4);  // BRA $10F7
    ramp_settle();
    m(ram::kState7) |= 0x02;
    t(4);
    t(5);  // RET ($0CEA)
    m(ram::kState8) |= 0x08;
    t(4);
    A = saved;
    t(4);
    iow(4, 4, io::kPort2, A);
    t(5);
}

// $0B63: Execute accepted commands
void Driver::queue_run() {
    for (;;) {
        mark(0x0B63);
        m(ram::kState8) &= static_cast<std::uint8_t>(~0x02);
        t(4);
        A = m(0xEA);
        t(3);
        if (br(A == 0)) {
            t(5);
            return;
        }
        --A;
        t(2);
        m(0xEA) = A;
        t(4);
        X = m(0xEC);
        t(3);
        A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kQueueCmd + X)) & 0xFE);
        t(5 + 2);
        m(0x30) = A;
        t(4);
        iow(4, 4, io::kPort3, A);
        A = m(static_cast<std::uint16_t>(tab::kQueueP0 + X));
        t(5);
        m(0x31) = A;
        t(4);
        iow(4, 4, io::kPort0, A);
        A = m(static_cast<std::uint16_t>(tab::kQueueP1 + X));
        t(5);
        iow(4, 4, io::kPort1, A);
        m(0x32) = A;
        t(4);
        ++X;
        t(2 + 2);
        if (!br(X != 0x18)) {  // BNE $0B8C
            X = 0;
            t(2);
        }
        m(0xEC) = X;
        t(4);
        A = m(0x30);
        t(3);
        X = A;
        t(2);
        A &= 0xFE;
        t(2 + 2);
        if (br(X >= 0x4D)) {
            unsupported(0x0BA3);
            return;
        }
        A = m(0x31);
        t(3);
        Y = m(0x32);
        t(3);
        t(8);
        queued(static_cast<std::uint8_t>(X));
        t(8);
        poll();
        t(4);  // BRA $0B63
    }
}

// $0BA4: JMP [$1DFC+X], command with parameter A (low), Y (high); return to $0B9E
void Driver::queued(std::uint8_t cmd) {
    t(6);
    const std::uint16_t target = w16(static_cast<std::uint16_t>(drv::kExecute + cmd));
    if (target != 0x0D50 && target != 0x0D52) mark(target);  // these two mark themselves
    switch (target) {
        case 0x0D1B:  // Command 06: start song
            song_start();
            return;
        case 0x0D16:  // Command 04: Start sound (parameters from Command 30)
            m(ram::kState8) |= 0x10;
            t(4 + 3);
            sfx_start(A);
            return;
        case 0x0D07:  // Command 08: Sound with its own priority Y & $7F ($023E)
            t(4 + 2 + 2);
            m(0x023E) = static_cast<std::uint8_t>(Y & 0x7F);
            t(5 + 4);
            m(ram::kState8) &= static_cast<std::uint8_t>(~0x10);
            t(4 + 4 + 3);
            sfx_start(A);
            return;
        case 0x0D13:  // Command 26: Sound with pan offset Y ($0240)
            m(0x0240) = Y;
            t(5);
            m(ram::kState8) |= 0x10;
            t(4 + 3);
            sfx_start(A);
            return;
        case 0x078C:  // Command 0E: upload
            cmd_upload();
            return;
        case 0x0D50:  // Command 1A: All voices off (music and sounds)
            voice_keyoff_music();
            return;
        case 0x0D52:  // Command 1C: Voices off after Y
            voice_keyoff_all(Y);
            return;
        case 0x0CF5:  // Kommando 12: Einblenden
        case 0x0DA4:  // Kommando 10: Ausblenden
        case 0x0DA9:  // Command 24: Fade out, then all voices off
            cmd_fade(target);
            return;
        default:
            if (!cmd_store(target)) unsupported(target);
            return;
    }
}

// $0CF5/$0DA4/$0DA9: Fade in/out via fade_step(): A ticks per step, step size Y, direction X.
void Driver::cmd_fade(std::uint16_t target) {
    if (target == 0x0CF5) {
        X = 0x01;
        t(2);
        m(ram::kState7) &= static_cast<std::uint8_t>(~0x04);
        t(4 + 4);
    } else {
        if (target == 0x0DA4)
            m(ram::kState7) &= static_cast<std::uint8_t>(~0x04);
        else
            m(ram::kState7) |= 0x04;
        t(4 + 3);
        X = 0xFF;  // $0CFB
        t(2);
    }
    m(0x0243) = A;  // $0CFD
    t(5);
    m(0xCF) = A;
    t(4);
    m(0xD1) = Y;
    t(4);
    m(0xD0) = X;
    t(4 + 5);
}

// Commands that only store parameters. false if target is none of them.
bool Driver::cmd_store(std::uint16_t target) {
    struct Store {
        std::uint16_t handler, addr;
        int cycles;  // Speicherbefehl samt RET
    };
    static constexpr Store kA[] = {
        {0x1D41, 0x0061, 4 + 5},  // Command 28: Music volume
        {0x1D44, 0x0062, 4 + 5},  // Kommando 2E
        {0x0CEB, 0x03A2, 5 + 5},  // Command 16: fixed panning
        {0x1D60, 0x023F, 5 + 5},  // Kommando 34
        {0x1D64, 0x0240, 5 + 5},  // Kommando 3C
    };
    for (const Store& st : kA)
        if (st.handler == target) {
            m(st.addr) = A;
            t(st.cycles);
            return true;
        }
    switch (target) {
        case 0x1D47:  // Command 2C: No effect (RET)
            t(5);
            return true;
        case 0x1D4B:  // Kommando 2A: Sequenzer-Timer 1 ($FB)
            iow(4, 4, io::kTimer1Target, A);
            t(5);
            return true;
        case 0x1D48:  // Kommando 38: $2E/$2F = YA
            s16(0x2E, ya());
            t(5 + 5);
            return true;
        case 0x1D4E:  // Command 32: Priority for sounds ($023E)
            m(0x023E) = static_cast<std::uint8_t>(A & 0x7F);
            t(2 + 5 + 5);
            return true;
        case 0x0CEF:  // Command 14: Cancel fade in/out
            A = 0;
            t(2);
            m(0x0243) = 0;
            t(5 + 5);
            return true;
        case 0x1D54:  // Command 40: fixed echo settings ($0106, $FF = off, $08.0)
            m(ram::kState8) &= static_cast<std::uint8_t>(~0x01);
            t(4);
            m(0x0106) = A;
            t(5 + 2);
            if (!br(A == 0xFF)) {
                m(ram::kState8) |= 0x01;
                t(4);
            }
            t(5);
            return true;
        case 0x1D68:  // Command 30: Parameters for the next sound
            m(0x0241) = A;
            t(5);
            m(0x0242) = Y;
            t(5 + 5);
            return true;
        default:
            return false;
    }
}

// $078C: Command 0E: turn off all voices, ramp volumes to 0, FLG = $3F, copy the loader ($FE80, $61 bytes) to $0000 and
// jump there. The loader then accepts data from the SNES CPU via the ports; in the reimplementation,
// the caller handles this (in_loader(), then enter()).
void Driver::cmd_upload() {
    m(ram::kState8) &= static_cast<std::uint8_t>(~0x80);
    t(4);
    m(ram::kState8) &= static_cast<std::uint8_t>(~0x08);
    t(4);
    Y = 0x80;
    t(2);
    t(8);
    voice_keyoff_all(Y);
    t(8);
    ramp_reset();
    iow(5, 5, io::kDspAddr, dsp::kFlg);
    iow(5, 5, io::kDspData, 0x3F);           // FLG: no reset, not muted, echo writing off, noise 31
    if (br(m(ram::kState8) & 0x80, 5, 7)) {  // BBS $08.7,$07B0: Restart without loading ($0788)
        unsupported(0x07B0);
        return;
    }
    X = 0;
    t(2);
    do {
        A = m(static_cast<std::uint16_t>(drv::kLoader + X));
        t(5);
        m(X) = A;  // MOV (X)+,A
        ++X;
        t(4 + 2);
    } while (br(X < 0x61));  // BCC $07A3
    t(3);  // JMP !$0000
    loader_ = true;
    throw LoaderJump{};  // no return: back to step()/enter()
}

// $074A: Volume ramp at 2 kHz. Steps VOL L/R of all voices, echo and master volume each by up to Y steps
// toward the target values ($0228+X). Returns the number of registers that have not yet reached their target.
std::uint8_t Driver::ramp() {
    mark(0x074A);
    A = ior(3, 3, io::kTimer2Out);
    if (!br(A != 0)) {
        A = 0x01;
        t(2 + 5);
        return A;
    }
    m(ram::kTemp + 1) = Y;
    t(4);
    m(ram::kTemp) = 0x00;
    t(5);
    X = 0x14;
    t(2);
    for (;;) {
        A = ior(3, 3, io::kPort2);
        if (!br(A == 0)) {
            t(8);
            poll();
        }
        Y = m(ram::kTemp + 1);
        t(3);
        A = m(static_cast<std::uint16_t>(0x07FF + X));
        t(5);
        iow(4, 4, io::kDspAddr, A);
        A = m(static_cast<std::uint16_t>(tab::kVolTargetL + X));
        t(5);
        t(3);  // MOV $3C,$F3
        m(0x3C) = apu_.io_read(io::kDspData);
        t(2);
        for (;;) {
            t(3);  // CMP A,$3C
            if (br(A == m(0x3C))) break;
            if (br(A >= m(0x3C))) {
                ++m(0x3C);
                t(4 + 4);  // INC $3C; BRA $0774
            } else {
                --m(0x3C);
                t(4);
            }
            --Y;
            t(2);
            if (!br(Y != 0)) {
                ++m(ram::kTemp);
                t(4 + 4);
                break;
            }
        }
        iow(5, 5, io::kDspData, m(0x3C));
        --X;
        t(2);
        if (!br(!(X & 0x80))) break;
    }
    A = m(ram::kTemp);
    t(3 + 5);
    return A;
}

// $10ED: Set target volumes to 0 and wait until the ramp reaches there
void Driver::ramp_reset() {
    X = 0x14;
    t(2);
    A = 0;
    t(2);
    for (;;) {
        m(static_cast<std::uint16_t>(tab::kVolTargetL + X)) = A;
        t(6);
        --X;
        t(2);
        if (!br(!(X & 0x80))) break;
    }
    ramp_settle();
}

// $10F7: Run the ramp up to 16 times until all registers are at their target
void Driver::ramp_settle() {
    for (;;) {
        mark(0x10F7);
        m(ram::kTemp) = 0x10;
        t(5);
        Y = 0x10;
        t(2);
        t(8);
        const std::uint8_t left = ramp();
        t(2);  // CMP A,#$00
        if (br(left == 0)) break;
        --m(ram::kTemp);
        t(4);
        if (!br(m(ram::kTemp) != 0)) break;
    }
    t(5);
}

// $109F: Clear and pre-initialize variables
void Driver::init() {
    mark(0x109F);
    t(8);
    ramp_reset();
    X = 0x51;
    t(2);
    Y = 0x11;
    t(2);
    t(8);
    dsp_table(0x1151);
    A = 0;
    X = 0;
    Y = 0;
    t(2 + 2 + 2);
    do {
        m(static_cast<std::uint16_t>(0x0100 + X)) = 0;
        t(6);
        m(X) = 0;
        ++X;
        t(4 + 2);
    } while (br(X < 0xF0));
    X = 0;
    t(2);
    do {
        for (const std::uint16_t page :
             std::initializer_list<std::uint16_t>{0x0200, 0x0300, 0x0400, 0x0500, 0x0600, 0xFC00, 0xFD00, 0xFF00})
            m(static_cast<std::uint16_t>(page + X)) = 0;
        t(6 * 8);
        ++X;
        t(2);
    } while (br(X != 0));
    A = 0xFF;
    t(2);
    for (const std::uint16_t a : std::initializer_list<std::uint16_t>{0x5A, 0x5C, 0x63, 0x5B, 0x60, 0x61, 0x62}) {
        m(a) = A;
        t(4);
    }
    m(0x023F) = A;
    t(5);
    m(0x05) = A;
    m(0x06) = A;
    m(0x0C) = A;
    t(4 * 3);
    m(ram::kState7) |= 0x10;
    t(4 + 5);
}

// $1112: Clear echo buffer from page [$1EE1] to $FBFF, then enable echo writing
void Driver::echo_clear() {
    mark(0x1112);
    A = m(0x1EE1);
    t(4);
    iow(5, 5, io::kDspAddr, dsp::kEsa);
    iow(4, 4, io::kDspData, A);  // ESA
    t(2);                        // CMP A,#$FF
    if (br(A == 0xFF)) {
        unsupported(0x1139);
        return;
    }
    m(ram::kPtr + 1) = A;
    t(4);
    A = 0;
    t(2);
    Y = 0;
    t(2);
    m(ram::kPtr) = 0;
    t(4);
    for (;;) {
        do {
            m(static_cast<std::uint16_t>((m(ram::kPtr + 1) << 8 | m(ram::kPtr)) + Y)) = 0;
            t(7);
            --Y;
        } while (br(Y != 0, 4, 6));
        ++m(ram::kPtr + 1);
        t(4 + 5);
        if (!br(m(ram::kPtr + 1) != 0xFC)) break;
    }
    iow(5, 5, io::kDspAddr, dsp::kFlg);
    A = 0xDF;
    t(2);
    A &= ior(3, 3, io::kDspData);
    iow(4, 4, io::kDspData, A);  // FLG: Echo writing on
    t(5);
}

// $113A: DSP registers from a table (pairs of register, value; $FF terminates)
void Driver::dsp_table(std::uint16_t table) {
    m(ram::kPtr) = static_cast<std::uint8_t>(table);
    t(4);
    m(ram::kPtr + 1) = static_cast<std::uint8_t>(table >> 8);
    t(4);
    Y = 0;
    t(2);
    // The pointer is read from $00/$01 on each access as in the original (MOV A,[$00]+Y): before the first song
    // ESA is still at 0, and the DSP's echo overwrites the zero page along with the pointer in the middle of the loop.
    for (;;) {
        A = load_ind_y(ram::kPtr);
        t(2);
        if (br(A == 0xFF)) break;
        iow(4, 4, io::kDspAddr, A);
        ++Y;
        t(2);
        A = load_ind_y(ram::kPtr);
        iow(4, 4, io::kDspData, A);
        ++Y;
        t(2);
        if (!br(Y != 0)) break;  // BNE $1140
    }
    t(5);
}

// $084A: Voice X: switch sample if needed, determine whether KON is needed
void Driver::dsp_voice_sample_switch() {
    m(ram::kVoice) = X;
    t(4);
    A = static_cast<std::uint8_t>(X + 0x10);
    t(2 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0x0814 + X));
    t(5);
    m(ram::kVoiceBit) = A;
    t(4);
    A ^= 0xFF;
    t(2);
    m(ram::kVoiceMask) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(tab::kVoiceFlags + X));
    t(4);
    m(ram::kInstrFlags) = A;
    t(4);
    m(ram::kState8) |= 0x20;
    t(4);
    if (m(ram::kInstrFlags) & 0x02) {  // BBS $4F.1,$086A: Sample from the sample sequence (third envelope)
        t(7);
        Y = m(ram::kVoiceField);
        t(3);
        A = m(static_cast<std::uint16_t>(0x04E3 + Y));
        t(5);
        if (!br(A != 0)) {  // BNE $0873: without repetition, no switch via $08.5
            m(ram::kState8) &= static_cast<std::uint8_t>(~0x20);
            t(4);
        }
        t(8);
        env_step();
        if (unsupported_) return;
        X = m(ram::kVoice);
        t(3);
    } else {
        t(5);
        A = m(static_cast<std::uint16_t>(0xFCEC + X));
        t(5 + 3);
    }
    t(5);  // CMP A,$FCF4+X
    if (!br(A != m(static_cast<std::uint16_t>(0xFCF4 + X)))) {
        t(8);
        voice_sample(X);
        A = static_cast<std::uint8_t>(m(0x63) & m(0x5E) & m(ram::kVoiceBit));
        t(3 + 3 + 3);
        if (br(A != 0)) {
            m(0x5D) |= m(ram::kVoiceBit);
            t(6);
        } else {
            t(4);
        }
    } else {
        mark(0x088A);
        m(static_cast<std::uint16_t>(0xFCF4 + X)) = A;
        t(6);
        m(0x4B) |= m(ram::kVoiceBit);
        t(6);
        t(8);
        voice_sample(X);
        A = static_cast<std::uint8_t>(X << 1);
        t(2 + 2);
        X = A;
        t(2);
        A = m(0x0104);
        t(4);
        m(static_cast<std::uint16_t>(0x014B + X)) = A;
        t(6);
        A = m(0x0105);
        t(4);
        m(static_cast<std::uint16_t>(0x014C + X)) = A;
        t(6);
        X = m(ram::kVoice);
        t(3);
        A = static_cast<std::uint8_t>(m(0x64) & 0x20);
        t(3 + 2);
        if (!br(A == 0)) {
            m(0x5B) &= m(ram::kVoiceMask);
            t(6 + 4);
        } else {
            m(0x5B) |= m(ram::kVoiceBit);
            t(6);
        }
        // Bit 6 of the sample header ($64): voice in $63 (trigger on sample change), only with $08.5
        bool set63 = false;
        if (m(ram::kState8) & 0x20) {  // BBC $08.5,$08C0
            t(5);
            A = static_cast<std::uint8_t>(m(0x64) & 0x40);
            t(3 + 2);
            set63 = !br(A == 0);  // BEQ $08C0
        } else {
            t(7);
        }
        if (set63) {
            m(0x63) |= m(ram::kVoiceBit);
            t(6 + 4);
        } else {
            m(0x63) &= m(ram::kVoiceMask);
            t(6);
        }
        A = static_cast<std::uint8_t>((m(0x63) | m(0x5E)) & m(ram::kVoiceBit));
        t(3 + 3 + 3);
        if (!br(A == 0)) {  // BEQ $08CE
            m(0x5D) |= m(ram::kVoiceBit);
            t(6);
        }
    }
}

// $0962: Voice X: pitch from note, fine tune, and pitch envelope
void Driver::dsp_voice_pitch() {
    m(ram::kVoice) = X;
    t(4);
    A = static_cast<std::uint8_t>(X + 0x08);
    t(2 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(tab::kVoiceFlags + X));
    t(4);
    m(ram::kInstrFlags) = A;
    t(4);
    A = static_cast<std::uint8_t>(X << 1);
    t(2 + 2);
    X = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0xFCD5 + X));
    t(5);
    m(0x4A) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0xFCD4 + X));
    t(5);
    m(0x49) = A;
    t(4);
    if (m(ram::kInstrFlags) & 0x04) {  // BBC $4F.2,$0993: pitch envelope, result − $04B0 added to pitch
        t(5);
        const std::uint8_t sx = X;
        t(4);  // PUSH X
        m(ram::kState8) |= 0x04;
        t(4);
        t(8);
        env_step();
        m(ram::kState8) &= static_cast<std::uint8_t>(~0x04);
        t(4);
        X = sx;
        t(4);  // POP X
        const std::uint16_t v = static_cast<std::uint16_t>(ya() + w16(0x49) - 0x04B0);
        t(5 + 2 + 2);  // ADDW YA,$49; SETC; SBC A,#$B0
        m(0x49) = static_cast<std::uint8_t>(v);
        t(4 + 2 + 2);  // MOV $49,A; MOV A,Y; SBC A,#$04
        m(0x4A) = static_cast<std::uint8_t>(v >> 8);
        t(4);
    } else {
        t(7);
    }
    A = m(static_cast<std::uint16_t>(0x014C + X));
    t(5);
    Y = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x014B + X));
    t(5);
    set_ya(static_cast<std::uint16_t>(ya() + w16(0x49)));
    t(5);
    s16(ram::kTemp, ya());
    t(5);
    Y = m(static_cast<std::uint16_t>(0xDB + X));
    t(4);
    A = m(static_cast<std::uint16_t>(0xDA + X));
    t(4);
    set_ya(static_cast<std::uint16_t>(ya() + w16(ram::kTemp)));
    t(5);
    if (m(ram::kInstrFlags) & 0x40) {  // BBS $4F.6,$09AA: instrument without conversion $14BC
        t(7);
    } else {
        t(5);
        t(8);
        pitch_calc();
    }
    s16(ram::kTemp, ya());
    t(5);
    A = static_cast<std::uint8_t>(m(ram::kVoice) << 1);
    t(3 + 2);
    X = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x015C + X));
    t(5);
    Y = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x015B + X));
    t(5);
    set_ya(static_cast<std::uint16_t>(ya() + w16(ram::kTemp)));
    t(5);
    X = m(ram::kVoice);
    t(3);
    m(static_cast<std::uint16_t>(0x0133 + X)) = A;
    t(6);
    A = Y;
    t(2);
    m(static_cast<std::uint16_t>(0x013B + X)) = A;
    t(6);
}

// The volume $61 or $62 with the player's factor for voice X. A voice that was set free fades out with $61 in the
// original, whatever it played: the factor is the one of its last sound, else a muted effect would be heard at its end.
std::uint8_t Driver::player_volume(std::uint8_t volume) {
    const std::uint8_t state = m(static_cast<std::uint16_t>(tab::kVoiceState + X));
    const auto bit = static_cast<std::uint8_t>(1 << X);
    if (state == 0x80)
        effect_voices_ |= bit;
    else if (state != 0)
        effect_voices_ &= static_cast<std::uint8_t>(~bit);
    const int percent = (effect_voices_ & bit) ? effects_percent_ : music_percent_;
    return static_cast<std::uint8_t>(volume * percent / 100);
}

// $09D0: Voice X: write envelope to GAIN, volume, and pitch
void Driver::dsp_voice_envelope() {
    m(ram::kVoice) = X;
    t(4);
    A = X;
    t(2 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(0x0814 + X));
    t(5);
    m(ram::kVoiceBit) = A;
    t(4);
    A ^= 0xFF;
    t(2);
    m(ram::kVoiceMask) = A;
    t(4);
    A = m(static_cast<std::uint16_t>(tab::kVoiceFlags + X));
    t(4);
    m(ram::kInstrFlags) = A;
    t(4);
    if (!(m(ram::kInstrFlags) & 0x01)) {
        t(5);
        A = m(static_cast<std::uint16_t>(0x0123 + X));
        t(5);
        Y = A;
        t(2 + 3);
    } else {
        t(7);
        t(8);
        env_step();
        Y = A;
        t(2);
        X = m(ram::kVoice);
        t(3);
        if (!(m(ram::kState7) & 0x20)) {  // BBC $07.5,$09FC
            t(7);
        } else {
            t(5);
            A = 0;
            t(2);
            m(static_cast<std::uint16_t>(tab::kVoiceState + X)) = A;
            t(5);
        }
    }
    mark(0x09FC);
    A = 0x80;
    t(2);
    if (m(static_cast<std::uint16_t>(tab::kVoiceState + X)) == A) {
        t(6);
        A = player_volume(m(0x62));
        t(3 + 4);
    } else {
        t(8);
        A = player_volume(m(0x61));  // $61: music volume, $62: sounds
        t(3);
    }
    mul_ya(A, Y);
    t(9);
    A = m(static_cast<std::uint16_t>(0x0392 + X));
    t(5);
    mul_ya(A, Y);
    t(9);
    A = Y;
    t(2);
    m(static_cast<std::uint16_t>(0x012B + X)) = A;
    t(6);
    m(0x39) = 0xC0;
    t(5);
    A = m(static_cast<std::uint16_t>(0x07DF + X));
    t(5);
    iow(4, 4, io::kDspAddr, A);  // ENVX of the voice
    A = Y;
    t(2 + 2);
    const std::uint8_t envx = ior(3, 3, io::kDspData);
    const int diff = A - envx;
    A = static_cast<std::uint8_t>(diff);
    if (!br(diff >= 0)) {
        m(0x39) = 0x80;
        t(5);
        A ^= 0xFF;
        t(2);
        ++A;
        t(2);
    }
    m(0x3E) = A;
    t(4);
    A = static_cast<std::uint8_t>(m(ram::kVoiceBit) & m(0x59));
    t(3 + 3);
    bool attack = false;
    if (!br(A != 0)) {  // $59: the voice sounds on without a new attack (event $FC)
        A = static_cast<std::uint8_t>(m(0x58) & m(ram::kVoiceBit));
        t(3 + 3);
        attack = br(A != 0);
    }
    bool write_gain;
    if (!attack) {
        mark(0x0A32);
        A = m(0x3E);
        t(3);
        A >>= 1;
        t(2);
        bool direct = false;
        if (!br(A != 0)) {
            t(2);  // CMP Y,#$00
            if (!br(Y != 0)) {
                A = 0x82;
                t(2 + 4);
                direct = true;
            }
        }
        if (!direct) {
            Y = 0x15;
            t(2);
            for (;;) {
                t(5);  // CMP A,$07B3+Y
                if (br(A < m(static_cast<std::uint16_t>(0x07B3 + Y)))) break;
                --Y;
                if (!br(Y != 0, 4, 6)) break;
            }
            A = m(static_cast<std::uint16_t>(0x07C9 + Y));
            t(5);
            A |= m(0x39);
            t(3);
        }
        t(5);  // CMP A,$FCCC+X
        write_gain = !br(A == m(static_cast<std::uint16_t>(0xFCCC + X)));
        if (write_gain) {
            Y = A;
            t(2 + 4);
        }
    } else {
        mark(0x0A55);
        m(0x39) = 0;
        t(5);
        A = m(0x3E);
        t(3 + 2);
        if (!br(A < 0x60)) {
            t(2);
            if (br(Y < 0x60)) {  // $0A66: soft attack on a loud voice; no comparison with the original reaches it
                t(2);
                if (!br(Y >= 0x20)) {
                    Y = 0x9E;
                    t(2);
                }
            } else {
                Y = 0xDF;
                t(2 + 4);
            }
        }
        write_gain = true;
    }
    if (write_gain) {
        mark(0x0A6C);
        m(0x58) &= m(ram::kVoiceMask);
        t(6);
        A = m(static_cast<std::uint16_t>(0x07FF + X));
        t(5);
        iow(4, 4, io::kDspAddr, A);
        A = m(static_cast<std::uint16_t>(tab::kVolTargetL + X));
        t(5 + 4);
        const bool keep_volume = (m(ram::kVoiceBit) & m(0x59)) != 0;
        t(3 + 3 + 4);
        if (!br(keep_volume)) {
            iow(4, 4, io::kDspData, A);  // VOL L
            t(3);                        // INC $F2
            {
                const std::uint8_t r = apu_.io_read(io::kDspAddr);
                t(1);
                apu_.io_write(io::kDspAddr, static_cast<std::uint8_t>(r + 1));
            }
            A = m(static_cast<std::uint16_t>(tab::kVolTargetR + X));
            t(5);
            iow(4, 4, io::kDspData, A);  // VOL R
        }
        A = m(static_cast<std::uint16_t>(0x07E7 + X));
        t(5);
        iow(4, 4, io::kDspAddr, A);
        iow(4, 4, io::kDspData, Y);  // GAIN
        A = Y;
        t(2);
        m(static_cast<std::uint16_t>(0xFCCC + X)) = A;
        t(6);
    }
    mark(0x0A93);
    A = m(static_cast<std::uint16_t>(0x07F7 + X));
    t(5);
    iow(4, 4, io::kDspAddr, A);
    Y = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x0133 + X));
    t(5);
    iow(4, 4, io::kDspData, A);  // PITCH L
    ++Y;
    t(2);
    iow(4, 4, io::kDspAddr, Y);
    A = m(static_cast<std::uint16_t>(0x013B + X));
    t(5);
    iow(4, 4, io::kDspData, A);  // PITCH H
}

// $0ACB: Voice Y (X = 2 * Y): sustain time of an expired note
void Driver::dsp_voice_hold() {
    A = m(static_cast<std::uint16_t>(tab::kVoiceState + Y));
    t(5);
    if (!br(A == 0)) {  // BEQ $0B01: voice is free
        A = m(static_cast<std::uint16_t>(tab::kVoiceFlags + Y));
        t(5);
        m(ram::kInstrFlags) = A;
        t(4);
        bool release = false;
        if (m(ram::kInstrFlags) & 0x80) {  // BBC $4F.7,$0ADF: instrument ends with the sample (ENDX in $5A)
            t(5);
            A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x0814 + Y)) & m(0x5A));
            t(5 + 3);
            release = br(A != 0);  // BNE $0AFC
        } else {
            t(7);
        }
        if (!release) release = hold_expired();
        if (release) {  // $0AFC
            A = 0;
            t(2);
            m(static_cast<std::uint16_t>(tab::kVoiceState + Y)) = A;
            t(6);
        }
    }
    X = static_cast<std::uint8_t>(X - 2);
    t(2 + 2);
}

// $0ADF: Count down sustain time $78/$79+X of a music note ($6F+Y = $80, not marked as a sound); true at 0
bool Driver::hold_expired() {
    A = m(static_cast<std::uint16_t>(tab::kVoiceState + Y));
    t(5 + 2);
    if (br(A != 0x80)) return false;  // BNE $0B01
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(tab::kVoiceCtl + Y)) & 0x02);
    t(5 + 2);
    if (br(A != 0)) return false;  // BNE $0B01
    --m(static_cast<std::uint16_t>(0x78 + X));
    t(5);
    A = m(static_cast<std::uint16_t>(0x78 + X));
    t(4);
    if (A == m(0x05)) {  // CBNE $05,$0AF6: carry to the upper byte (when $05 = $FF)
        t(5);
        --m(static_cast<std::uint16_t>(0x79 + X));
        t(5);
    } else {
        t(7);
    }
    A = static_cast<std::uint8_t>(m(static_cast<std::uint16_t>(0x78 + X)) | m(static_cast<std::uint16_t>(0x79 + X)));
    t(4 + 4);
    return !br(A != 0);  // BNE $0B01
}

// $08EC: Target volume left/right of voice X ($0228/$0230+X) from panning (fixed via command 16 in $03A2,
// otherwise $FCE4+X or pan envelope), pan offset $039A+X (sum clamped to 0..100) and volume
// $0143+X.
void Driver::volume_target() {
    m(ram::kVoice) = X;
    t(4);
    A = m(static_cast<std::uint16_t>(0x0814 + X));
    t(5);
    m(ram::kVoiceBit) = A;
    t(4);
    A = static_cast<std::uint8_t>(X + 0x18);
    t(2 + 2 + 2);
    m(ram::kVoiceField) = A;
    t(4);
    A = m(0x03A2);
    t(4);
    if (!br(A != 0)) {  // BNE $0910
        A = m(static_cast<std::uint16_t>(tab::kVoiceFlags + X));
        t(4);
        m(ram::kInstrFlags) = A;
        t(4);
        if (m(ram::kInstrFlags) & 0x08) {  // BBS $4F.3,$090B: pan envelope
            t(7);
            t(8);
            env_step();
            if (unsupported_) return;
            X = m(ram::kVoice);
            t(3);
        } else {
            t(5);
            A = m(static_cast<std::uint16_t>(0xFCE4 + X));
            t(5 + 3);
        }
    }
    const std::uint8_t add = m(static_cast<std::uint16_t>(0x039A + X));
    const std::uint8_t r = static_cast<std::uint8_t>(A + add);
    const bool ov = (~(A ^ add) & (A ^ r) & 0x80) != 0;
    t(2 + 5);                          // CLRC; ADC A,!$039A+X
    bool clamp = br((r & 0x80) != 0);  // BMI $091C
    if (!clamp) clamp = br(ov);        // BVS $091C
    if (!clamp) {
        t(2);                                   // CMP A,#$65
        clamp = !br(((r - 0x65) & 0x80) != 0);  // BMI $0927
    }
    if (clamp) {  // $091C: offset negative -> 0, otherwise 100
        A = m(static_cast<std::uint16_t>(0x039A + X));
        t(5);
        if (br(A & 0x80)) {
            A = 0;
            t(2);
        } else {
            A = 0x64;
            t(2 + 4);
        }
    } else {
        A = r;
    }
    Y = A;
    t(2);
    A = m(static_cast<std::uint16_t>(0x0143 + X));
    t(5);
    m(0x3C) = A;
    t(4);
    mul_ya(A, Y);
    t(9);
    X = 0x64;
    t(2);
    div_ya(A, Y, X);
    t(12);
    X = m(ram::kVoice);
    t(3);
    if (m(ram::kInstrFlags) & 0x08) {  // BBC $4F.3,$094A: with panorama envelope mirrored depending on $03C3+Y
        t(5);
        m(ram::kTemp) = A;
        t(4);
        const std::uint8_t sy = Y;
        t(4);  // PUSH Y
        A = m(static_cast<std::uint16_t>(0x03C3 + m(ram::kVoiceField)));
        t(3 + 5);
        Y = sy;
        t(4);              // POP Y
        if (br(A != 0)) {  // BNE $0945
            A = static_cast<std::uint8_t>(m(0x3C) - m(ram::kTemp));
            t(3 + 2 + 3);
        } else {
            A = m(ram::kTemp);
            t(3 + 4);
        }
    } else {
        t(7);
    }
    m(ram::kTemp) = A;
    t(4);
    m(static_cast<std::uint16_t>(tab::kVolTargetL + X)) = A;
    t(6);
    A = static_cast<std::uint8_t>(m(0x3C) - m(ram::kTemp));
    t(3 + 2 + 3);
    m(static_cast<std::uint16_t>(tab::kVolTargetR + X)) = A;
    t(6);
}

// $0830: DSP tick at 50 Hz (Timer 0)
void Driver::dsp_tick() {
    mark(0x0830);
    t(8);
    poll();
    m(0x4B) = 0;
    t(5);
    m(0x5D) = 0;
    t(5);
    iow(5, 5, io::kDspAddr, dsp::kEndx);
    A = ior(3, 3, io::kDspData);  // ENDX
    A &= m(0x60);
    t(3);
    m(0x5A) = A;
    t(4);
    iow(5, 5, io::kDspData, 0x00);
    X = 7;
    t(2);
    // 1st pass: sample switch and KON requirement per voice
    for (;;) {
        mark(0x0847);
        t(8);
        poll();
        dsp_voice_sample_switch();
        if (unsupported_) return;
        --X;
        t(2);
        if (br(X & 0x80)) break;
        t(3);
    }
    // KOFF
    A = static_cast<std::uint8_t>(m(0x5E) & m(0x5B));
    t(3 + 3);
    A |= m(0x5C);
    t(3);
    m(0x5C) = A;
    t(4);
    A &= m(0x5C);
    t(3);
    A |= m(0x5D);
    t(3);
    m(0x5F) = A;
    t(4);
    iow(5, 5, io::kDspAddr, dsp::kKoff);
    iow(4, 4, io::kDspData, A);
    X = 7;
    t(2);
    // 2nd pass: target volume left/right from volume and panorama
    for (;;) {
        mark(0x08E9);
        t(8);
        poll();
        volume_target();
        if (unsupported_) return;
        --X;
        t(2);
        if (br(X & 0x80)) break;
        t(3);
    }
    X = 7;
    t(2);
    // 3rd pass: pitch
    for (;;) {
        mark(0x095F);
        t(8);
        poll();
        dsp_voice_pitch();
        if (unsupported_) return;
        --X;
        t(2);
        if (!br(!(X & 0x80))) break;
    }
    iow(5, 5, io::kDspAddr, dsp::kKoff);
    iow(5, 5, io::kDspData, 0x00);  // KOFF = 0
    X = 7;
    t(2);
    // 4th pass: write envelope over GAIN, volume, and pitch
    for (;;) {
        mark(0x09CD);
        t(8);
        poll();
        dsp_voice_envelope();
        if (unsupported_) return;
        --X;
        t(2);
        if (br(X & 0x80)) break;
        t(3);
    }
    iow(5, 5, io::kDspAddr, dsp::kKon);
    iow(5, 5, io::kDspData, m(0x5F));  // KON
    A = static_cast<std::uint8_t>(m(0x5F) ^ 0xFF);
    t(3 + 2);
    m(0x60) = A;
    t(4);
    m(0x5A) &= m(0x60);
    t(6);
    m(0x5C) &= m(0x60);
    t(6);
    m(0x5E) = 0;
    t(5);
    t(8);
    poll();
    Y = 7;
    t(2);
    X = 0x0E;
    t(2);
    // 5th pass: hold times of expired notes
    for (;;) {
        mark(0x0AC8);
        t(8);
        poll();
        dsp_voice_hold();
        if (unsupported_) return;
        --Y;
        t(2);
        if (!br(!(Y & 0x80))) break;
    }
    t(8);
    poll();
    fade_step();
}

// $0B09: fade out or fade in (commands $10, $12, $24): every $0243 ticks shift the echo volume $023B by $D1
// in direction $D0, clamped to 0..$7F; at the end, turn off all voices with $07.2. Contains the RET
// from $0830.
void Driver::fade_step() {
    Y = m(0x0243);
    t(4);
    if (br(Y == 0)) {  // BEQ $0B62
        t(5);
        return;
    }
    --m(0xCF);
    if (br(m(0xCF) != 0, 5, 7)) {  // DBNZ $CF,$0B62
        t(5);
        return;
    }
    m(0xCF) = Y;
    t(4);
    A = m(0x023B);
    t(4);
    X = m(0xD0);
    t(3);
    if (fade_limit()) {  // $0B30: target reached
        Y = 0;
        t(2);
        m(0x0243) = Y;
        t(5);
    }
    X = A;
    t(2);
    t(4);  // CMP A,!$0244
    if (!br(A < m(0x0244))) {
        A = m(0x0244);
        t(4);
    }
    m(0x0238) = A;
    t(5);
    A = X;
    t(2);
    m(0x023B) = A;
    t(5);
    m(0x023C) = A;
    t(5);
    t(4);  // CMP A,!$0245
    if (!br(A < m(0x0245))) {
        A = m(0x0245);
        t(4);
    }
    m(0x0239) = A;
    t(5);
    A = m(0x0243);
    t(4);
    if (br(A != 0)) {  // BNE $0B62
        t(5);
        return;
    }
    t(4);                                 // MOV1 C,$0007.2
    if (br(!(m(ram::kState7) & 0x04))) {  // BCC $0B62
        t(5);
        return;
    }
    Y = 0x80;
    t(2);
    t(3);  // JMP $0D52, whose RET ends $0830
    voice_keyoff_all(Y);
}

// $0B18: shift one step (X = direction $D0); true when the limit 0 or $7F is reached.
bool Driver::fade_limit() {
    if (!br(X & 0x80)) {  // BMI $0B27: upward
        const int sum = A + m(0xD1);
        t(2 + 3);
        if (br(sum > 0xFF)) {  // BCS $0B23
            A = 0x7F;
            t(2 + 4);
            return true;
        }
        A = static_cast<std::uint8_t>(sum);
        t(2);                            // CMP A,#$7F
        if (br(A < 0x7F)) return false;  // BCC $0B35
        A = 0x7F;
        t(2 + 4);
        return true;
    }
    const int diff = A - m(0xD1);  // downward
    A = static_cast<std::uint8_t>(diff);
    t(2 + 3);
    if (br(A == 0)) return true;      // BEQ $0B30
    if (br(diff >= 0)) return false;  // BCS $0B35
    A = 0;
    t(2);
    return true;
}

// $143A: switch the sample of voice X (re-assign DIR slot $0200+4X, briefly playing SRCN 9 with the old
// loop address so the voice does not click), read the sample header (pitch correction $0104,
// Flags $64: noise, echo)
void Driver::voice_sample(std::uint8_t xv) {
    mark(0x143A);
    X = xv;
    t(4);  // PUSH X
    A = m(static_cast<std::uint16_t>(0xFCF4 + X));
    t(5);
    Y = 4;
    t(2);
    mul_ya(A, Y);
    t(9);
    set_ya(static_cast<std::uint16_t>(ya() + w16(0x24)));
    t(5);
    s16(ram::kPtr, ya());
    t(5);
    A = m(static_cast<std::uint16_t>(0x07EF + X));
    t(5);
    iow(4, 4, io::kDspAddr, A);  // Voice SRCN
    A = static_cast<std::uint8_t>(X << 2);
    t(2 + 2 + 2);
    X = A;
    t(2);
    m(0x0226) = m(static_cast<std::uint16_t>(0x0202 + X));
    t(5 + 5);
    m(0x0227) = m(static_cast<std::uint16_t>(0x0203 + X));
    t(5 + 5);
    iow(5, 5, io::kDspData, 0x09);
    const std::uint16_t src = w16(ram::kPtr);
    for (int i = 0; i < 4; ++i) {
        m(static_cast<std::uint16_t>(0x0200 + X + i)) = rd(static_cast<std::uint16_t>(src + i));
        t(i == 0 ? 2 + 6 + 6 : 2 + 6 + 6);
    }
    // Pointer to sample start minus 3: pitch correction and flags are stored there
    Y = 1;
    t(2);
    m(0x3D) = rd(static_cast<std::uint16_t>(src + 1));
    t(6 + 4);
    Y = 0;
    t(2);
    const std::uint8_t lo = rd(src);
    t(6 + 2);
    const int sub = lo - 3;
    m(0x3C) = static_cast<std::uint8_t>(sub);
    t(2 + 4);
    m(0x3D) = static_cast<std::uint8_t>(m(0x3D) - (sub < 0 ? 1 : 0));
    t(5);
    const std::uint16_t hdr = w16(0x3C);
    m(0x0104) = rd(hdr);
    t(6 + 5);
    Y = 1;
    t(2);
    m(0x0105) = rd(static_cast<std::uint16_t>(hdr + 1));
    t(6 + 5);
    Y = 2;
    t(2);
    A = rd(static_cast<std::uint16_t>(hdr + 2));
    t(6);
    m(0x64) = A;
    t(4);
    if (!br(!(A & 0x80))) {
        A &= 0x1F;
        t(2);
        iow(5, 5, io::kDspAddr, dsp::kFlg);
        t(4);  // AND $F3,#$E0
        {
            const std::uint8_t r = apu_.io_read(io::kDspData);
            t(1);
            apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r & 0xE0));
        }
        A |= ior(3, 3, io::kDspData);
        iow(4, 4, io::kDspData, A);  // FLG: Rauschfrequenz
        iow(5, 5, io::kDspAddr, dsp::kNon);
        t(5);  // OR $F3,$4C
        {
            const std::uint8_t r = apu_.io_read(io::kDspData);
            t(1);
            apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r | m(ram::kVoiceBit)));
        }
        t(4);
    } else {
        iow(5, 5, io::kDspAddr, dsp::kNon);
        t(5);  // AND $F3,$4D: no noise
        const std::uint8_t r = apu_.io_read(io::kDspData);
        t(1);
        apu_.io_write(io::kDspData, static_cast<std::uint8_t>(r & m(ram::kVoiceMask)));
    }
    X = xv;
    t(4);  // POP X
    A = m(static_cast<std::uint16_t>(0x07EF + X));
    t(5);
    iow(4, 4, io::kDspAddr, A);
    iow(4, 4, io::kDspData, X);  // SRCN = voice
    t(5);
}

// $14BC: Pitch from note value (YA, 1/240 semitone) via the octave table $1510/$1600
void Driver::pitch_calc() {
    mark(0x14BC);
    set_ya(static_cast<std::uint16_t>(ya() + 0x05A0));
    t(2 + 2 + 2 + 2 + 2 + 2 + 2);
    // Octave $46: under 10 octaves ($0A50 twentieths) from division by 240, otherwise fixed at 10, negative is 0
    t(2);                          // CMP Y,#$0A
    bool low = br(Y < 0x0A);       // BCC $14CF
    if (!low && !br(Y != 0x0A)) {  // BNE $14D5
        t(2);                      // CMP A,#$50
        low = !br(A >= 0x50);      // BCS $14D5
    }
    if (low) {
        m(0x46) = 0xFF;
        t(5 + 3);
    } else {
        t(2);                // CMP Y,#$80
        if (br(Y < 0x80)) {  // BCC $14E8
            m(0x46) = 0x0A;
            t(5);
        } else {
            m(0x46) = 0x00;
            t(5);
            set_ya(static_cast<std::uint16_t>(ya() + 0xDF20));
            t(2 + 2 + 2 + 2 + 2 + 2 + 2 + 3);
        }
    }
    X = 0xF0;
    t(2);
    div_ya(A, Y, X);
    t(12);
    t(5);                        // CMP $46,#$FF
    if (!br(m(0x46) != 0xFF)) {  // BNE $14F5
        m(0x46) = A;
        t(4);
    }
    m(ram::kTemp) = m(static_cast<std::uint16_t>(0x1510 + Y));
    t(5 + 4);
    m(ram::kTemp + 1) = m(static_cast<std::uint16_t>(0x1600 + Y));
    t(5 + 4);
    A = static_cast<std::uint8_t>(0x0A - m(0x46));
    t(2 + 2 + 3);
    if (!br(A == 0)) {  // BEQ $150D: Table value shifted right by (10 - octave)
        Y = A;
        t(2);
        for (;;) {
            std::uint16_t v = w16(ram::kTemp);
            v >>= 1;
            s16(ram::kTemp, v);
            t(4 + 4);
            --Y;
            if (!br(Y != 0, 4, 6)) break;
        }
    }
    set_ya(w16(ram::kTemp));
    t(5 + 5);
}
}  // namespace evermore::audio
