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
    const auto colors = rom_.obj_palette(ptr);
    const int first = kObjFirstColor + 16 * r;
    if (!forced_blank) return queue(first, colors);
    std::copy(colors.begin(), colors.end(), cgram.begin() + (first - 128));
}

void ObjPaletteSnes::queue(int first, std::span<const std::uint16_t> colors) {
    if (queue_.size() >= kQueueEntries || first < 128 || first > 255) {
        ++dropped_;
        return;
    }
    const auto n = std::min<std::size_t>(colors.size(), static_cast<std::size_t>(256 - first));
    queue_.push_back(
        {first, std::vector<std::uint16_t>(colors.begin(), colors.begin() + static_cast<std::ptrdiff_t>(n))});
}

void ObjPaletteSnes::nmi() {
    for (const Upload& u : queue_) std::copy(u.colors.begin(), u.colors.end(), cgram.begin() + (u.first - 128));
    queue_.clear();
}

void ObjPaletteSnes::map_load(std::span<const std::uint16_t> buffer) {
    cgram.fill(0);
    std::copy_n(buffer.begin(), std::min(buffer.size(), cgram.size()), cgram.begin());
}

void ObjPaletteSnes::write(PpuState& s) const {
    std::copy(cgram.begin(), cgram.end(), s.cgram.begin() + 128);
}

}  // namespace evermore
