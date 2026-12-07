// Seite Window Prefs ($8D9A71, Schleife $8D9BBB): links und rechts wählen das Muster ($0B15), oben und unten den
// Rahmenstil ($0B17) aller Fenster. Die Vorschau und das Wechseln sind aus dem Code, im Orakel nur öffnen und Y.
#include "core/bytes.h"
#include "scene/page.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr std::uint16_t kTitle = 0x1F79, kHelp = 0x1F86;  // Bank $C5
constexpr std::uint16_t kFirstPattern = 0x1F64, kLastPattern = 0x1FE4, kPatternStep = 0x10;
constexpr std::uint16_t kLastStyle = 0x14;
constexpr std::uint32_t kPadUpDown = 0xCD3CD8, kPadLeftRight = 0xCD3D2E;
constexpr std::uint8_t kPadAttr = 0x3A;

std::uint16_t next_pattern(std::uint16_t pattern, bool forward) {
    if (forward) return pattern == kLastPattern ? kFirstPattern : static_cast<std::uint16_t>(pattern + kPatternStep);
    return pattern == kFirstPattern ? kLastPattern : static_cast<std::uint16_t>(pattern - kPatternStep);
}

std::uint16_t next_style(std::uint16_t style, bool forward) {
    if (forward) return style >= kLastStyle ? std::uint16_t{0} : static_cast<std::uint16_t>(style + 2);
    return style < 2 ? kLastStyle : static_cast<std::uint16_t>(style - 2);
}

class WindowPrefsPage final : public Page {
public:
    void build(const PageContext& c) override {
        screen_ = {};
        screen_.frames = {{1, 4, 30, 13}, {1, 17, 30, 9}};
        screen_.preview = PageFrame{4, 7, 24, 2};
        screen_.windows = {page_window(PageSlot::Title, 1, 2, 14, 3, 7), page_window(PageSlot::Second, 18, 2, 28, 7)};
        palettes_ = {{5, 0xA990}};
        page_print_rom(c, screen_.windows[0].text, kTitle);
        page_print_rom(c, screen_.windows[1].text, kHelp);
    }

    PageStep input(const PageContext& c, PadLatch& latch) override {
        const std::uint16_t now = repeat_.update(latch.latched());  // $8D9BDD, ohne abzuholen
        if (pressed(now, Pad::Left) || pressed(now, Pad::Right)) {
            write_u16(c.wram, script::kWindowPatternOption,
                      next_pattern(peek_u16(c.wram, script::kWindowPatternOption), pressed(now, Pad::Right)));
            return {PageEvent::Changed, 0};
        }
        if (pressed(now, Pad::Up) || pressed(now, Pad::Down)) {
            write_u16(c.wram, script::kWindowStyleOption,
                      next_style(peek_u16(c.wram, script::kWindowStyleOption), pressed(now, Pad::Down)));
            return {PageEvent::Changed, 0};
        }
        if (pressed(now, Pad::Y) || pressed(now, Pad::Start)) return {PageEvent::Leave, 0};
        return {};
    }

    void draw(const PageContext&, std::vector<SpriteDraw>& out) override {
        out.push_back(page_sprite(kPadUpDown, 62, 82, kPadAttr));
        out.push_back(page_sprite(kPadLeftRight, 61, 119, kPadAttr));
    }

private:
    KeyRepeat repeat_{0x5F00};
};

}  // namespace

std::unique_ptr<Page> make_window_prefs_page() {
    return std::make_unique<WindowPrefsPage>();
}

}  // namespace evermore
