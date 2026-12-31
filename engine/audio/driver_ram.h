#pragma once
// Sound driver addresses in sound RAM and SPC700 and S-DSP registers used by the reimplementation (audio/driver)
// Their meanings are documented as far as understood (secret-of-evermore-re docs/audio.md); routine-local temporaries
// are documented where they are used.
#include <cstdint>

namespace evermore::audio {

// SPC700 registers ($F0-$FF)
namespace io {
constexpr std::uint16_t kControl = 0xF1;  // Timers on/off, clear ports, map IPL ROM
constexpr std::uint16_t kDspAddr = 0xF2;
constexpr std::uint16_t kDspData = 0xF3;
constexpr std::uint16_t kPort0 = 0xF4;  // Parameter (low)
constexpr std::uint16_t kPort1 = 0xF5;  // Parameter (high)
constexpr std::uint16_t kPort2 = 0xF6;  // Command counter
constexpr std::uint16_t kPort3 = 0xF7;  // Command
constexpr std::uint16_t kTimer0Target = 0xFA;
constexpr std::uint16_t kTimer1Target = 0xFB;
constexpr std::uint16_t kTimer2Target = 0xFC;
constexpr std::uint16_t kTimer0Out = 0xFD;  // DSP tick, 50 Hz
constexpr std::uint16_t kTimer1Out = 0xFE;  // Sequencer, 50 Hz
constexpr std::uint16_t kTimer2Out = 0xFF;  // Volume ramp, 2 kHz
}  // namespace io

// Global S-DSP registers (voice registers: voice * $10 + 0..9, tables $07DF-$0824 in the driver)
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

// Driver variables (direct page, cleared on entry)
namespace ram {
constexpr std::uint16_t kPtr = 0x00;     // $00/$01: pointer for [$00]+Y
constexpr std::uint16_t kState7 = 0x07;  // State bits: .0 sound effect, .1 sequencer on, .3 envelopes only, .4 no music
constexpr std::uint16_t kState8 = 0x08;  // .1 queue full, .2 pitch envelope, .3 poll ports, .4 sound effect
constexpr std::uint16_t kState9 = 0x09;  // .1 command accepted
constexpr std::uint16_t kInstr = 0x20;   // $20/$21: pointer to the instrument
constexpr std::uint16_t kSfx = 0x22;     // $22/$23: pointer into the sound effect table
constexpr std::uint16_t kVoice = 0x28;   // current voice
constexpr std::uint16_t kTable = 0x29;   // $29/$2A: pointer from $1063
constexpr std::uint16_t kVoiceField = 0x2D;  // voice + field (envelope index)
constexpr std::uint16_t kTemp = 0x3A;        // $3A/$3B: temporary storage
constexpr std::uint16_t kVoiceBit = 0x4C;    // bit for the current voice
constexpr std::uint16_t kVoiceMask = 0x4D;   // ~bit for the current voice
constexpr std::uint16_t kVoiceNum = 0x4E;    // voice being assigned
constexpr std::uint16_t kInstrFlags = 0x4F;  // instrument flags for the voice
constexpr std::uint16_t kTrack = 0x8B;       // current track
constexpr std::uint16_t kCounter = 0xED;     // last accepted counter (port 2)
}  // namespace ram

// Tables per voice (+X) or per track (+X)
namespace tab {
constexpr std::uint16_t kVoiceFlags = 0x0067;  // instrument flags
constexpr std::uint16_t kVoiceState = 0x006F;  // 0 free, $80 assigned
constexpr std::uint16_t kTrackPtrLo = 0x008F;  // track pointer
constexpr std::uint16_t kTrackPtrHi = 0x00A3;
constexpr std::uint16_t kTrackWait = 0x00B7;   // track wait time
constexpr std::uint16_t kVolTargetL = 0x0228;  // target for the left volume ramp
constexpr std::uint16_t kVolTargetR = 0x0230;  // ... right
constexpr std::uint16_t kVoiceCtl = 0x0246;    // .0 released, .1 sound effect
constexpr std::uint16_t kTrackState = 0x0366;  // 0 stopped, 2 waiting, 4 reading, 8 sliding
constexpr std::uint16_t kTrackVolume = 0x05C3;
constexpr std::uint16_t kQueueCmd = 0x1087;  // Command Queue (24 slots)
constexpr std::uint16_t kQueueP0 = 0xFD04;
constexpr std::uint16_t kQueueP1 = 0xFD1C;
}  // namespace tab

// Tables in the driver image
namespace drv {
constexpr std::uint16_t kAccept = 0x0BA5;   // acceptance per command
constexpr std::uint16_t kExecute = 0x1DFC;  // execution per command
constexpr std::uint16_t kOpcodes = 0x1C51;  // sequence commands $E0-$FF
constexpr std::uint16_t kLoader = 0xFE80;   // loader, copied to $0000
}  // namespace drv

}  // namespace evermore::audio
