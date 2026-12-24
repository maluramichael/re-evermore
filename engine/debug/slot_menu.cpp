#include "debug/slot_menu.h"
#include "re/cpp17.h"

#include <algorithm>

#include "debug/debug_text.h"
#include "re/string_view.h"

namespace evermore {
namespace debug {
namespace {

constexpr int kCharW = kCellWidth * kMenuScale;   // 8
constexpr int kLineH = kCellHeight * kMenuScale;  // 12
constexpr int kEdge = 2;
constexpr int kTop = 4;
constexpr int kRowsY = kTop + kLineH + 4;
constexpr int kPreviewW = 128;  // halbes SNES-Bild
constexpr int kPreviewH = 112;
constexpr int kDetailsY = kRowsY + kPreviewH + 4;
constexpr int kBarW = 160;
constexpr int kBarH = 10;

constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
constexpr std::uint32_t kYellow = 0xFFFFD040u;
constexpr std::uint32_t kGray = 0xFF8C8C8Cu;
constexpr std::uint32_t kOtherStart = 0xFF7090C0u;
constexpr std::uint32_t kSelectBar = 0xFF203060u;
constexpr std::uint32_t kFrame = 0xFF606060u;
constexpr std::uint32_t kEmptyBox = 0xFF101010u;

re::string_view clip(re::string_view s, std::size_t chars) {
    return s.substr(0, std::min(s.size(), chars));
}

int centered_x(const Image& img, re::string_view s) {
    return std::max(0, (img.width - static_cast<int>(s.size()) * kCharW) / 2);
}

void draw_rows(Image& img, const SlotMenuView& v, int width) {
    for (int k = 0; k < kDevSlots; ++k) {
        const SlotRow& r = v.rows[static_cast<std::size_t>(k)];
        const bool selected = k + 1 == v.selected;
        const int y = kRowsY + k * kLineH;
        if (selected) fill_rect(img, 0, y - 1, width, kLineH, kSelectBar);
        const std::uint32_t color = !r.used ? kGray : (!r.loadable ? kOtherStart : (selected ? kYellow : kWhite));
        const std::string text = (selected ? ">" : " ") + r.label;
        draw_text(img, kEdge, y, clip(text, static_cast<std::size_t>(width / kCharW)), color, kMenuScale);
    }
}

void draw_preview(Image& img, const SlotMenuView& v, int x) {
    fill_rect(img, x - 1, kRowsY - 1, kPreviewW + 2, kPreviewH + 2, kFrame);
    const Image* p = v.preview;
    if (p && p->width > 0 && p->width <= kPreviewW && p->height <= kPreviewH) {
        fill_rect(img, x, kRowsY, kPreviewW, kPreviewH, kEmptyBox);
        blit(img, *p, x, kRowsY);
        return;
    }
    fill_rect(img, x, kRowsY, kPreviewW, kPreviewH, kEmptyBox);
    const bool used = v.rows[static_cast<std::size_t>(re::clamp(v.selected, 1, kDevSlots) - 1)].used;
    const re::string_view text = used ? "NO PICTURE" : "EMPTY";
    const int tx = x + (kPreviewW - static_cast<int>(text.size()) * kCharW) / 2;
    draw_text(img, tx, kRowsY + (kPreviewH - kLineH) / 2, text, kGray, kMenuScale);
}

}  // namespace

std::vector<std::string> slot_menu_help() {
    return {"UP/DOWN 1-9 SELECT  ESC CLOSE", "ENTER LOAD F5/S SAVE DEL ERASE"};
}

void draw_slot_menu(Image& img, const SlotMenuView& v) {
    darken(img, 0, 0, img.width, img.height);
    const auto line = static_cast<std::size_t>(kMenuLineChars);
    const re::string_view title = v.message.empty() ? re::string_view("DEV SLOTS") : re::string_view(v.message);
    draw_text(img, kEdge, kTop, clip(title, line), v.message.empty() ? kWhite : kYellow, kMenuScale);
    const int preview_x = img.width - kPreviewW - kEdge;
    draw_rows(img, v, preview_x - 2 * kEdge);
    draw_preview(img, v, preview_x);
    const std::vector<std::string> help = slot_menu_help();
    const int help_y = img.height - static_cast<int>(help.size()) * kLineH - kEdge;
    const int max_details = std::max(0, (help_y - kDetailsY) / kLineH);
    for (int k = 0; k < std::min(max_details, static_cast<int>(v.details.size())); ++k)
        draw_text(img, kEdge, kDetailsY + k * kLineH, clip(v.details[static_cast<std::size_t>(k)], line), kWhite,
                  kMenuScale);
    for (std::size_t k = 0; k < help.size(); ++k)
        draw_text(img, kEdge, help_y + static_cast<int>(k) * kLineH, clip(help[k], line), kGray, kMenuScale);
}

void draw_progress(Image& img, re::string_view title, int percent) {
    darken(img, 0, 0, img.width, img.height);
    const int p = re::clamp(percent, 0, 100);
    const int mid = img.height / 2;
    const std::string text = std::string(title) + " " + std::to_string(p) + "%";
    draw_text(img, centered_x(img, text), mid - 2 * kLineH, text, kWhite, kMenuScale);
    const int bar_x = (img.width - kBarW) / 2;
    fill_rect(img, bar_x - 1, mid - 1, kBarW + 2, kBarH + 2, kFrame);
    fill_rect(img, bar_x, mid, kBarW, kBarH, kEmptyBox);
    fill_rect(img, bar_x, mid, kBarW * p / 100, kBarH, kYellow);
    const re::string_view cancel = "ESC CANCEL";
    draw_text(img, centered_x(img, cancel), mid + kBarH + kLineH, cancel, kGray, kMenuScale);
}

}  // namespace debug
}  // namespace evermore
