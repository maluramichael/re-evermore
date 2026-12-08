// Speichermenü des Skriptbefehls $8C ($8CE79B): "Save Game" mit den vier Plätzen ($8DCC49, Schleife $8DD012), B
// schreibt den Platz ($8DAF89) und zeigt "Game Saved" ($8DD1E9, Schleife $8DD5B2), Y verlässt das Menü.
// ponytail: die Rückfrage vor dem Überschreiben ($8DD628) hat hier eine einfache eigene Anordnung, die noch gegen
// das Original zu messen ist.
#include <array>
#include <utility>

#include "scene/load_menu.h"
#include "scene/page.h"

namespace evermore {
namespace {

constexpr std::uint16_t kSaveTitle = 0x2210, kOverTitle = 0x221A, kSavedTitle = 0x222F;  // Bank $C5
constexpr std::uint32_t kSelectIcon = 0xCD4152, kCancelIcon = 0xCD40C3, kExitIcon = 0xCD40EC;
constexpr std::uint32_t kEmptyText = 0xC521F1, kLvText = 0xC521E1, kHpText = 0xC521E6, kExpText = 0xC521EB;
constexpr std::uint8_t kIconAttr = 0x38;
constexpr int kIconRow = 0x0E, kLeftIcon = 0xA0, kRightIcon = 0xD2;
constexpr std::array<PageSlot, kSaveSlots> kSlotWindows = {PageSlot::Second, PageSlot::Third, PageSlot::Fourth,
                                                           PageSlot::Fifth};
constexpr std::array<int, kSaveSlots> kSlotTiles = {0x0EA0, 0x1140, 0x13E0, 0x1680};  // $8DCC61

class SavePage final : public Page {
public:
    SavePage(Sram& sram, std::vector<std::uint8_t> location, std::function<void()> saved)
        : sram_(sram), location_(std::move(location)), saved_(std::move(saved)) {
        for (int k = 0; k < kSaveSlots; ++k)
            if (slot_summary(sram_, k).valid) cursor_ = sram_.last_slot();  // sonst der erste ($8DD028)
    }

    void build(const PageContext& c) override {
        screen_ = {};
        screen_.menu_colors = true;
        palettes_ = {{4, 0xA990}};
        screen_.windows.push_back(page_window(PageSlot::Title, 1, 2, state_ == State::Confirm ? 28 : 14, 3, 7, -1));
        page_print_rom(c, screen_.windows.back().text,
                       state_ == State::Saved     ? kSavedTitle
                       : state_ == State::Confirm ? kOverTitle
                                                  : kSaveTitle);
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
        constexpr std::uint16_t kBack = 0x0A00, kOn = 0x0500, kMenuKeys = 0xDF00, kAll = 0xFFF0;
        constexpr std::uint8_t kMoveSound = 0x03, kPickSound = 0x12;
        const std::uint16_t keys = repeat_.update(static_cast<std::uint16_t>(latch.latched() & kMenuKeys));
        const bool b = (keys & static_cast<std::uint16_t>(Pad::B)) != 0;
        const bool y = (keys & static_cast<std::uint16_t>(Pad::Y)) != 0;
        if (state_ == State::Saved) {
            if (!b && !y && (keys & static_cast<std::uint16_t>(Pad::Start)) == 0) return {};
            latch.take(kAll);
            return {PageEvent::Leave, kPickSound};
        }
        const int lines = state_ == State::Confirm ? 2 : kSaveSlots;
        int& line = state_ == State::Confirm ? answer_ : cursor_;
        if (keys & (kBack | kOn)) {
            line = (line + ((keys & kBack) ? lines - 1 : 1)) % lines;
            build(c);
            return {PageEvent::Changed, kMoveSound};
        }
        if (!b && !y) return {};
        latch.take(kAll);
        if (state_ == State::Choose) {
            if (y) return {PageEvent::Leave, 0};
            if (slot_summary(sram_, cursor_).valid) {
                state_ = State::Confirm;
                answer_ = 0;
                return {PageEvent::Rebuild, kPickSound};
            }
        } else if (y || answer_ != 0) {
            state_ = State::Choose;
            return {PageEvent::Rebuild, kPickSound};
        }
        write(c);
        return {PageEvent::Rebuild, kPickSound};
    }

    void draw(const PageContext&, std::vector<SpriteDraw>& out) override {
        if (state_ == State::Choose) {
            out.push_back(page_sprite(kSelectIcon, kLeftIcon, kIconRow, kIconAttr));
            out.push_back(page_sprite(kCancelIcon, kRightIcon, kIconRow, kIconAttr));
        } else if (state_ == State::Saved) {
            out.push_back(page_sprite(kExitIcon, kRightIcon, kIconRow, kIconAttr));
        }
    }

private:
    enum class State : std::uint8_t { Choose, Confirm, Saved };

    void write(const PageContext& c) {
        SaveSlot slot = sram_.slot(cursor_);
        capture_slot(slot, c.wram, location_);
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

    // Wie die Zeile des Lademenüs ($8DC993): Ort, LV, HP, darunter Name und Erfahrung.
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
    KeyRepeat repeat_{0xDF00};
    State state_ = State::Choose;
    int cursor_ = 0;
    int answer_ = 0;
};

}  // namespace

std::unique_ptr<Page> make_save_page(Sram& sram, std::vector<std::uint8_t> location, std::function<void()> saved) {
    return std::make_unique<SavePage>(sram, std::move(location), std::move(saved));
}

}  // namespace evermore
