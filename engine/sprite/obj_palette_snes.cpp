#include "sprite/obj_palette_snes.h"

#include <algorithm>

#include "sprite/sprite_rom.h"

namespace evermore {
namespace {
constexpr int kObjFirstColor = 129;  // $90CFFE: 16 * Zeile + $80 + erste Farbe 1
// CGRAM-Warteschlange $7E1294: Ring von $E0 Byte zu 7 Byte je Eintrag ($808643). Mehr Einträge vor einem NMI
// überschreiben im Original ungesendete; hier werden sie verworfen und gezählt.
constexpr std::size_t kQueueEntries = 0xE0 / 7;
}  // namespace

void ObjPaletteSnes::load(int row, std::uint16_t ptr, bool forced_blank) {
    const int r = row & 7;
    loaded[static_cast<std::size_t>(r)] = ptr;
    const Upload u{kObjFirstColor + 16 * r, rom_.obj_palette(ptr)};
    if (!forced_blank) {
        if (queue_.size() < kQueueEntries)
            queue_.push_back(u);
        else
            ++dropped_;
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
