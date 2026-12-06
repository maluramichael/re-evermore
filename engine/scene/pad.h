#pragma once
// Eingabe der Szenen: Tasten wie der Controller sie liefert und die Tastenwiederholung des Spiels.
#include <cstdint>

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

// $808838: eine neue Taste wirkt sofort, eine gehaltene nach 15 Bildern ($0347), danach alle 5 ($0349). mask wie
// der Aufrufer sie anlegt (Namenseingabe $DF00, Lademenü $9F00). Wie im Original zählt eine neu gedrückte Taste als
// gehalten, solange eine Taste des vorigen Drucks noch gehalten ist (BIT $0345): sie wirkt dann erst mit der
// Wiederholung.
class KeyRepeat {
public:
    explicit KeyRepeat(std::uint16_t mask) : mask_(mask) {}
    // Tasten, die in diesem Bild wirken.
    std::uint16_t update(std::uint16_t buttons);

private:
    std::uint16_t mask_;
    std::uint16_t held_prev_ = 0;  // $0345
    int count_ = 15;               // $0343
};

}  // namespace evermore
