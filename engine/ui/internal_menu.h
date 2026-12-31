#pragma once
// Das interne Menü in Fensterauflösung (#3769, HANDBUCH.md Abschnitt 37): kleines Fenster in der Mitte, Reiter oben
// (Spielstände zuerst, dann die Reiter der Einstellungen aus re::menu), saubere Schrift, alles im Maßstab des UI.
// Der Zustand der Einstellungen führt re::menu::Menu (anvil), hier liegen nur Reiterwahl und Zeichnen. Der Reiter
// Spielstände zeigt das Menü der Plätze (debug/slot_menu.h); seine Tasten behandelt das Spiel wie bisher.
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

// Reiter Nummer 0: die Spielstände; danach die Reiter der Einstellungen in der Reihenfolge von re::menu::Menu::tabs().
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

    // Beschriftung einer Zeile oder eines Reiters in der Sprache des Spiels.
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
    // Reiter wechseln (rundum); der Reiter der Einstellungen folgt in re::menu mit.
    void step_tab(int direction);
    // Taste auf einem Reiter der Einstellungen; auf dem Reiter Spielstände ohne Wirkung.
    void nav(re::menu::Nav n);

    // Bild in w x h (Fensterauflösung) mit Alpha: abgedunkelter Hintergrund und das Fenster. unit: Pixel je
    // Maßeinheit des UI (Schrifthöhe 15 Einheiten), ganzzahlig.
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

// Maßeinheit des UI aus der Höhe des Fensters und dem Maßstab der Oberfläche (ui_scale 1 bis 4): so, dass das Menü
// bei 1080p mit Maßstab 1 etwa ein Drittel der Höhe nimmt.
int menu_unit(int window_h, int ui_scale);

}  // namespace evermore::ui
