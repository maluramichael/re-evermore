#pragma once
// The internal menu in window resolution (#3769, HANDBUCH.md section 37): small window in the middle, tabs on top
// (saves first, then the settings tabs from re::menu), clean font, everything at the scale of the UI. The state of
// the settings is kept by re::menu::Menu (anvil), here are only tab choice and drawing. The tab Saves shows the
// slot menu (debug/slot_menu.h); its keys are handled by the game as before.
#include <re/system_font.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "debug/slot_menu.h"
#include "gfx/image.h"
#include "re/menu.h"

namespace evermore::ui {

// Tab number 0: the saves; after it the settings tabs in the order of re::menu::Menu::tabs().
constexpr int kSavesTab = 0;

struct Point {
    int x = 0, y = 0;
};

// The menu text: the font of the system in pixel height, smoothed, in window resolution (the pixel font of the game
// stays in the game picture). draw_text blends it over dst with the upper left corner at at.
enum class Weight { Normal, Bold };
struct Line {
    std::string_view text;
    std::uint32_t argb;
};
re::SystemFont menu_font(int height, Weight weight = Weight::Normal);
void draw_text(Image& dst, const re::SystemFont& font, Point at, const Line& line);

class InternalMenu {
public:
    InternalMenu(std::vector<re::menu::Entry> entries, re::menu::Hooks hooks);

    re::menu::Menu& settings() { return menu_; }
    const re::menu::Menu& settings() const { return menu_; }

    // Label of a row or a tab in the language of the game.
    std::string label(std::string_view id) const { return label_ ? label_(id) : std::string(id); }

    // Line about the selected row of a settings tab (Hooks::hint), empty: none.
    std::string hint() const {
        const auto rows = menu_.rows();
        if (rows.empty()) return {};
        const re::menu::Entry& row = *rows[static_cast<std::size_t>(menu_.row())];
        if (menu_.capturing() && row.kind == re::menu::Kind::KeyList) return label("key_list_hint");
        return hint_ ? hint_(row.id) : std::string();
    }

    bool open() const { return menu_.is_open(); }
    int tab() const { return tab_; }
    bool on_saves() const { return tab_ == kSavesTab; }
    int tab_count() const { return 1 + static_cast<int>(menu_.tabs().size()); }
    // Switch tab (wrapping); the settings tab in re::menu follows along.
    void step_tab(int direction);
    // Key on a settings tab; no effect on the tab Saves.
    void nav(re::menu::Nav n);

    // Picture in w x h (window resolution) with alpha: darkened background and the window. unit: pixels per UI unit of
    // measure (font height 15 units), whole number.
    Image paint(int w, int h, int unit, const debug::SlotMenuView& saves) const;

    // Picture below the rows of a tab (the map chosen in the Teleporter), scaled to fit; nullptr: none.
    void show_picture(const Image* picture) { picture_ = picture; }

private:
    std::function<std::string(std::string_view)> label_;
    std::function<std::string(std::string_view)> hint_;
    re::menu::Menu menu_;
    int tab_ = kSavesTab;
    const Image* picture_ = nullptr;
};

// UI unit of measure from the height of the window and the scale of the surface (ui_scale 1 to 4): so that the
// menu takes about a third of the height at 1080p with scale 1.
int menu_unit(int window_h, int ui_scale);

}  // namespace evermore::ui
