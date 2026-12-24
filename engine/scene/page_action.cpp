// Seite Action ($8D8274, Schleife $8D8584): zwei Leisten mit sieben Feldern, Junge "DEFENSIVE" bis "AGGRESSIVE"
// ($0B09), Hund "SEARCH" bis "FIGHT" ($0B0D), rechts je eine Spalte mit den Ziffern 0 bis 3 ($0B0B, $0B0F, Schritt 2).
// Gemessen ist das Bild der Seite im Orakel (ring-action, Prüfpunkt 82) und der Zeichenablauf aus dem Mitschnitt run4
// (docs/ring-menu.md); die Tasten sind nur aus der Beschreibung dort, ungemessen.
#include <array>

#include "core/bytes.h"
#include "menu/ring_lists.h"
#include "scene/field_ring.h"
#include "scene/page.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr std::uint16_t kTitle = 0x213A, kHelp = 0x2141;  // Bank $C5
// Ziffern in Bank $8D: "{92}0\n", "1\n", "2\n", "3", je mit 0.
constexpr std::array<std::uint32_t, 4> kDigitAt = {0x8D8578, 0x8D857C, 0x8D857F, 0x8D8582};
constexpr std::size_t kBoyValue = 0x0B09, kBoyColumn = 0x0B0B, kDogValue = 0x0B0D, kDogColumn = 0x0B0F;
// Feld mit dem Blinken ($0D13 / 2), in der Reihenfolge von B: Junge, Hund, Leiste Junge, Leiste Hund.
constexpr std::array<std::size_t, 4> kAddress = {kBoyValue, kDogValue, kBoyColumn, kDogColumn};
constexpr int kMaxValue = 6;
// Die Leisten reichen bis zur Stufe der geführten Waffe ($0ADE + $0ABA) bzw. des Hundes ($0B08), in Schritten von 2.
constexpr std::size_t kSkillLevel = 0x0ADE, kDogLevel = 0x0B08;
// Sprites (Anker, Zeiger in Bank $CB bis $CD, Attribut): Figuren und Leisten wandern mit ihrem Wert.
constexpr std::uint32_t kDog = 0xCC1867, kBracket = 0xCD335A, kBar = 0xCD3F0A, kExit = 0xCD40EC;
constexpr std::array<std::uint32_t, 4> kLabels = {0xCD417B, 0xCD41AE, 0xCD41E6, 0xCD420A};
constexpr int kCenterX = 107, kFieldWidth = 24, kBoyY = 89, kDogY = 139, kBracketX = 225, kBoyBracketY = 40,
              kDogBracketY = 125 - 13, kBracketStep = 13;
constexpr int kBlinkPhase = 10;  // erster Durchgang: Zähler 10, die Figur steht ab dem 6. Durchgang (Mitschnitt)

// Die Figuren der Seite kommen über die Anzeigeliste, ohne die Maske $CE von $809032.
SpriteDraw sprite(std::uint32_t meta, int x, int y, std::uint8_t attr) {
    SpriteDraw d = page_sprite(meta, x, y, attr);
    d.mask = 0;
    return d;
}

class ActionPage final : public Page {
public:
    void build(const PageContext& c) override {
        // Hat der Hund das Menü geöffnet ($8D85BE), beginnt die Seite auf seinem Wert.
        field_ = peek_u16(c.wram, kRequestFigure) == script::kDogEntity ? 1 : 0;
        screen_ = {};
        screen_.menu_colors = true;
        screen_.frames = {{1, 4, 26, 9}, {1, 13, 26, 9}, {1, 22, 30, 4}, {27, 4, 4, 9}, {27, 13, 4, 9}};
        screen_.windows = {page_heading(), page_window(PageSlot::Second, 23, 2, 28, 2, 2),
                           page_window(PageSlot::Third, 5, 28, 2, 7, 0),
                           page_window(PageSlot::Fourth, 14, 28, 2, 7, 0)};
        palettes_ = {{0, 0xAA70}, {1, 0xA8D0}, {4, 0xA990}};
        page_print_rom(c, screen_.windows[0].text, kTitle);
        page_print_rom(c, screen_.windows[1].text, kHelp);
        columns(c);
    }

    // $8D85F8 bis $8D870B: erst runter/rechts, dann rauf/links, dann B, dann Y oder START. Der Klang der Richtung
    // ertönt auch am Anschlag.
    PageStep input(const PageContext& c, PadLatch& latch) override {
        const std::uint16_t got = latch.take((Pad::Y | Pad::Start | Pad::B) | kPadDirections);
        const bool on = pressed(got, Pad::Right) || pressed(got, Pad::Down);
        if (!on && !pressed(got, Pad::Left) && !pressed(got, Pad::Up)) {
            if (pressed(got, Pad::B)) {
                field_ = (field_ + 1) % 4;
                return {PageEvent::None, 0x12};
            }
            if (pressed(got, Pad::Y) || pressed(got, Pad::Start)) return {PageEvent::Leave, 0x12};
            return {};
        }
        const std::size_t at = kAddress[static_cast<std::size_t>(field_)];
        int max = kMaxValue, step = 1;
        if (field_ >= 2) {
            const std::size_t level = field_ == 2 ? kSkillLevel + peek_u16(c.wram, menu::kEquippedWeapon)
                                                  : static_cast<std::size_t>(kDogLevel);
            max = 2 * (peek_u16(c.wram, level) & 0xFF);
            step = 2;
        }
        const int now = peek_u16(c.wram, at);
        const int next = now + (on ? step : -step);
        if (next < 0 || (on && next > max)) return {PageEvent::None, 0x03};
        write_u16(c.wram, at, static_cast<std::uint16_t>(next));
        columns(c);
        return {PageEvent::Changed, 0x03};
    }

    void draw(const PageContext& c, std::vector<SpriteDraw>& out) override {
        const int boy = peek_u16(c.wram, kBoyValue), dog = peek_u16(c.wram, kDogValue);
        const int boy_col = peek_u16(c.wram, kBoyColumn) / 2, dog_col = peek_u16(c.wram, kDogColumn) / 2;
        const bool lit = ((pass_ + kBlinkPhase) & 8) == 0;
        // $8D8734 bis $8D8816: nur das gewählte der vier blinkt.
        const auto shown = [&](int field) { return field_ != field || lit; };
        if (shown(0)) out.push_back(sprite(kBoyMetasprite, kCenterX + kFieldWidth * (boy - 3), kBoyY, 0x3C));
        if (shown(1)) out.push_back(sprite(kDog, kCenterX + kFieldWidth * (dog - 3), kDogY, 0x3E));
        if (shown(2)) out.push_back(sprite(kBracket, kBracketX, kBoyBracketY + kBracketStep * boy_col, 0x32));
        if (shown(3)) out.push_back(sprite(kBracket, kBracketX, kDogBracketY + kBracketStep * dog_col, 0x32));
        out.push_back(sprite(kBar, 108, 60, 0x30));
        out.push_back(page_sprite(kBar, 108, 115, 0x30));  // dieses eine über $809032
        out.push_back(sprite(kSelectButtonSprite, 160, 14, 0x38));
        out.push_back(sprite(kExit, 210, 14, 0x38));
        const std::array<std::pair<int, int>, 4> at = {{{24, 48}, {143, 48}, {24, 151}, {167, 151}}};
        for (std::size_t i = 0; i < kLabels.size(); ++i)
            out.push_back(sprite(kLabels[i], at[i].first, at[i].second, 0x38));
        ++pass_;
    }

private:
    // $8D84A5 ff.: je Spalte vier Ziffern, die gewählte nicht in der dritten Farbe (Zeichen 0 steht mit Steuerzeichen).
    void columns(const PageContext& c) {
        for (const auto& kv :
             {std::make_pair(PageSlot::Third, kBoyColumn), std::make_pair(PageSlot::Fourth, kDogColumn)}) {
            const auto& slot = kv.first;
            const auto& column = kv.second;
            PageWindow* w = screen_.window(slot);
            if (!w) continue;
            w->text = page_window(slot, w->row, w->col, 2, 7, 0).text;
            const int selected = peek_u16(c.wram, column) / 2;
            for (int i = 0; i < 4; ++i) {
                w->text.x = i == 0 ? 0 : 8;
                w->text.y = 13 * i;
                w->text.flags = i == 0 ? 0u : (i == selected ? kTextCenter : kTextCenter | kTextColor3);
                page_print(c, w->text, page_rom_text(c.rom, kDigitAt[static_cast<std::size_t>(i)]));
            }
        }
    }

    int field_ = 0;  // Index in kAddress
    int pass_ = 0;   // Durchgänge der Schleife, für das Blinken der Figur
};

}  // namespace

std::unique_ptr<Page> make_action_page() {
    return std::make_unique<ActionPage>();
}

}  // namespace evermore
