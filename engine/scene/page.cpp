#include "scene/page.h"

#include <algorithm>

#include "re/string_view.h"
#include "scene/name_entry.h"
#include "text/language.h"

namespace evermore {
namespace {

constexpr std::size_t kTextLimit = 256;
constexpr std::uint32_t kTextBank = 0xC50000;
constexpr std::uint8_t kIconAttr = 0x30;  // Priorität der Seitenfiguren ($06 = $30)

}  // namespace

PageWindow* PageScreen::window(PageSlot slot) {
    const auto it =
        std::find_if(windows.begin(), windows.end(), [slot](const PageWindow& w) { return w.slot == slot; });
    return it == windows.end() ? nullptr : &*it;
}

std::unique_ptr<Page> make_page(menu::RingCommand command) {
    switch (command) {
        case menu::RingCommand::BoyStatus:
            return make_status_page();
        case menu::RingCommand::DogStatus:
            return make_status_page(true);
        case menu::RingCommand::WeaponSkill:
            return make_weapon_skill_page();
        case menu::RingCommand::WindowPrefs:
            return make_window_prefs_page();
        case menu::RingCommand::Action:
            return make_action_page();
        case menu::RingCommand::ControlPrefs:
            return make_control_prefs_page();
        default:
            return nullptr;
    }
}

PageWindow page_window(PageSlot slot, int row, int col, int width, int height, int top, int line_gap) {
    return {slot, row, col, menu_window(width, height, top, line_gap)};
}

PageWindow page_heading() {
    return page_window(PageSlot::Title, 1, 2, text_language() ? 22 : 14, 3, 7);
}

std::vector<std::uint8_t> page_rom_text(Bytes rom, std::uint32_t snes) {
    std::vector<std::uint8_t> out;
    for (std::size_t at = hirom_to_file(snes); at < rom.size() && out.size() < kTextLimit && rom[at] != 0; ++at)
        out.push_back(rom[at]);
    out.push_back(0);
    return localized(std::move(out), snes);
}

std::vector<std::uint8_t> page_ram_text(Bytes wram, std::size_t at) {
    std::vector<std::uint8_t> out;
    for (; at < wram.size() && out.size() < kTextLimit && wram[at] != 0; ++at) out.push_back(wram[at]);
    out.push_back(0);
    return out;
}

void page_print(const PageContext& c, TextWindow& w, std::vector<std::uint8_t> text) {
    TextWriter(w, c.font, std::move(text)).run();
}

void page_print(const PageContext& c, TextWindow& w, re::string_view text) {
    std::vector<std::uint8_t> raw(text.begin(), text.end());
    raw.push_back(0);
    page_print(c, w, std::move(raw));
}

void page_print_rom(const PageContext& c, TextWindow& w, std::uint16_t offset) {
    page_print(c, w, page_rom_text(c.rom, kTextBank + offset));
}

void page_newline(const PageContext& c, TextWindow& w) {
    text_newline(w, c.font);
}

SpriteDraw page_sprite(std::uint32_t metasprite, int x, int y, std::uint8_t attr) {
    SpriteDraw d;
    d.x = static_cast<std::uint16_t>(x);
    d.y = static_cast<std::uint16_t>(y);
    d.attr = attr;
    d.metasprite = metasprite;
    return d;
}

void PageIcon::start(const PageContext& c, std::uint16_t animation, std::uint16_t block, std::uint8_t palette_row) {
    block_ = {};
    block_.start_script(action_script(SpriteRom(c.rom), animation));
    address_ = block;
    row_ = palette_row;
    active_ = true;
}

void PageIcon::draw(const PageContext& c, int x, int y, std::vector<SpriteDraw>& out) {
    if (!active_) return;
    anim_tick(SpriteRom(c.rom), block_, address_);
    if (const std::uint32_t body = block_.body())
        out.push_back(page_sprite(body, x, y, static_cast<std::uint8_t>(kIconAttr | row_)));
}

}  // namespace evermore
