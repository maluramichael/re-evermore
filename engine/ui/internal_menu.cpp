#include "ui/internal_menu.h"

#include <algorithm>
#include <string>

#include "debug/menu_entries.h"
#include "gfx/blend.h"
#include "platform/display.h"

namespace evermore::ui {
namespace {

constexpr std::uint32_t kDim = 0x90000000u, kPanel = 0xF01A1C24u, kBorder = 0xFF3A3F55u, kTabOn = 0xFFFFFFFFu,
                        kTabOff = 0xFF8A90A8u, kAccent = 0xFFE8B84A, kText = 0xFFD8DCEAu, kMuted = 0xFF7C8298u,
                        kRowOn = 0x40FFFFFFu, kGrey = 0xFF5A5F72u;
constexpr int kPanelW = 480, kPanelH = 300;   // Einheiten
constexpr int kBody = 15, kSmall = 12;        // Schrifthöhen in Einheiten
constexpr int kRowsTop = 44, kRowPitch = 24;  // Zeilen eines Reiters der Einstellungen

// Rechteck mit Alpha über das Ziel ("over").
void fill(Image& dst, const Rect& r, std::uint32_t argb) {
    const int x0 = std::max(0, r.x), x1 = std::min(dst.width, r.x + r.w);
    for (int yy = std::max(0, r.y); yy < std::min(dst.height, r.y + r.h); ++yy)
        for (int xx = x0; xx < x1; ++xx) dst.at(xx, yy) = blend_over(dst.at(xx, yy), argb, argb >> 24);
}

// Vorschaubild ganzzahlig vergrößert (nächster Nachbar) deckend.
void blit(Image& dst, const Image& src, Point at, int scale) {
    for (int i = 0; i < src.width * src.height; ++i) {
        const int sx = i % src.width, sy = i / src.width;
        fill(dst, {at.x + sx * scale, at.y + sy * scale, scale, scale}, src.at(sx, sy) | 0xFF000000u);
    }
}

struct Fonts {
    re::SystemFont body, small, title;
    explicit Fonts(int unit)
        : body(menu_font(kBody * unit)),
          small(menu_font(kSmall * unit)),
          title(menu_font(kBody * unit, Weight::Bold)) {}
};

struct Frame {
    Image& img;
    const Fonts& fonts;
    int unit, x, y;  // Ecke des Fensters
    int px(int u) const { return u * unit; }
};

void draw_tabs(const Frame& f, const InternalMenu& m) {
    const std::vector<std::string> names = m.settings().tabs();
    std::vector<std::string> labels;
    int total = 0;
    for (int i = 0; i < m.tab_count(); ++i) {
        labels.push_back(m.label(i == kSavesTab ? "saves" : names[static_cast<std::size_t>(i - 1)]));
        total += f.fonts.title.width(labels.back());
    }
    // Der Abstand gibt nach, wenn die Reiter sonst rechts aus dem Fenster ragten (#3982).
    const int gap = std::min(f.px(16), (f.px(kPanelW - 20) - total) / std::max(1, m.tab_count() - 1));
    int x = f.x + f.px(10);
    for (int i = 0; i < m.tab_count(); ++i) {
        const std::string& label = labels[static_cast<std::size_t>(i)];
        const bool on = i == m.tab();
        draw_text(f.img, f.fonts.title, {x, f.y + f.px(8)}, {label, on ? kTabOn : kTabOff});
        const int w = f.fonts.title.width(label);
        if (on) fill(f.img, {x, f.y + f.px(8) + f.px(kBody) + f.px(3), w, std::max(1, f.px(2))}, kAccent);
        x += w + gap;
    }
    fill(f.img, {f.x, f.y + f.px(34), f.px(kPanelW), 1}, kBorder);
}

// The picture scaled into box (nearest neighbour), keeping its shape, centred.
void fit(Image& dst, const Image& src, const Rect& box) {
    const float scale = std::min(static_cast<float>(box.w) / static_cast<float>(src.width),
                                 static_cast<float>(box.h) / static_cast<float>(src.height));
    const int w = std::max(1, static_cast<int>(static_cast<float>(src.width) * scale));
    const int h = std::max(1, static_cast<int>(static_cast<float>(src.height) * scale));
    const int left = box.x + (box.w - w) / 2, top = box.y + (box.h - h) / 2;
    for (int y = std::max(0, -top); y < h && top + y < dst.height; ++y)
        for (int x = std::max(0, -left); x < w && left + x < dst.width; ++x)
            dst.at(left + x, top + y) = src.at(x * src.width / w, y * src.height / h) | 0xFF000000u;
}

struct SettingCell {
    Rect bounds{};
    bool selected = false;
};

void draw_setting(const Frame& f, const InternalMenu& m, const re::menu::Entry& row, const SettingCell& setting) {
    const Rect& cell = setting.bounds;
    const bool on = setting.selected;
    const int bar = cell.h - f.px(2);
    if (on) fill(f.img, {cell.x + f.px(6), cell.y + f.px(9) - bar / 2, cell.w - f.px(12), bar}, kRowOn);
    const auto color = !m.settings().enabled(row) ? kGrey : on ? kTabOn : kText;
    draw_text(f.img, f.fonts.body, {cell.x + f.px(14), cell.y}, {m.label(row.title ? row.title : row.id), color});
    if (row.kind == re::menu::Kind::Action) return;
    const bool typing = on && !m.settings().typing().empty();
    const std::string v = typing ? m.settings().typing() + "_" : m.settings().shown(row);
    const std::string shown = on ? "< " + v + " >" : v;
    draw_text(f.img, f.fonts.body, {cell.x + cell.w - f.px(14) - f.fonts.body.width(shown), cell.y},
              {shown, on ? kAccent : kMuted});
}

void draw_settings(const Frame& f, const InternalMenu& m, const Image* map, const std::string& message) {
    const auto rows = m.settings().rows();
    const int count = static_cast<int>(rows.size());
    const auto first_cheat = std::find_if(rows.begin(), rows.end(), [](const re::menu::Entry* row) {
        return std::string_view(row->id) == debug::kPartyCheatRows.front().id;
    });
    const int left_count = static_cast<int>(first_cheat - rows.begin());
    const bool split = left_count < count;
    const int left_width = f.px(split ? 294 : kPanelW);
    const int top = f.y + f.px(kRowsTop);
    constexpr int kHintTop = kPanelH - 38;
    const int across = std::max(left_count, count - left_count);
    const int line = f.px(std::min(kRowPitch, (kHintTop - kRowsTop) / std::max(1, across)));
    for (int i = 0; i < count; ++i) {
        const bool right = i >= left_count;
        const Rect cell = right
                              ? Rect{f.x + left_width, top + (i - left_count) * line, f.px(kPanelW) - left_width, line}
                              : Rect{f.x, top + i * line, left_width, line};
        draw_setting(f, m, *rows[static_cast<std::size_t>(i)], {cell, i == m.settings().row()});
    }
    const int bottom = f.y + f.px(kHintTop);
    const int map_y = top + left_count * line;
    if (map && bottom - map_y > f.px(2))
        fit(f.img, *map, {f.x + f.px(14), map_y, left_width - f.px(28), bottom - map_y - f.px(2)});
    if (split) fill(f.img, {f.x + left_width, top, 1, bottom - top - f.px(6)}, kBorder);
    const Point hint_at{f.x + f.px(14), bottom};
    const std::string hint = split && !message.empty() ? message : m.hint();
    if (!hint.empty()) draw_text(f.img, f.fonts.small, hint_at, {hint, split && !message.empty() ? kAccent : kMuted});
}

void draw_saves(const Frame& f, const debug::SlotMenuView& s) {
    int y = f.y + f.px(44);
    const int line = f.px(20);
    for (std::size_t i = 0; i < s.rows.size(); ++i, y += line) {
        const bool on = static_cast<int>(i) + 1 == s.selected;
        if (on) fill(f.img, {f.x + f.px(6), y - f.px(2), f.px(200), line}, kRowOn);
        const std::uint32_t c = on                    ? (s.rows[i].loadable ? kTabOn : kMuted)
                                : !s.rows[i].loadable ? kGrey
                                : s.rows[i].used      ? kText
                                                      : kMuted;
        draw_text(f.img, f.fonts.small, {f.x + f.px(12), y}, {s.rows[i].label, c});
    }
    const int px = f.x + f.px(216);
    if (s.preview) {
        const int scale = std::max(1, f.px(1) * 3 / 4);
        blit(f.img, *s.preview, {px, f.y + f.px(44)}, scale);
    }
    int dy = f.y + f.px(44) + f.px(112) * 3 / 4 * 2 + f.px(8);
    for (const std::string& d : s.details) {
        draw_text(f.img, f.fonts.small, {px, dy}, {d, kMuted});
        dy += f.px(15);
    }
    if (!s.message.empty()) draw_text(f.img, f.fonts.small, {px, f.y + f.px(kPanelH - 38)}, {s.message, kAccent});
}

}  // namespace

// Semi condensed on Linux only: without Segoe UI the fallback there is mostly DejaVu Sans, much wider, and the tabs of
// the menu ran into each other.
re::SystemFont menu_font(int height, Weight weight) {
#if defined(_WIN32) || defined(__APPLE__)
    constexpr bool kNarrow = false;
#else
    constexpr bool kNarrow = true;
#endif
    return re::SystemFont("Segoe UI", height, {weight == Weight::Bold, kNarrow, re::FontHeight::Pixels});
}

void draw_text(Image& dst, const re::SystemFont& font, Point at, const Line& line) {
    const int baseline = at.y + font.ascent();
    const std::uint32_t base_alpha = line.argb >> 24;
    font.draw(line.text, [&](int x, int y, std::uint8_t covered) {
        const int ox = at.x + 1 + x, oy = baseline + y;  // 1 pixel of margin on the left
        if (ox < 0 || oy < 0 || ox >= dst.width || oy >= dst.height) return;
        const std::uint32_t a = covered * base_alpha / 255u;
        if (a != 0) dst.at(ox, oy) = blend_over(dst.at(ox, oy), line.argb, a);
    });
}

InternalMenu::InternalMenu(std::vector<re::menu::Entry> entries, re::menu::Hooks hooks)
    : label_(hooks.label), hint_(hooks.hint), menu_(std::move(entries), std::move(hooks)) {}

void InternalMenu::step_tab(int direction) {
    const int count = tab_count();
    const int next = (tab_ + direction + count) % count;
    // re::menu führt die Reiter der Einstellungen selbst weiter: von Spielstände (0) auf den ersten, vom ersten zurück.
    if (next != kSavesTab && tab_ != kSavesTab)
        menu_.nav(direction > 0 ? re::menu::Nav::NextTab : re::menu::Nav::PrevTab);
    if (next == 1 && tab_ == kSavesTab) {
        while (menu_.tab() != 0) menu_.nav(re::menu::Nav::PrevTab);
    }
    if (next == count - 1 && tab_ == kSavesTab) {
        while (menu_.tab() != count - 2) menu_.nav(re::menu::Nav::NextTab);
    }
    tab_ = next;
}

void InternalMenu::nav(re::menu::Nav n) {
    if (!on_saves()) menu_.nav(n);
}

Image InternalMenu::paint(int w, int h, int unit, const debug::SlotMenuView& saves) const {
    Image img(w, h, 0x00000000u);
    if (!open()) return img;
    fill(img, {0, 0, w, h}, kDim);
    const Fonts fonts(unit);
    const int pw = kPanelW * unit, ph = kPanelH * unit;
    const Frame f{img, fonts, unit, (w - pw) / 2, (h - ph) / 2};
    fill(img, {f.x - 1, f.y - 1, pw + 2, ph + 2}, kBorder);
    fill(img, {f.x, f.y, pw, ph}, kPanel);
    draw_tabs(f, *this);
    if (on_saves())
        draw_saves(f, saves);
    else
        draw_settings(f, *this, picture_, saves.message);
    const char* help = on_saves() ? "Tab next tab   Up/Down slot   Enter load   S save   Del erase   Esc close"
                                  : "Left/Right value   Up/Down row   Tab next tab   Enter change   Esc close";
    draw_text(img, fonts.small, {f.x + f.px(12), f.y + f.px(kPanelH - 20)}, {help, kMuted});
    return img;
}

int menu_unit(int window_h, int ui_scale) {
    return std::max(1, (window_h * std::clamp(ui_scale, 1, 4) + 540) / 1080);
}

}  // namespace evermore::ui
