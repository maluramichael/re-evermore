// Save menu for script command $8C ($8CE79B): "Save Game" with four slots ($8DCC49, loop $8DD012), B
// writes the slot ($8DAF89) and shows "Game Saved" ($8DD1E9, loop $8DD5B2), Y leaves the menu.
// ponytail: the overwrite prompt ($8DD628) has a simple custom layout here, not yet checked against
// the original.
#include <array>
#include <utility>

#include "scene/load_menu.h"
#include "scene/page.h"

namespace evermore {
namespace {

constexpr std::uint32_t kSaveTitle = 0xC52210, kOverTitle = 0xC5221A, kSavedTitle = 0xC5222F;
constexpr std::uint32_t kCancelIcon = 0xCD40C3;
constexpr std::array<PageSlot, kSaveSlots> kSlotWindows = {PageSlot::Second, PageSlot::Third, PageSlot::Fourth,
                                                           PageSlot::Fifth};
constexpr std::array<int, kSaveSlots> kSlotTiles = {0x0EA0, 0x1140, 0x13E0, 0x1680};  // $8DCC61

class SavePage final : public Page {
public:
    SavePage(Sram& sram, std::vector<std::uint8_t> location, std::function<void()> saved,
             std::function<void(SaveSlot&)> capture_position)
        : sram_(sram),
          location_(std::move(location)),
          saved_(std::move(saved)),
          capture_position_(std::move(capture_position)) {
        for (int k = 0; k < kSaveSlots; ++k)
            if (slot_summary(sram_, k).valid) cursor_ = sram_.last_slot();  // otherwise the first ($8DD028)
    }

    void build(const PageContext& c) override {
        screen_ = {};
        screen_.menu_colors = true;
        palettes_ = {{4, 0xA990}};
        screen_.windows.push_back(page_window(PageSlot::Title, 1, 2, state_ == State::Confirm ? 28 : 14, 3, 7, -1));
        const std::uint32_t title = state_ == State::Saved     ? kSavedTitle
                                    : state_ == State::Confirm ? kOverTitle
                                                               : kSaveTitle;
        page_print(c, screen_.windows.back().text, page_rom_text(c.rom, title));
        if (state_ == State::Confirm) return answers(c);
        for (int k = 0; k < kSaveSlots; ++k) {
            screen_.frames.push_back({1, 5 + 5 * k, 30, 5, k == cursor_});
            screen_.windows.push_back(
                page_window(kSlotWindows[static_cast<std::size_t>(k)], 6 + 5 * k, 2, 28, 3, 0, -1));
            screen_.windows.back().vram = kSlotTiles[static_cast<std::size_t>(k)];
            describe(c, screen_.windows.back().text, k);
        }
    }

    PageStep input(const PageContext& c, PadLatch& latch) override {
        const std::uint16_t keys = repeat_.update(static_cast<std::uint16_t>(latch.latched() & kPageKeys));
        const bool b = (keys & static_cast<std::uint16_t>(Pad::B)) != 0;
        const bool y = (keys & static_cast<std::uint16_t>(Pad::Y)) != 0;
        if (state_ == State::Saved) {
            if (!b && !y && (keys & static_cast<std::uint16_t>(Pad::Start)) == 0) return {};
            latch.take(kPageAllKeys);
            return {PageEvent::Leave, kPagePickSound};
        }
        const int lines = state_ == State::Confirm ? 2 : kSaveSlots;
        int& line = state_ == State::Confirm ? answer_ : cursor_;
        if (keys & (kPageBack | kPageOn)) {
            line = (line + ((keys & kPageBack) ? lines - 1 : 1)) % lines;
            build(c);
            return {PageEvent::Changed, kPageMoveSound};
        }
        if (!b && !y) return {};
        latch.take(kPageAllKeys);
        if (state_ == State::Choose) {
            if (y) return {PageEvent::Leave, 0};
            if (slot_summary(sram_, cursor_).valid) {
                state_ = State::Confirm;
                answer_ = 0;
                return {PageEvent::Rebuild, kPagePickSound};
            }
        } else if (y || answer_ != 0) {
            state_ = State::Choose;
            return {PageEvent::Rebuild, kPagePickSound};
        }
        write(c);
        return {PageEvent::Rebuild, kPagePickSound};
    }

    void draw(const PageContext&, std::vector<SpriteDraw>& out) override {
        if (state_ == State::Choose) {
            out.push_back(page_sprite(kSelectButtonSprite, kPageLeftIcon, kPageIconRow, kPageIconAttr));
            out.push_back(page_sprite(kCancelIcon, kPageRightIcon, kPageIconRow, kPageIconAttr));
        } else if (state_ == State::Saved) {
            out.push_back(page_sprite(kPageExitIcon, kPageRightIcon, kPageIconRow, kPageIconAttr));
        }
    }

private:
    enum class State : std::uint8_t { Choose, Confirm, Saved };

    void write(const PageContext& c) {
        SaveSlot slot = sram_.slot(cursor_);
        capture_slot(slot, c.wram, location_);
        capture_position_(slot);
        sram_.put_slot(cursor_, slot);
        sram_.set_last_slot(cursor_);
        state_ = State::Saved;
        if (saved_) saved_();
    }

    void answers(const PageContext& c) {
        constexpr std::array<std::string_view, 2> kAnswers = {"Yes", "No"};
        for (int i = 0; i < 2; ++i) {
            screen_.frames.push_back({1, 8 + 4 * i, 30, 4, i == answer_});
            screen_.windows.push_back(page_window(kSlotWindows[static_cast<std::size_t>(i)], 9 + 4 * i, 2, 28, 2));
            page_print(c, screen_.windows.back().text, kAnswers[static_cast<std::size_t>(i)]);
        }
    }

    // As in the load menu row ($8DC993): place, LV, HP, then name and experience below.
    void describe(const PageContext& c, TextWindow& w, int k) const {
        const SlotSummary s = slot_summary(sram_, k);
        if (!s.valid) {
            w.flags |= kTextColor3;
            page_print(c, w, page_rom_text(c.rom, kEmptyText));
            w.flags &= ~kTextColor3;
            return;
        }
        page_print(c, w, with_zero(s.location));
        w.x = 0x70;
        page_print(c, w, page_rom_text(c.rom, kLvText));
        page_print(c, w, with_zero(menu_number(s.level)));
        w.x = 0xA8;
        page_print(c, w, page_rom_text(c.rom, kHpText));
        page_print(c, w, with_zero(menu_number(s.hp)));
        page_newline(c, w);
        page_print(c, w, with_zero(s.boy));
        w.x = 0x70;
        page_print(c, w, page_rom_text(c.rom, kExpText));
        page_print(c, w, with_zero(menu_number(s.exp)));
    }

    Sram& sram_;
    std::vector<std::uint8_t> location_;
    std::function<void()> saved_;
    std::function<void(SaveSlot&)> capture_position_;
    KeyRepeat repeat_{kPageKeys};
    State state_ = State::Choose;
    int cursor_ = 0;
    int answer_ = 0;
};

}  // namespace

std::unique_ptr<Page> make_save_page(Sram& sram, std::vector<std::uint8_t> location, std::function<void()> saved,
                                     std::function<void(SaveSlot&)> capture_position) {
    return std::make_unique<SavePage>(sram, std::move(location), std::move(saved), std::move(capture_position));
}

}  // namespace evermore
