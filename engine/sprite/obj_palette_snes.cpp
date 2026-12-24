#include "sprite/obj_palette_snes.h"

#include <algorithm>

#include "sprite/sprite_rom.h"

namespace evermore {

// C++14 wants a definition for a constant that is used by reference.
constexpr int ObjPaletteSnes::kFirstColor;
namespace {
// CGRAM-Warteschlange $7E1294: Ring von $E0 Byte zu 7 Byte je Eintrag ($808643). Mehr Einträge vor einem NMI
// überschreiben im Original ungesendete; hier werden sie verworfen und gezählt.
constexpr std::size_t kQueueEntries = 0xE0 / 7;
}  // namespace

void ObjPaletteSnes::load(int row, std::uint16_t ptr, bool forced_blank) {
    const int r = row & 7;
    loaded[static_cast<std::size_t>(r)] = ptr;
    const auto colors = rom_.obj_palette(ptr);
    const int first = row_first_color(r);
    if (!forced_blank) return queue(first, colors);
    std::copy(colors.begin(), colors.end(), cgram.begin() + (first - kFirstColor));
}

void ObjPaletteSnes::queue(int first, evermore::span<const std::uint16_t> colors) {
    if (queue_.size() >= kQueueEntries || first < kFirstColor || first > 255) {
        ++dropped_;
        return;
    }
    const auto n = std::min<std::size_t>(colors.size(), static_cast<std::size_t>(256 - first));
    queue_.push_back(
        {first, std::vector<std::uint16_t>(colors.begin(), colors.begin() + static_cast<std::ptrdiff_t>(n))});
}

void ObjPaletteSnes::nmi() {
    for (const Upload& u : queue_) std::copy(u.colors.begin(), u.colors.end(), cgram.begin() + (u.first - kFirstColor));
    queue_.clear();
}

void ObjPaletteSnes::map_load(evermore::span<const std::uint16_t> buffer) {
    cgram.fill(0);
    std::copy_n(buffer.begin(), std::min(buffer.size(), cgram.size()), cgram.begin());
}

void ObjPaletteSnes::write(PpuState& s) const {
    std::copy(cgram.begin(), cgram.end(), s.cgram.begin() + kFirstColor);
}

}  // namespace evermore
