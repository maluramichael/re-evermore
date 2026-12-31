#pragma once
// Scene input: buttons as reported by the controller and the game's key repeat behavior.
#include <cstddef>
#include <cstdint>
#include "core/span.h"

#include "core/bytes.h"

namespace evermore {

// Tasten wie $4218/$0104 sie liefern.
enum class Pad : std::uint16_t {
    B = 0x8000,
    Y = 0x4000,
    Select = 0x2000,
    Start = 0x1000,
    Up = 0x0800,
    Down = 0x0400,
    Left = 0x0200,
    Right = 0x0100,
    A = 0x0080,
    X = 0x0040,
    L = 0x0020,
    R = 0x0010,
};

// The twelve buttons as settings, in the order of the launcher and the menu: key in evermore.ini [keys], label, group
// of the launcher and the key name of the default. Arrows for the D-pad, WASD like the diamond of the SNES pad.
struct PadButton {
    Pad pad;
    const char* key;
    const char* label;
    const char* group;
    const char* default_key;
};
constexpr PadButton kPadButtons[] = {
    {Pad::Up, "up", "Up", "Move", "Up"},
    {Pad::Down, "down", "Down", "Move", "Down"},
    {Pad::Left, "left", "Left", "Move", "Left"},
    {Pad::Right, "right", "Right", "Move", "Right"},
    {Pad::A, "a", "A button", "Buttons", "D"},
    {Pad::B, "b", "B button", "Buttons", "S"},
    {Pad::X, "x", "X button", "Buttons", "W"},
    {Pad::Y, "y", "Y button", "Buttons", "A"},
    {Pad::L, "l", "L button", "Buttons", "Q"},
    {Pad::R, "r", "R button", "Buttons", "E"},
    {Pad::Start, "start", "Start", "Buttons", "Enter"},
    {Pad::Select, "select", "Select", "Buttons", "Backspace"},
};

constexpr std::uint16_t operator|(Pad a, Pad b) {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(a) | static_cast<std::uint16_t>(b));
}
constexpr std::uint16_t operator|(std::uint16_t a, Pad b) {
    return static_cast<std::uint16_t>(a | static_cast<std::uint16_t>(b));
}
constexpr bool pressed(std::uint16_t buttons, Pad p) {
    return (buttons & static_cast<std::uint16_t>(p)) != 0;
}
constexpr std::uint16_t kPadDirections = Pad::Up | Pad::Down | Pad::Left | Pad::Right;

// $808838: a new button acts immediately, a held one after 15 frames ($0347), then every 5 ($0349). mask is set up by
// the caller (name entry $DF00, load menu $9F00). As in the original, a newly pressed button counts as held
// while any button from the previous press is still held (BIT $0345): it then acts only on repeat.
class KeyRepeat {
public:
    explicit KeyRepeat(std::uint16_t mask) : mask_(mask) {}
    // Buttons that act in this frame.
    std::uint16_t update(std::uint16_t buttons);

private:
    std::uint16_t mask_;
    std::uint16_t held_prev_ = 0;  // $0345
    int count_ = 15;               // $0343
};

// $0104 as maintained by the joypad poll in the NMI ($80847A): $0104 = held & ~(previously held ^ $0104). A newly
// pressed button sets its bit; it remains set while held and until consumed (TRB $0104, $808597).
// After consumption it stays clear until the button is released and pressed again. Menus that never consume it see
// the held state (KeyRepeat); the load prompt consumes it and sees only new presses.
class PadLatch {
public:
    void update(std::uint16_t held) {
        latch_ = static_cast<std::uint16_t>(held & ~(prev_ ^ latch_));
        prev_ = held;
    }
    // Bits from mask that are set; they are consumed afterward.
    std::uint16_t take(std::uint16_t mask) {
        const auto got = static_cast<std::uint16_t>(latch_ & mask);
        latch_ = static_cast<std::uint16_t>(latch_ & ~got);
        return got;
    }
    std::uint16_t held() const { return prev_; }      // $0EC8
    std::uint16_t latched() const { return latch_; }  // $0104, ohne abzuholen
    // Einstieg aus einem WRAM-Abzug.
    void restore(std::uint16_t held, std::uint16_t latch) {
        prev_ = held;
        latch_ = latch;
    }

private:
    std::uint16_t prev_ = 0;   // $0EC8
    std::uint16_t latch_ = 0;  // $0104
};

// $0104 and $0EC8 in game state ($7E).
constexpr std::size_t kPadLatchAddress = 0x0104, kPadHeldAddress = 0x0EC8;

// $0104 aus dem Abbild nach dem NMI eines Bildes mit den Tasten held ($80847A).
inline PadLatch read_pad_latch(evermore::span<const std::uint8_t> wram, std::uint16_t held) {
    PadLatch latch;
    latch.restore(peek_u16(wram, kPadHeldAddress), peek_u16(wram, kPadLatchAddress));
    latch.update(held);
    return latch;
}

inline void store_pad_latch(evermore::span<std::uint8_t> wram, const PadLatch& latch) {
    if (wram.size() <= kPadHeldAddress + 1) return;
    write_u16(wram, kPadHeldAddress, latch.held());
    write_u16(wram, kPadLatchAddress, latch.latched());
}

// $808597 (TRB $0104): consume bits from mask that are set in the image.
inline std::uint16_t take_buttons(evermore::span<std::uint8_t> wram, std::uint16_t mask) {
    const std::uint16_t latch = peek_u16(wram, kPadLatchAddress);
    write_u16(wram, kPadLatchAddress, static_cast<std::uint16_t>(latch & ~mask));
    return static_cast<std::uint16_t>(latch & mask);
}

}  // namespace evermore
