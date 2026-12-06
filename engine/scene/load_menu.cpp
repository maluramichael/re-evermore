#include "scene/load_menu.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace evermore {
namespace {

std::vector<std::uint8_t> rom_text(Bytes rom, std::size_t snes) {
    std::vector<std::uint8_t> out;
    for (std::size_t o = snes & 0x3FFFFF;; ++o) {
        if (o >= rom.size()) throw std::out_of_range("read past the end of the ROM");
        out.push_back(rom[o]);
        if (!rom[o]) return out;
    }
}

std::vector<std::uint8_t> terminated(std::vector<std::uint8_t> s) {
    s.push_back(0);
    return s;
}

// Fenster aus $8DC6B1: "New Game" ($034D, Vorgaben aus $8CAED7: VRAM-Wort $0C00) und die Plätze ($0379, $03A5,
// $03DD, $0409). Rahmen ($8DCC35 / $8DCC3F, Index 4 = "New Game"): Zeile und Höhe, Spalte 1, Breite 30.
constexpr int kSlotRow[4] = {7, 12, 17, 22};
constexpr int kSlotVram[4] = {0x0EA0, 0x1140, 0x13E0, 0x1680};
constexpr int kBorderRow[5] = {6, 11, 16, 21, 1};
constexpr int kBorderRows[5] = {5, 5, 5, 5, 4};
constexpr std::uint8_t kMosaic[] = {0x1F, 0x2F, 0x3F, 0x4F, 0x5F, 0x4F, 0x3F, 0x2F, 0x1F, 0x00};

}  // namespace

LoadMenuData extract_load_menu(Bytes rom) {
    LoadMenuData d;
    const std::size_t pal = 0x042524;
    if (pal + 8 > rom.size()) throw std::out_of_range("read past the end of the ROM");
    d.pal_text.assign(rom.begin() + pal, rom.begin() + pal + 8);
    d.new_game = rom_text(rom, 0xC521F7);
    d.empty = rom_text(rom, 0xC521F1);
    d.lv = rom_text(rom, 0xC521E1);
    d.hp = rom_text(rom, 0xC521E6);
    d.exp = rom_text(rom, 0xC521EB);
    return d;
}

std::vector<std::uint8_t> menu_number(std::uint32_t n) {
    const std::string digits = std::to_string(n);
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(static_cast<std::uint8_t>(digits[i]));
    }
    return out;
}

LoadMenuScene::LoadMenuScene(const NameEntryData& base, const LoadMenuData& data, Bytes rom, const Sram& sram,
                             const PpuState& start, int first_frame)
    : base_(base), d_(data), rom_(rom), sram_(sram), ppu_(start), mirror_(0x10000, 0), frame_(first_frame),
      first_(first_frame) {
    const PpuRegs& r = ppu_.regs;
    inidisp_ = r.inidisp;
    hofs_ = r.hofs;
    vofs_ = r.vofs;
    w12sel_ = r.w12sel;
    w34sel_ = r.w34sel;
    wobjsel_ = r.wobjsel;
    // $808B73 beim Einschalten: $0B3B = $306001 & 7.
    const int c = sram_.bytes[1] & 7;
    cursor_ = c / 2;
}

void LoadMenuScene::nmi_copy() {
    // Reihenfolge wie im NMI-Handler $808256-$80838B (scene/name_entry.cpp).
    PpuRegs& r = ppu_.regs;
    writer_.write(r, 0x2100, inidisp_);
    writer_.write_pair(r, 0x2113, hofs_[3]);
    writer_.write_pair(r, 0x2114, vofs_[3]);
    writer_.write_pair(r, 0x2111, hofs_[2]);
    writer_.write_pair(r, 0x2112, vofs_[2]);
    writer_.write_pair(r, 0x210F, hofs_[1]);
    writer_.write_pair(r, 0x2110, vofs_[1]);
    writer_.write_pair(r, 0x210D, hofs_[0]);
    writer_.write_pair(r, 0x210E, vofs_[0]);
    writer_.write(r, 0x2123, w12sel_);
    writer_.write(r, 0x2124, w34sel_);
    writer_.write(r, 0x2125, wobjsel_);
}

void LoadMenuScene::upload_mirror() {
    // $8CB397: 0x700 Byte des Spiegels (Tilemap-Zeilen 0-27) ins VRAM.
    std::copy(mirror_.begin() + 0x1000, mirror_.begin() + 0x1700, ppu_.vram.begin() + 0x1000);
}

void LoadMenuScene::border(int cursor, bool selected) {
    const int i = cursor < 0 ? 4 : cursor;
    text_border(mirror_, 1, kBorderRow[i], 30, kBorderRows[i], kTextMapWord, selected);
}

void LoadMenuScene::draw_slot(TextWindow& w, const SaveSlot& s) {
    // $8DC993: Ort, bei x = $70 "LV: " und LV (Platz +$09D), bei x = $A8 "HP: " und HP (+$06E), neue Zeile,
    // Name des Jungen, bei x = $70 "Exp: " und Exp (+$09A, drei Byte).
    const Font& f = base_.font;
    auto word = [&](std::size_t off) { return static_cast<std::uint32_t>(s.data[off - 2] | s.data[off - 1] << 8); };
    text_draw(w, f, rom_, terminated(s.location()));
    w.x = 0x70;
    text_draw(w, f, rom_, d_.lv);
    text_draw(w, f, rom_, terminated(menu_number(word(0x09D))));
    w.x = 0xA8;
    text_draw(w, f, rom_, d_.hp);
    text_draw(w, f, rom_, terminated(menu_number(word(0x06E))));
    text_newline(w, f);  // $8DCA1F: A = $0A, JSL $8CA761
    text_draw(w, f, rom_, terminated(s.boy()));
    w.x = 0x70;
    text_draw(w, f, rom_, d_.exp);
    text_draw(w, f, rom_, terminated(menu_number(word(0x09A) | static_cast<std::uint32_t>(s.data[0x09C - 2]) << 16)));
}

void LoadMenuScene::setup_frame() {
    menu_base_setup(base_, ppu_, writer_);
    vofs_[0] = vofs_[1] = vofs_[2] = 0xFFFF;
    hofs_[0] = hofs_[1] = hofs_[2] = 0;
    // $8DC6B1: Spiegel mit $0FFF ($8CB3B2), fünf Rahmen, fünf Fenster mit Texten; die Textpalette folgt ein Bild
    // später (step), wie im Abzug.
    menu_fill_multiply(ppu_.regs, writer_);
    for (int i = 0; i < 1024; ++i) {
        mirror_[0x1000 + 2 * i] = 0xFF;
        mirror_[0x1000 + 2 * i + 1] = 0x0F;
    }
    for (int c = -1; c < kSaveSlots; ++c) border(c, false);
    std::vector<TextWindow> wins;
    wins.push_back(menu_window(base_, 2, 2, 28, 2, 0x0C00, 3, 0));
    wins[0].flags |= 0x10;  // zentriert ($035F = $10)
    text_draw(wins[0], base_.font, rom_, d_.new_game);
    for (int k = 0; k < kSaveSlots; ++k) {
        wins.push_back(menu_window(base_, kSlotRow[k], 2, 28, 3, kSlotVram[k], 0, -1));
        TextWindow& w = wins.back();
        if (sram_.slot_valid(k)) {
            draw_slot(w, sram_.slot(k));
        } else {
            w.flags |= 8;  // Farbe 3
            text_draw(w, base_.font, rom_, d_.empty);
            w.flags &= ~8u;
        }
    }
    for (const TextWindow& w : wins) {
        text_window_tilemap(w, mirror_);
        text_window_upload(w, ppu_.vram);
    }
    upload_mirror();
}

void LoadMenuScene::step(std::uint16_t buttons) {
    const int f = frame_;
    sound_ = 0;
    if (f == first_) setup_frame();
    if (f == first_ + 1) {
        // $8DC6E1: Textpalette $C4:2524 in die Farben 0-3 ($8085FA, CGRAM-DMA).
        for (std::size_t i = 0; i + 1 < d_.pal_text.size(); i += 2)
            ppu_.cgram[i / 2] = static_cast<std::uint16_t>(d_.pal_text[i] | d_.pal_text[i + 1] << 8);
    }
    if (f == first_ + 7) {
        // Ende des Aufbaus: der geleerte OAM-Schatten (alles $E0) geht wieder ins OAM (am Abzug gemessen, Bild 2181).
        std::fill(ppu_.oam.begin(), ppu_.oam.begin() + 512, std::uint8_t{0xE0});
    }
    if (upload_queued_) {
        upload_mirror();
        upload_queued_ = false;
    }
    if (f == first_ + kLoopAfter) {
        // $808C5B Einblenden, $8DCA9D: Rahmen des Cursors hervorheben, Spiegel hochladen.
        border(cursor_, true);
        upload_mirror();
        fade_in_ = 1;
        loop_on_ = true;
    } else if (flash_ > 0) {
        // $8CBF53, ein Schritt pro Bild, danach weiter in der Schleife.
        writer_.write(ppu_.regs, 0x2106, kMosaic[flash_]);
        flash_ = flash_ + 1 < static_cast<int>(sizeof kMosaic) ? flash_ + 1 : 0;
    } else if (loop_on_ && choice_ == Choice::None) {
        const std::uint16_t held = buttons & 0x9F00;
        std::uint16_t act = 0;
        if (!held) {
            held_prev_ = 0;
            repeat_ = 15;
        } else if (held & held_prev_) {
            if (--repeat_ == 0) {
                repeat_ = 5;
                act = held;
            }
        } else {
            held_prev_ = held;
            repeat_ = 15;
            act = held;
        }
        const bool back = act & 0x0A00, ahead = act & 0x0500;  // hoch/links vor runter/rechts ($8DCAC7)
        if (back || ahead) {
            border(cursor_, false);
            if (back) cursor_ = cursor_ == 0 ? -1 : cursor_ < 0 ? 3 : cursor_ - 1;
            else cursor_ = cursor_ < 0 ? 0 : cursor_ == 3 ? -1 : cursor_ + 1;
            border(cursor_, true);
            upload_queued_ = true;
            sound_ = 0x03;
        } else if (act & 0x8000) {
            sound_ = 0x12;
            if (cursor_ >= 0 && !sram_.slot_valid(cursor_)) {
                writer_.write(ppu_.regs, 0x2106, kMosaic[0]);
                flash_ = 1;
            } else {
                choice_ = cursor_ < 0 ? Choice::NewGame : Choice::Load;
                chosen_at_ = f;
            }
        }
    }
    // Helligkeit: Einblenden 1 pro Bild bis 15; nach der Wahl ($8EE53B) ab dem dritten Bild 14 bis 1, dann
    // Zwangsaustastung, im Bild danach übernimmt die nächste Szene.
    if (fade_in_ > 0 && fade_in_ <= 15) inidisp_ = static_cast<std::uint8_t>(fade_in_++);
    if (chosen_at_ >= 0 && f >= chosen_at_ + 3) {
        const int b = 14 - (f - chosen_at_ - 3);
        inidisp_ = static_cast<std::uint8_t>(b >= 1 ? b : 0x8F);
        if (f == chosen_at_ + 18) done_ = true;
    }
    if (f >= first_ + 1) nmi_copy();
    ++frame_;
}

}  // namespace evermore
