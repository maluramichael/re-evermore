// Seite Weapon Skill ($8D88C6): je Waffenklasse eine Seite mit vier Zeilen, Schleifen $8D90F6 (Schwerter), $8D93EE
// (Äxte) und $8D96D9 (Speere). R blättert zur nächsten Klasse. Im Orakel sind keine Waffen dieser Klassen im Besitz:
// Namen, Stufen, Symbole und das Bewegen der Auswahl sind aus dem Code, nicht gemessen.
#include <array>
#include <string>

#include "core/bytes.h"
#include "scene/page.h"
#include "text/number.h"

namespace evermore {
namespace {

constexpr int kRows = 4;

// Eine Klasse: Titel (Bank $C5), Tabellen in Bank $8D (je Zeile Waffe, je angelegter Waffe die erste Zeile), Grafik
// der gewählten Waffe und Tastenbild der nächsten Klasse.
struct WeaponClass {
    std::uint16_t title;
    std::uint32_t weapons, first_row;
    std::array<std::uint16_t, kRows> picture;
    std::uint32_t next_sprite;
};
constexpr std::array<WeaponClass, 3> kClasses = {
    {{0x1FD6, 0x8D9346, 0x8D934E, {0x5FCA, 0x5FCE, 0x5FCE, 0x5FCE}, 0xCD4229},
     {0x1FDD, 0x8D9636, 0x8D963E, {0x5FD2, 0x5FD2, 0x5FD2, 0x5FD2}, 0xCD424D},
     {0x1FE2, 0x8D9921, 0x8D9929, {0x5FD6, 0x5FD6, 0x5FD6, 0x5FD6}, 0xCD428A}}};
constexpr std::uint32_t kClassOfWeapon = 0xC50042;  // Wort je Waffe: 0, 2, 4, bei der Bazooka 6
constexpr std::uint32_t kDescriptions = 0xC5005E;   // Wort je Waffe (Bank $C5)
constexpr std::uint32_t kWeaponName = 0xC40002;     // im Waffensatz
constexpr std::uint32_t kWeaponPalette = 0xC40004;  // im Waffensatz, OBJ-Zeile 2
constexpr std::size_t kWeapon = 0x0ABA;
constexpr std::size_t kSkillPoints = 0x0ADD, kSkillLevel = 0x0ADE;  // je Waffe ein Byte
constexpr std::uint32_t kExitSprite = 0xCD40EC;
constexpr std::uint8_t kButtonAttr = 0x38, kRowIconRow = 2;
constexpr std::uint16_t kPictureBlock = 0x06A3, kRowBlock = 0x06B3, kBlockSize = 16;
constexpr std::uint8_t kSoundMove = 0x03;
constexpr std::array<PageSlot, kRows> kRowSlots = {PageSlot::Second, PageSlot::Third, PageSlot::Fourth,
                                                   PageSlot::Fifth};

std::uint16_t rom_word(Bytes rom, std::uint32_t snes) {
    return peek_u16(rom, hirom_to_file(snes));
}

class WeaponSkillPage final : public Page {
public:
    void build(const PageContext& c) override {
        if (class_ < 0) {  // $8E93CD: die erste Seite folgt aus der angelegten Waffe
            const int kind = rom_word(c.rom, kClassOfWeapon + peek_u16(c.wram, kWeapon)) / 2;
            class_ = kind < static_cast<int>(kClasses.size()) ? kind : 0;
        }
        row_ = rom_word(c.rom, current().first_row + peek_u16(c.wram, kWeapon)) / 2 % kRows;
        layout();
        PageWindow* title = screen_.window(PageSlot::Title);
        if (title) page_print_rom(c, title->text, current().title);
        for (int i = 0; i < kRows; ++i) row_text(c, i);
        for (int i = 0; i < kRows; ++i) {
            PageIcon& icon = row_icons_[static_cast<std::size_t>(i)];
            icon.stop();
            if (owned(c, weapon(c, i)))
                icon.start(c, c.tables.entry(c.tables.weapon_entry(weapon(c, i))).animation,
                           static_cast<std::uint16_t>(kRowBlock + kBlockSize * i), kRowIconRow);
        }
        select(c);
    }

    PageStep input(const PageContext& c, PadLatch& latch) override {
        // $8D91EE: Richtungen mit Tastenwiederholung, ohne abzuholen; R, Y und Start.
        const std::uint16_t now = repeat_.update(latch.latched());
        if (pressed(now, Pad::Up) || pressed(now, Pad::Left)) return move(c, -1);
        if (pressed(now, Pad::Down) || pressed(now, Pad::Right)) return move(c, +1);
        if (pressed(now, Pad::R)) {
            class_ = (class_ + 1) % static_cast<int>(kClasses.size());
            return {PageEvent::Rebuild, 0};
        }
        if (pressed(now, Pad::Y) || pressed(now, Pad::Start)) return {PageEvent::Leave, 0};
        return {};
    }

    void draw(const PageContext& c, std::vector<SpriteDraw>& out) override {
        for (int i = 0; i < kRows; ++i) row_icons_[static_cast<std::size_t>(i)].draw(c, 0x14, 0x30 + 0x20 * i, out);
        out.push_back(page_sprite(current().next_sprite, 144, 14, kButtonAttr));
        out.push_back(page_sprite(kExitSprite, 210, 14, kButtonAttr));
        picture_.draw(c, 0xD0, 0x70, out);
    }

private:
    const WeaponClass& current() const { return kClasses[static_cast<std::size_t>(class_)]; }
    std::uint16_t weapon(const PageContext& c, int row) const {
        return rom_word(c.rom, current().weapons + 2u * static_cast<unsigned>(row));
    }
    static bool owned(const PageContext& c, std::uint16_t weapon) {
        const menu::RamFlag flag = c.tables.weapon_owned(weapon);
        return (peek_u16(c.wram, flag.address) & flag.mask) != 0;
    }

    void layout() {
        screen_ = {};
        screen_.frames = {{1, 4, 20, 4},  {1, 8, 20, 4},  {1, 12, 20, 4},
                          {1, 16, 20, 4}, {1, 20, 30, 6}, {21, 4, 10, 16}};
        screen_.windows = {page_window(PageSlot::Title, 1, 2, 14, 3, 7)};
        for (int i = 0; i < kRows; ++i)
            screen_.windows.push_back(page_window(kRowSlots[static_cast<std::size_t>(i)], 5 + 4 * i, 4, 16, 2, 2));
        screen_.windows.push_back(page_window(PageSlot::Sixth, 21, 2, 28, 4));
        palettes_ = {{1, 0xAA90}, {4, 0xA990}};
    }

    // Name links, rechts Stufe und Prozent der nächsten ($8D8D52).
    void row_text(const PageContext& c, int row) {
        const std::uint16_t w = weapon(c, row);
        PageWindow* line = screen_.window(kRowSlots[static_cast<std::size_t>(row)]);
        if (!line || !owned(c, w)) return;
        page_print_rom(c, line->text, rom_word(c.rom, kWeaponName + c.tables.weapon_record(w)));
        line->text.x = 0;
        line->text.flags |= kTextRight;
        const std::size_t level = kSkillLevel + w, points = kSkillPoints + w;
        if (level >= c.wram.size()) return;
        std::string text(1, static_cast<char>('0' + c.wram[level]));
        text += ':';
        text += game_number((c.wram[points] * 100u) >> 8);
        page_print(c, line->text, text);
    }

    // $8D936A: Rahmen der Zeile hervorheben, Palette und Grafik der Waffe, Beschreibung.
    void select(const PageContext& c) {
        for (int i = 0; i < kRows; ++i) screen_.frames[static_cast<std::size_t>(i)].selected = i == row_;
        const std::uint16_t w = weapon(c, row_);
        palettes_ = {{1, 0xAA90}, {4, 0xA990}, {2, rom_word(c.rom, kWeaponPalette + c.tables.weapon_record(w))}};
        PageWindow* text = screen_.window(PageSlot::Sixth);
        if (!text) return;
        text_window_clear(text->text);
        picture_.stop();
        if (!owned(c, w)) return;
        picture_.start(c, current().picture[static_cast<std::size_t>(row_)], kPictureBlock, 0);
        page_print_rom(c, text->text, rom_word(c.rom, kDescriptions + w));
    }

    PageStep move(const PageContext& c, int by) {
        if (row_ + by < 0 || row_ + by >= kRows) return {};
        row_ += by;
        select(c);
        return {PageEvent::Changed, kSoundMove};
    }

    int class_ = -1;
    int row_ = 0;
    KeyRepeat repeat_{0xDF10};
    std::array<PageIcon, kRows> row_icons_{};
    PageIcon picture_;
};

}  // namespace

std::unique_ptr<Page> make_weapon_skill_page() {
    return std::make_unique<WeaponSkillPage>();
}

}  // namespace evermore
