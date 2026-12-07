// Seite Control Prefs ($8D9C9E, Schleife $8D9E23): jede Richtung wechselt die Belegung ($0B21, Renn- und
// Angriffstaste). Select schaltet im Original Stereo und Mono um (SRAM $306000 Bit 0, Befehl $16); das fehlt, die
// Seite zeigt Stereo.
#include <array>

#include "core/bytes.h"
#include "scene/page.h"

namespace evermore {
namespace {

constexpr std::uint16_t kTitle = 0x2164, kHelp = 0x2192;                   // Bank $C5
constexpr std::array<std::uint16_t, 2> kConfiguration = {0x2172, 0x2182};  // "Configuration 1/2"
constexpr std::size_t kLayout = 0x0B21, kRunButton = 0x0B23, kAttackButton = 0x0B25;
constexpr std::array<std::uint16_t, 2> kAttackButtons = {0x8000, 0x0080}, kRunButtons = {0x0080, 0x8000};  // $8D9EFE
constexpr std::uint32_t kPadPicture = 0xCD3619, kStereo = 0xCD42D7, kExit = 0xCD40EC;
constexpr std::array<std::uint32_t, 2> kAssignment = {0xCD34F5, 0xCD3587};
constexpr std::uint8_t kAttr = 0x3A;

std::size_t layout_of(Bytes wram) {
    return peek_u16(wram, kLayout) != 0 ? 1u : 0u;
}

class ControlPrefsPage final : public Page {
public:
    void build(const PageContext& c) override {
        screen_ = {};
        screen_.frames = {{1, 4, 30, 12}, {1, 16, 30, 10}};
        screen_.windows = {page_window(PageSlot::Title, 1, 2, 14, 3, 7), page_window(PageSlot::Fifth, 17, 2, 15, 2),
                           page_window(PageSlot::Sixth, 19, 2, 28, 6, 3)};
        palettes_ = {{5, 0xA990}};
        page_print_rom(c, screen_.windows[0].text, kTitle);
        page_print_rom(c, screen_.windows[2].text, kHelp);
        configuration(c);
    }

    PageStep input(const PageContext& c, PadLatch& latch) override {
        if (latch.take(kPadDirections) != 0) {
            const std::size_t layout = 1 - layout_of(c.wram);
            write_u16(c.wram, kLayout, static_cast<std::uint16_t>(2 * layout));
            write_u16(c.wram, kAttackButton, kAttackButtons[layout]);
            write_u16(c.wram, kRunButton, kRunButtons[layout]);
            configuration(c);
            return {PageEvent::Changed, 0};
        }
        latch.take(static_cast<std::uint16_t>(Pad::Select));
        if (latch.take(static_cast<std::uint16_t>(Pad::Y | Pad::Start)) != 0) return {PageEvent::Leave, 0};
        return {};
    }

    void draw(const PageContext& c, std::vector<SpriteDraw>& out) override {
        out.push_back(page_sprite(kPadPicture, 124, 64, kAttr));
        out.push_back(page_sprite(kAssignment[layout_of(c.wram)], 124, 64, kAttr));
        out.push_back(page_sprite(kStereo, 234, 136, kAttr));
        out.push_back(page_sprite(kExit, 194, 14, kAttr));
    }

private:
    void configuration(const PageContext& c) {
        PageWindow* w = screen_.window(PageSlot::Fifth);
        if (!w) return;
        text_window_clear(w->text);
        page_print_rom(c, w->text, kConfiguration[layout_of(c.wram)]);
    }
};

}  // namespace

std::unique_ptr<Page> make_control_prefs_page() {
    return std::make_unique<ControlPrefsPage>();
}

}  // namespace evermore
