// "Alchemy Setup" des Skriptbefehls $63 ($8CE376, Aufbau $8DB58D, Schleife $8DB738): die gelernten Formeln mit ihren
// Zutaten; B legt die gewählte in einen der neun Ringplätze oder nimmt sie heraus, Y oder Start schließt.
#include <algorithm>
#include <array>
#include "re/cpp17.h"

#include "menu/ring_lists.h"
#include "scene/load_menu.h"
#include "scene/page.h"

namespace evermore {
namespace {

constexpr std::uint32_t kSetupTitle = 0xC520ED;
constexpr std::uint32_t kFormulaName = 0xC5036F, kDescription = 0xC503B7;        // Wort je Formel: Text in Bank $C5
constexpr std::uint32_t kAnimation = 0xC503FF, kPaletteRow = 0xC5048B;           // Wort je Formel: Ringsymbol
constexpr std::uint32_t kKnownAddress = 0xC502A1, kKnownMask = 0xC502E7;         // Wort je Formel: Merker "gelernt"
constexpr std::uint32_t kIngredientSprite = 0xC5032D, kSymbolPlaces = 0x8DBBD9;  // 3 Byte je Zutat; x, y je Symbol
constexpr std::uint32_t kUpSprite = 0xCD3CCA, kDownSprite = 0xCD3CD1;
constexpr std::uint16_t kFormulaEnd = 0x46, kSymbolBlocks = 0x06A3, kBlockSize = 0x10, kEmptySlot = 0x80;
constexpr std::size_t kLastFormula = 0x2445;
constexpr std::uint8_t kListAttr = 0x30, kCostAttr = 0x36;
constexpr int kRows = 10, kRowHeight = 13, kFirstText = 4, kFirstSprite = 44;
constexpr int kFirstAmount = 104, kFirstCostX = 0x88, kCostStep = 0x20;

std::uint16_t rom_word(const PageContext& c, std::uint32_t snes) {
    return peek_u16(c.rom, hirom_to_file(snes));
}

class AlchemyPage final : public Page {
public:
    void build(const PageContext& c) override {
        items_.clear();
        cursor_ = 0;
        const std::uint16_t last = peek_u16(c.wram, kLastFormula);
        for (std::uint16_t p = 0; p < kFormulaEnd; p += 2) {
            if ((peek_u16(c.wram, rom_word(c, kKnownAddress + p)) & rom_word(c, kKnownMask + p)) == 0) continue;
            if (p == last) cursor_ = count();
            items_.push_back(p);
        }
        // $8DB787: die erste sichtbare Zeile
        top_ = count() - cursor_ >= kRows ? cursor_ : cursor_ < kRows ? 0 : count() - kRows;
        palettes_ = {{0, 0xC310}, {1, 0xC330}, {3, 0xAA50}, {4, 0xA990}};
        start_symbols(c);
        layout(c);
    }

    PageStep input(const PageContext& c, PadLatch& latch) override {
        if (items_.empty()) return {PageEvent::Leave, 0};  // $8DBA8B
        const std::uint16_t keys = repeat_.update(static_cast<std::uint16_t>(latch.latched() & kPageKeys));
        if (keys & kPageBack) return move(c, -1);
        if (keys & kPageOn) return move(c, 1);
        if (keys & static_cast<std::uint16_t>(Pad::B)) {
            latch.take(kPageAllKeys);
            toggle(c.wram.subspan(menu::kFormulaSlots, menu::kFormulaSlotCount), static_cast<std::uint8_t>(selected()));
            start_symbols(c);
            layout(c);
            return {PageEvent::Changed, kPagePickSound};
        }
        if ((keys & (static_cast<std::uint16_t>(Pad::Y) | static_cast<std::uint16_t>(Pad::Start))) == 0) return {};
        latch.take(kPageAllKeys);
        return {PageEvent::Leave, kPagePickSound};
    }

    // Reihenfolge wie die Schleife: Zeiger und Pfeile ($8DBA92), Ringsymbole, Zutaten, Knopfhilfe.
    void draw(const PageContext& c, std::vector<SpriteDraw>& out) override {
        if (!items_.empty()) out.push_back(page_sprite(kPointerSprite, 0x0E, row_y(cursor_ - top_), kListAttr));
        if (top_ > 0) out.push_back(page_sprite(kUpSprite, 0x5F, 0x26, kListAttr));
        if (top_ < count() - kRows) out.push_back(page_sprite(kDownSprite, 0x5F, 0xAE, kListAttr));
        for (std::size_t k = 0; k < symbols_.size(); ++k) {
            const std::size_t at = hirom_to_file(kSymbolPlaces) + 2 * k;
            symbols_[k].draw(c, c.rom[at], c.rom[at + 1], out);
        }
        for (int r = 0; r < kRows && top_ + r < count(); ++r) draw_cost(c, r, out);
        out.push_back(page_sprite(kSelectButtonSprite, kPageLeftIcon, kPageIconRow, kPageIconAttr));
        out.push_back(page_sprite(kPageExitIcon, kPageRightIcon, kPageIconRow, kPageIconAttr));
    }

private:
    static int row_y(int row) { return kFirstSprite + kRowHeight * row; }
    int count() const { return static_cast<int>(items_.size()); }
    std::uint16_t selected() const { return items_[static_cast<std::size_t>(cursor_)]; }

    PageStep move(const PageContext& c, int by) {
        if (cursor_ + by < 0 || cursor_ + by >= count()) return {};
        cursor_ += by;
        top_ = re::clamp(top_, std::max(0, cursor_ - kRows + 1), cursor_);
        layout(c);
        return {PageEvent::Changed, kPageMoveSound};
    }

    // $91CB8A: herausnehmen und die Plätze darunter nachrücken; $91CB6F: in den letzten freien Platz, voll: nichts.
    static void toggle(evermore::span<std::uint8_t> slots, std::uint8_t formula) {
        auto* const held = std::find(slots.begin(), slots.end(), formula);
        if (held != slots.end()) {
            std::copy_backward(slots.begin(), held, held + 1);
            slots.front() = 0xFF;
            return;
        }
        const auto free = std::find_if(slots.rbegin(), slots.rend(), [](std::uint8_t s) { return s & kEmptySlot; });
        if (free != slots.rend()) *free = formula;
    }

    // $8DBB55: die Symbole der belegten Plätze, vom letzten zum ersten, Animationen von vorn.
    void start_symbols(const PageContext& c) {
        symbols_.clear();
        for (std::size_t y = menu::kFormulaSlotCount; y-- > 0;) {
            const std::uint8_t formula = c.wram[menu::kFormulaSlots + y];
            if (formula & kEmptySlot) continue;
            const auto block = static_cast<std::uint16_t>(kSymbolBlocks + kBlockSize * symbols_.size());
            symbols_.emplace_back();
            symbols_.back().start(c, rom_word(c, kAnimation + formula), block,
                                  static_cast<std::uint8_t>(rom_word(c, kPaletteRow + formula)));
        }
    }

    void layout(const PageContext& c) {
        screen_ = {};
        screen_.menu_colors = true;
        screen_.frames = {{1, 4, 24, 19}, {1, 23, 30, 4}, {25, 4, 6, 19}};
        screen_.windows.push_back(page_window(PageSlot::Title, 1, 3, 14, 3, 7));
        page_print(c, screen_.windows.back().text, page_rom_text(c.rom, kSetupTitle));
        screen_.windows.push_back(page_window(PageSlot::Second, 5, 3, 20, 17));
        screen_.windows.back().vram = 0x0EA0;
        for (int r = 0; r < kRows && top_ + r < count(); ++r) describe_row(c, screen_.windows.back().text, r);
        screen_.windows.push_back(page_window(PageSlot::Third, 24, 2, 28, 2, 2));
        screen_.windows.back().vram = 0x19E0;
        if (!items_.empty()) page_print_rom(c, screen_.windows.back().text, rom_word(c, kDescription + selected()));
    }

    // $8DBC7B: Name, dahinter an den Tabulatoren die beiden Mengen; grau, solange sie in keinem Platz liegt.
    void describe_row(const PageContext& c, TextWindow& w, int r) const {
        const std::uint16_t formula = items_[static_cast<std::size_t>(top_) + static_cast<std::size_t>(r)];
        const auto slots = c.wram.subspan(menu::kFormulaSlots, menu::kFormulaSlotCount);
        if (std::find(slots.begin(), slots.end(), formula) == slots.end()) w.flags |= kTextColor3;
        w.x = 0;
        w.y = kFirstText + kRowHeight * r;
        page_print_rom(c, w, rom_word(c, kFormulaName + formula));
        int x = kFirstAmount;  // die Schleife setzt dafür eigene Tabstopps (E:2000 = 104, 136)
        for (const std::uint8_t amount : c.tables.formula_cost(formula).amount) {
            w.x = x;
            page_print(c, w, with_zero(menu_number(amount)));
            x += kCostStep;
        }
        w.flags &= ~kTextColor3;
    }

    void draw_cost(const PageContext& c, int r, std::vector<SpriteDraw>& out) const {
        const auto cost = c.tables.formula_cost(items_[static_cast<std::size_t>(top_) + static_cast<std::size_t>(r)]);
        int x = kFirstCostX;
        for (const std::uint8_t ingredient : cost.ingredient) {
            const std::uint32_t sprite = peek_u24(c.rom, hirom_to_file(kIngredientSprite + 3u * ingredient));
            out.push_back(page_sprite(sprite, x, row_y(r), kCostAttr));
            x += kCostStep;
        }
    }

    std::vector<std::uint16_t> items_;  // gelernte Formeln als Byteversatz in ihre Tabellen
    std::vector<PageIcon> symbols_;
    KeyRepeat repeat_{kPageKeys};
    int cursor_ = 0;
    int top_ = 0;
};

}  // namespace

std::unique_ptr<Page> make_alchemy_page() {
    return std::make_unique<AlchemyPage>();
}

}  // namespace evermore
