#include "sprite/obj_palette_snes.h"

#include <algorithm>

#include "sprite/sprite_rom.h"

namespace evermore {
namespace {
constexpr int kObjFirstColor = 129;  // $90CFFE: 16 * Zeile + $80 + erste Farbe 1
}

void ObjPaletteSnes::load(int row, std::uint16_t ptr, bool forced_blank) {
    const int r = row & 7;
    loaded[static_cast<std::size_t>(r)] = ptr;
    const Upload u{kObjFirstColor + 16 * r, read_obj_palette(rom_, ptr)};
    if (!forced_blank) {
        queue_.push_back(u);
        return;
    }
    std::copy(u.colors.begin(), u.colors.end(), cgram.begin() + (u.first - 128));
}

void ObjPaletteSnes::nmi() {
    for (const Upload& u : queue_) std::copy(u.colors.begin(), u.colors.end(), cgram.begin() + (u.first - 128));
    queue_.clear();
}

void ObjPaletteSnes::write(PpuState& s) const {
    std::copy(cgram.begin(), cgram.end(), s.cgram.begin() + 128);
}

}  // namespace evermore
