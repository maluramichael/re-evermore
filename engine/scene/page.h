#pragma once
// Ring menu status pages as meaningful state: frame, text window, characters, and what their buttons do.
// Each page has a module (page_status, page_weapon_skill, page_window_prefs, page_control_prefs); scene/field_page
// drives their flow (fades, return), and scene/page_snes builds the SNES-format image.
// Derivation: secret-of-evermore-re docs/ring-menu.md ("Pages") and code from $8D8000.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "menu/ring.h"
#include "save/sram.h"
#include "scene/pad.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"
#include "text/font.h"
#include "text/window.h"

namespace evermore {

// Rahmen in Kacheln ($8CBA0E), selected wie $8CBA8C hervorgehoben.
struct PageFrame {
    int col = 0, row = 0, cols = 0, rows = 0;
    bool selected = false;
};

// Game text windows used by pages (address of the structure).
enum class PageSlot : std::uint16_t {
    Title = 0x034D,
    Second = 0x0379,
    Third = 0x03A5,
    Fourth = 0x03DD,
    Fifth = 0x0409,
    Sixth = 0x0435,
    Heading = 0x0499,
};

struct PageWindow {
    PageSlot slot = PageSlot::Title;
    int row = 0, col = 0;  // Kacheln
    TextWindow text;
    int vram = 0;  // VRAM word for tiles, 0 = as used by status pages for each structure
};

// What a page shows besides its characters.
struct PageScreen {
    std::vector<PageFrame> frames;
    std::vector<PageWindow> windows;
    // Window Prefs preview box: area (tiles) filled with the selected pattern and decorative frame.
    std::optional<PageFrame> preview;
    // Load menu text colors ($C4:2524), as the load and save menus do.
    bool menu_colors = false;

    PageWindow* window(PageSlot slot);
};

// OBJ-Palette (Zeiger in Bank $90) in Zeile row ($90CFDB).
struct PagePalette {
    int row = 0;
    std::uint16_t pointer = 0;
};

// What pages read and modify. All pointers outlive the page.
struct PageContext {
    Bytes rom;
    const menu::RingRom& tables;
    const Font& font;
    evermore::span<std::uint8_t> wram;
    std::uint8_t* sound_option = nullptr;  // SRAM $306000 (1 stereo, 0 mono); nullptr: no save data
};

enum class PageEvent : std::uint8_t {
    None,
    Changed,  // screen() neu zeigen
    Rebuild,  // ausblenden, neu aufbauen, einblenden (R)
    Leave,    // return to the field
};

struct PageStep {
    PageEvent event = PageEvent::None;
    std::uint8_t sound = 0;       // Klang an den Treiber ($8C8662), 0 = keiner
    std::uint8_t apu_cmd = 0;     // Befehl an den Treiber ($8C84F1), 0 = keiner
    std::uint16_t apu_param = 0;  // dessen Y
};

// Shared by the save menu and Alchemy Setup: button help in the upper right, sounds, and button groups.
constexpr std::uint32_t kPageExitIcon = 0xCD40EC;
constexpr std::uint8_t kPageIconAttr = 0x38, kPageMoveSound = 0x03, kPagePickSound = 0x12;
constexpr int kPageIconRow = 0x0E, kPageLeftIcon = 0xA0, kPageRightIcon = 0xD2;
constexpr std::uint16_t kPageKeys = 0xDF00, kPageBack = 0x0A00, kPageOn = 0x0500, kPageAllKeys = 0xFFF0;

class Page {
public:
    virtual ~Page() = default;
    // Build contents: screen() and palettes() are valid afterward.
    virtual void build(const PageContext& c) = 0;
    // Buttons for one page loop pass, consumed from $0104 (latch).
    virtual PageStep input(const PageContext& c, PadLatch& latch) = 0;
    // Characters for one pass in original order; each draw advances animations by one tick.
    virtual void draw(const PageContext& c, std::vector<SpriteDraw>& out) = 0;

    const PageScreen& screen() const { return screen_; }
    evermore::span<const PagePalette> palettes() const { return palettes_; }

protected:
    PageScreen screen_;
    std::vector<PagePalette> palettes_;
};

// Page for a status ring entry, nullptr if it is not implemented yet (alchemy).
std::unique_ptr<Page> make_page(menu::RingCommand command);
// Player Status page; dog: start on the dog's page.
std::unique_ptr<Page> make_status_page(bool dog = false);
std::unique_ptr<Page> make_weapon_skill_page();
std::unique_ptr<Page> make_window_prefs_page();
std::unique_ptr<Page> make_control_prefs_page();
std::unique_ptr<Page> make_action_page();
// Save menu ($8C): writes to sram, then calls saved. location: place name terminated by 0.
std::unique_ptr<Page> make_save_page(Sram& sram, std::vector<std::uint8_t> location, std::function<void()> saved,
                                     std::function<void(SaveSlot&)> capture_position);

// "Alchemy Setup" ($63): puts learned formulas in the ring slots.
std::unique_ptr<Page> make_alchemy_page();

// Page building blocks (page.cpp).

// Window setup as used by pages: no custom frame, 4 spaces, spacing 1, margin 0, empty pattern.
PageWindow page_window(PageSlot slot, int row, int col, int width, int height, int top = 0, int line_gap = 1);
// Page title window; wider in another language ("Preferencias de Control").
PageWindow page_heading();
// Null-terminated text from ROM or WRAM (including the null); at most 256 bytes.
std::vector<std::uint8_t> page_rom_text(Bytes rom, std::uint32_t snes);
std::vector<std::uint8_t> page_ram_text(Bytes wram, std::size_t at);
// One call to text printer $8CA198 at the window's write position.
void page_print(const PageContext& c, TextWindow& w, std::vector<std::uint8_t> text);
void page_print(const PageContext& c, TextWindow& w, std::string_view text);
// ROM text in bank $C5.
void page_print_rom(const PageContext& c, TextWindow& w, std::uint16_t offset);
void page_newline(const PageContext& c, TextWindow& w);

// Metasprite an einer festen Stelle ($809032).
SpriteDraw page_sprite(std::uint32_t metasprite, int x, int y, std::uint8_t attr);

// Animierte Figur einer Seite: Block mit Animationsskript, je Zeichnung ein Takt ($9080D2, $9081BD).
class PageIcon {
public:
    // animation: action table entry ($90817B); palette_row: attribute word +$0C.
    void start(const PageContext& c, std::uint16_t animation, std::uint16_t block, std::uint8_t palette_row);
    void draw(const PageContext& c, int x, int y, std::vector<SpriteDraw>& out);
    bool active() const { return active_; }
    void stop() { active_ = false; }

private:
    ActorBlock block_{};
    std::uint16_t address_ = 0;
    std::uint8_t row_ = 0;
    bool active_ = false;
};

}  // namespace evermore
