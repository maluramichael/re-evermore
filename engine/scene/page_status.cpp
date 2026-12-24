// Seite Player Status ($8D9F56, Schleife $8DA50F) und die Seite des Hundes ($8DA7B9): R wechselt zur anderen Figur.
#include <algorithm>
#include <array>
#include <string>

#include "core/bytes.h"
#include "scene/page.h"
#include "script/memory.h"
#include "text/number.h"

namespace evermore {
namespace {

// Texte in Bank $C5; die Trennlinie und die Striche bei Stufe 99 liegen in Bank $8D.
constexpr std::uint16_t kStats = 0x2007, kStatsAfterS = 0x2010;  // "'s Stats" bzw. "' Stats"
constexpr std::uint16_t kHp = 0x21E6, kLevel = 0x2018, kExp = 0x201F, kNeeded = 0x2024;
constexpr std::array<std::uint16_t, 5> kValueNames = {0x202C, 0x203B, 0x204C, 0x2043, 0x2034};  // Attack bis Hit %
constexpr std::uint32_t kDivider = 0x8DA4FF, kMaxLevelText = 0x8DA2FE;
// Spielzustand ($7E)
constexpr std::array<std::size_t, 4> kMoney = {0x0AC6, 0x0AC9, 0x0ACC, 0x0ACF};  // je 24 Bit
// Was die Seite je Figur liest: Name, Figurenblock, Werte (Angriff bis Treffer), Erfahrung insgesamt ($0A49 bzw. $0A93)
// und Stufe ($0A50 bzw. $0A9A).
struct Who {
    std::size_t name, figure;
    std::array<std::size_t, 5> values;
    std::size_t experience, level;
};
constexpr Who kBoyWho = {
    script::kBoyName, script::kBoyEntity, {0x0A3F, 0x0A41, 0x0A43, 0x0A45, 0x0A47}, 0x0A49, 0x0A50};
constexpr Who kDogWho = {
    script::kDogName, script::kDogEntity, {0x0A89, 0x0A8B, 0x0A8D, 0x0A8F, 0x0A91}, 0x0A93, 0x0A9A};
// Waffenübung des Hundes (Stufe im oberen, Punkte im unteren Byte) und der Text "Attack Skill:" der Seite.
constexpr std::uint16_t kAttackSkill = 0x2057;
constexpr std::size_t kHpField = 0x2A, kNextLevelExp = 0x94, kStatsField = 0x60;
constexpr std::size_t kStatsMaxHp = 0x0F, kStatsExperience = 0x23, kStatsLevel = 0x2A;
constexpr std::size_t kWeapon = 0x0ABA;
constexpr std::array<std::size_t, 3> kGear = {0x0AC0, 0x0AC2, 0x0AC4};
constexpr std::uint16_t kMaxLevel = 99;
// Sätze in Bank $C4: Name (Bank $C5) und Ringeintrag eines Ausrüstungsstücks bzw. einer Waffe.
constexpr std::uint32_t kWeaponName = 0xC40002, kGearName = 0xC40004, kGearEntry = 0xC40008;
// Balken: Skript $5D1E (Opcode $60): ganzes Glied, dann 15 Anfänge zu je drei Byte.
constexpr std::uint16_t kBarScript = 0x5D1E, kIconScript = 0x5D22;
constexpr std::array<int, 5> kBarMax = {255, 199, 99, 100, 100};
constexpr int kBarX = 120, kBarY = 141, kBarStep = 11, kBarPixels = 96, kBarSegment = 16;
constexpr std::uint8_t kBarAttr = 0x3A, kCoinAttr = 0x38, kButtonAttr = 0x36;
constexpr int kCoinX = 22, kCoinY = 92, kCoinStep = 11;
constexpr int kIconX = 132, kIconY = 48, kIconStep = 16;
constexpr std::uint32_t kOtherPlayerSprite = 0xCD410B;
constexpr std::uint16_t kWeaponBlock = 0x06A3, kBlockSize = 16;

std::uint16_t word(Bytes data, std::size_t at) {
    return peek_u16(data, at);
}

std::uint32_t long24(Bytes data, std::size_t at) {
    return peek_u24(data, at);
}

// Adresse hinter dem Opcode eines Animationsskripts.
std::uint32_t script_data(const PageContext& c, std::uint16_t animation) {
    return action_script(SpriteRom(c.rom), animation) + 1;
}

class StatusPage final : public Page {
public:
    explicit StatusPage(bool dog) : dog_(dog) {}

    void build(const PageContext& c) override {
        screen_ = {};
        screen_.frames = {{1, 4, 30, 22}};
        screen_.windows = {
            page_window(PageSlot::Heading, 1, 2, 20, 3, 7), page_window(PageSlot::Title, 5, 2, 12, 13, 0, -2),
            page_window(PageSlot::Third, 5, 18, 12, 9, 3, 4), page_window(PageSlot::Fifth, 18, 2, 12, 7, 0, -2)};
        palettes_ = {{5, 0xAAB0}, {4, 0xAAD0}, {1, 0xAA90}, {2, 0xC3B0}, {3, 0xA990}};  // $8DA50F
        const Who& who = dog_ ? kDogWho : kBoyWho;
        heading(c, who, screen_.windows[0].text);
        figures(c, who, screen_.windows[1].text);
        if (dog_)
            skill(c, screen_.windows[2].text);
        else
            equipment(c, screen_.windows[2].text);
        values(c, who, screen_.windows[3].text);
        load_icons(c);
    }

    PageStep input(const PageContext&, PadLatch& latch) override {
        const std::uint16_t got = latch.take(static_cast<std::uint16_t>(Pad::Y | Pad::Start) | Pad::R);
        if (pressed(got, Pad::Y) || pressed(got, Pad::Start)) return {PageEvent::Leave, 0};
        if (pressed(got, Pad::R)) {
            dog_ = !dog_;
            return {PageEvent::Rebuild, 0};
        }
        return {};
    }

    void draw(const PageContext& c, std::vector<SpriteDraw>& out) override {
        bars(c, dog_ ? kDogWho : kBoyWho, out);
        for (std::size_t i = 0; i < icons_.size(); ++i)
            icons_[i].draw(c, kIconX, kIconY + kIconStep * static_cast<int>(i), out);
        const std::uint32_t coins = script_data(c, kIconScript);
        for (std::size_t i = 0; i < kMoney.size(); ++i)
            out.push_back(page_sprite(peek_u24(c.rom, hirom_to_file(coins + 3u * static_cast<std::uint32_t>(i))),
                                      kCoinX, kCoinY + kCoinStep * static_cast<int>(i), kCoinAttr));
        out.push_back(page_sprite(kOtherPlayerSprite, 160, 14, kButtonAttr));
    }

private:
    static void heading(const PageContext& c, const Who& who, TextWindow& w) {
        const std::vector<std::uint8_t> name = page_ram_text(c.wram, who.name);
        const std::uint8_t last = name.size() > 1 ? name[name.size() - 2] : 0;
        const auto label = page_rom_text(c.rom, 0xC50000U + (last == 's' || last == 'S' ? kStatsAfterS : kStats));
        const bool leads = label.size() > 1 && label[label.size() - 2] == ' ';  // französisch "Stats de " + Name
        if (leads) page_print(c, w, label);
        page_print(c, w, name);
        if (!leads) page_print(c, w, label);
    }

    // Linke Spalte: Beschriftungen, die vier Geldsorten, dann HP, Stufe, Erfahrung und der Rest zur nächsten Stufe.
    static void figures(const PageContext& c, const Who& who, TextWindow& w) {
        w.flags |= kTextNoWrap;
        page_print_rom(c, w, kHp);
        for (const std::uint16_t label : {kLevel, kExp, kNeeded}) {
            page_newline(c, w);
            page_print_rom(c, w, label);
        }
        w.y = 52;
        w.x = w.margin = 0;
        w.flags |= kTextRight;
        for (std::size_t i = 0; i < kMoney.size(); ++i) {
            if (i != 0) page_newline(c, w);
            page_print(c, w, game_number(long24(c.wram, kMoney[i])));
        }
        w.y = w.top;
        w.x = w.margin = 0;
        const std::size_t stats = word(c.wram, who.figure + kStatsField);
        page_print(
            c, w,
            game_number(word(c.wram, who.figure + kHpField)) + "/" + game_number(word(c.wram, stats + kStatsMaxHp)));
        page_newline(c, w);
        page_print(c, w, game_number(word(c.wram, stats + kStatsLevel)));
        page_newline(c, w);
        page_print(c, w, game_number(peek_u32(c.wram, stats + kStatsExperience)));
        page_newline(c, w);
        if (word(c.wram, who.level) >= kMaxLevel)
            page_print(c, w, page_rom_text(c.rom, kMaxLevelText));
        else
            page_print(c, w,
                       game_number(peek_u32(c.wram, who.figure + kNextLevelExp) - peek_u32(c.wram, who.experience)));
        page_newline(c, w);
        dividers(c, w);
    }

    // $8DA331: zwei Trennlinien aus Strichen ohne Zwischenraum, ein letzter Strich einen Pixel zurück.
    static void dividers(const PageContext& c, TextWindow& w) {
        w.spacing = 0;
        w.flags &= ~kTextRight;
        for (const int y : {42, 94}) {
            w.x = 0;
            w.y = y;
            page_print(c, w, page_rom_text(c.rom, kDivider));
            --w.x;
            text_blit(w, c.font, '-' - 0x20, w.x, w.y);
        }
    }

    // $8DA7B9: rechts statt der Ausrüstung die Waffenübung des Hundes, Stufe und Prozent der nächsten wie im Weapon
    // Skill.
    static void skill(const PageContext& c, TextWindow& w) {
        w.flags |= kTextNoWrap;
        page_newline(c, w);
        page_print_rom(c, w, kAttackSkill);
        w.x = 0;
        w.flags |= kTextRight;
        const std::uint16_t practice = word(c.wram, script::kDogPractice);
        page_print(c, w, std::to_string(practice >> 8) + ":" + game_number((practice & 0xFFu) * 100u >> 8));
    }

    static void equipment(const PageContext& c, TextWindow& w) {
        w.flags |= kTextNoWrap;
        const std::uint16_t weapon = word(c.wram, kWeapon);
        if (weapon != 0) page_print_rom(c, w, rom_snes_u16(c.rom, kWeaponName + c.tables.weapon_record(weapon)));
        for (const std::size_t at : kGear) {
            page_newline(c, w);
            const std::uint16_t record = word(c.wram, at);
            if (record != 0) page_print_rom(c, w, rom_snes_u16(c.rom, kGearName + record));
        }
    }

    static void values(const PageContext& c, const Who& who, TextWindow& w) {
        w.flags |= kTextNoWrap;
        for (const std::uint16_t label : kValueNames) {
            page_print_rom(c, w, label);
            page_newline(c, w);
        }
        w.y = w.top;
        w.x = 0;
        w.flags |= kTextRight;
        for (const std::size_t at : who.values) {
            page_print(c, w, game_number(word(c.wram, at)));
            page_newline(c, w);
        }
    }

    // $8DA5EB: Symbole der angelegten Waffe (OBJ-Zeile 1) und der Ausrüstung (Zeile 2); der Hund hat keine.
    void load_icons(const PageContext& c) {
        for (PageIcon& icon : icons_) icon.stop();
        if (dog_) return;
        const std::uint16_t weapon = word(c.wram, kWeapon);
        if (weapon != 0) icons_[0].start(c, c.tables.entry(c.tables.weapon_entry(weapon)).animation, kWeaponBlock, 2);
        for (std::size_t i = 0; i < kGear.size(); ++i) {
            const std::uint16_t record = word(c.wram, kGear[i]);
            if (record != 0)
                icons_[i + 1].start(c, c.tables.entry(rom_snes_u16(c.rom, kGearEntry + record)).animation,
                                    static_cast<std::uint16_t>(kWeaponBlock + kBlockSize * (i + 1)), 4);
        }
    }

    // Anim-Befehl $60 ($908D7E): Länge = Wert * 96 / Höchstwert, in ganzen Gliedern zu 16 Pixeln und einem Rest.
    static void bars(const PageContext& c, const Who& who, std::vector<SpriteDraw>& out) {
        const std::uint32_t data = script_data(c, kBarScript);
        for (std::size_t i = 0; i < who.values.size(); ++i) {
            const int value = std::min<int>(word(c.wram, who.values[i]), kBarMax[i]);
            const int pixels = value * kBarPixels / kBarMax[i];
            const int y = kBarY + kBarStep * static_cast<int>(i);
            int x = kBarX;
            for (int full = 0; full < pixels / kBarSegment; ++full, x += kBarSegment)
                out.push_back(page_sprite(peek_u24(c.rom, hirom_to_file(data)), x, y, kBarAttr));
            const int rest = pixels % kBarSegment;
            if (rest != 0)
                out.push_back(page_sprite(peek_u24(c.rom, hirom_to_file(data + 3u * static_cast<unsigned>(rest))), x, y,
                                          kBarAttr));
        }
    }

    std::array<PageIcon, 4> icons_{};  // Waffe und drei Ausrüstungsstücke ($06A3 ff.)
    bool dog_ = false;                 // die Seite des Hundes
};

}  // namespace

std::unique_ptr<Page> make_status_page(bool dog) {
    return std::make_unique<StatusPage>(dog);
}

}  // namespace evermore
