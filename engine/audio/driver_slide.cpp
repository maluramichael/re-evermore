// Rebuild of the sound driver, part 4: pitch slides of a track, and the voice that sounds on without a new attack.
// Written like driver.cpp (cycles per original instruction, accesses on their exact cycle).
//
// Event $EC (release the note first) or $EB starts a slide. From then on the track holds packed steps instead of
// events: the upper half of a byte is a pitch step (1 to 15 mean -7 to +7, in 1/20 semitone), the lower half its length
// in sequencer ticks, 0 goes straight on to the next step. A byte with an empty upper half is a command: 0 back to the
// events, 1 wait as long as the next byte says, 2 release the note, 3 to 15 a wide step (next byte, signed). No song
// and no sound effect of the game uses slides.
#include "audio/driver.h"
#include "audio/driver_ram.h"

namespace evermore::audio {

namespace {

constexpr std::uint16_t kSlideLo = 0x02C6;  // per track: distance from the note, 16 bits
constexpr std::uint16_t kSlideHi = 0x02DA;
constexpr std::uint16_t kTrackVoice = 0x0627;  // per track: its voice, bit 7: none
constexpr std::uint16_t kVoiceOwner = 0x00D2;  // per voice: track + $80
constexpr std::uint16_t kVoicePitch = 0xFCD4;  // per voice: pitch, 16 bits

}  // namespace

// $1762: the track reads slide steps from now on; true when it is back at the events
bool Driver::seq_slide_start() {
    A = 6;
    t(2);
    m(static_cast<std::uint16_t>(tab::kTrackState + X)) = A;
    t(6 + 3);
    return seq_slide();
}

// $173B: a step of the slide sounds; true when the track is back at the events
bool Driver::seq_slide_wait() {
    mark(0x173B);
    t(8);
    poll();
    X = m(ram::kTrack);
    t(3);
    const std::uint8_t left = --m(static_cast<std::uint16_t>(tab::kTrackWait + X));
    t(5);
    if (br(left != 0)) return false;
    t(4);
    return seq_slide_start();
}

// $17E8: read slide steps until one takes time; true when the track is back at the events
bool Driver::seq_slide() {
    for (;;) {
        mark(0x17E8);
        t(8);
        poll();
        X = m(ram::kTrack);
        t(3);
        m(ram::kTemp) = m(static_cast<std::uint16_t>(kSlideLo + X));
        t(5 + 4);
        m(ram::kTemp + 1) = m(static_cast<std::uint16_t>(kSlideHi + X));
        t(5 + 4);
        t(8);
        const std::uint8_t step = seq_byte();
        std::uint8_t ticks = step & 0x0F;
        t(2 + 2 + 4);
        A = static_cast<std::uint8_t>(step >> 4);
        t(2 + 4 * 2);
        if (!br(A == 0)) {
            A = static_cast<std::uint8_t>(A - 8);
            t(2 + 2);
        } else {
            t(4 + 2 + 2);
            if (!br(step != 0)) {
                t(3);
                m(static_cast<std::uint16_t>(tab::kTrackState + X)) = 4;
                t(2 + 6 + 3);
                return true;
            }
            t(2);
            if (!br(step != 1)) {
                t(8);
                seq_slide_hold(seq_byte());
                return false;
            }
            t(2);
            if (!br(step != 2)) {
                t(8);
                seq_release(X);
                if (unsupported_) return false;
                t(4);
                continue;
            }
            ticks = m(static_cast<std::uint16_t>(tab::kTrackWait + X));
            t(4 + 4);
            t(8);
            A = seq_byte();
            t(4);
        }
        seq_slide_by(A);
        if (unsupported_) return false;
        X = m(ram::kTrack);
        t(3 + 4 + 2);
        if (br(ticks == 0)) continue;
        seq_slide_hold(ticks);
        return false;
    }
}

// $1825 and $183D: the step sounds for that many ticks
void Driver::seq_slide_hold(std::uint8_t ticks) {
    m(static_cast<std::uint16_t>(tab::kTrackWait + X)) = ticks;
    t(5 + 8);
    A = 8;
    t(2);
    m(static_cast<std::uint16_t>(tab::kTrackState + X)) = A;
    t(6 + 5 + 3);
}

// $1808: move the distance from the note by step (signed) and set the pitch
void Driver::seq_slide_by(std::uint8_t step) {
    A = step;
    Y = 0;
    t(2 + 2);
    if (!br(!(A & 0x80))) {
        --Y;
        t(2);
    }
    set_ya(static_cast<std::uint16_t>(ya() + w16(ram::kTemp)));
    t(5);
    m(static_cast<std::uint16_t>(kSlideLo + X)) = A;
    t(6);
    m(static_cast<std::uint16_t>(kSlideHi + X)) = Y;
    t(2 + 6);
    m(0x8C) = 0;  // no new attack
    t(5 + 8);
    seq_sound();
}

// $18FF: no new attack. Goes on with the voice of the track and returns true, false when the track has lost it.
bool Driver::seq_keep_voice() {
    mark(0x18FF);
    const std::uint8_t voice = m(static_cast<std::uint16_t>(kTrackVoice + X));
    t(5);
    if (!br((voice & 0x80) != 0)) {
        A = static_cast<std::uint8_t>(X | 0x80);
        t(2 + 2 + 2 + 5);
        if (!br(A != m(static_cast<std::uint16_t>(kVoiceOwner + voice)))) {
            A = Y = voice;
            t(2 + 2 + 4);
            seq_note_voice();
            return true;
        }
    }
    ++m(0x8C);
    t(4);
    m(ram::kState7) &= static_cast<std::uint8_t>(~0x08);
    t(4);
    return false;
}

// $19BA and $1DB4: write the pitch $52 to every voice of the track; pitch_hi already holds the last addition
void Driver::seq_voice_pitch(std::uint8_t pitch_hi) {
    mark(0x19BA);
    m(0x3D) = pitch_hi;
    t(4);
    m(0x3C) = m(0x52);
    t(5);
    s16(ram::kPtr, kVoicePitch);
    t(5 + 5);
    const auto owner = static_cast<std::uint8_t>(X | 0x80);
    t(2 + 2 + 8);
    m(ram::kTemp) = owner;
    t(4 + 2 + 2 + 2 + 2);
    for (int voice = 7; voice >= 0; --voice) {
        t(4);
        if (!br(m(static_cast<std::uint16_t>(kVoiceOwner + voice)) != owner, 5, 7)) {
            m(static_cast<std::uint16_t>(kVoicePitch + 2 * voice + 1)) = m(0x3D);
            t(3 + 7 + 2);
            m(static_cast<std::uint16_t>(kVoicePitch + 2 * voice)) = m(0x3C);
            t(3 + 7 + 2);
        }
        t(2 + 2 + 2);
        br(voice > 0);
    }
    t(5 + 4);
}

}  // namespace evermore::audio
