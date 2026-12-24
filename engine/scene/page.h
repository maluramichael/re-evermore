#pragma once
// Die Statusseiten des Ringmenüs als Zustand mit Bedeutung: Rahmen, Textfenster und Figuren einer Seite und was ihre
// Tasten bewirken. Je Seite ein Modul (page_status, page_weapon_skill, page_window_prefs, page_control_prefs); den
// Ablauf um sie herum (Blenden, Rückweg) führt scene/field_page, das Bild im SNES-Format baut scene/page_snes.
// Herleitung: secret-of-evermore-re docs/ring-menu.md ("Seiten") und der Code ab $8D8000.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>
#include "core/span.h"
#include "re/optional.h"
#include "re/string_view.h"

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

// Die Textfenster des Spiels, die Seiten benutzen (Adresse der Struktur).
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
    int vram = 0;  // VRAM-Wort der Kacheln, 0 = wie die Statusseiten je Struktur
};

// Was eine Seite außer ihren Figuren zeigt.
struct PageScreen {
    std::vector<PageFrame> frames;
    std::vector<PageWindow> windows;
    // Vorschaukasten der Window Prefs: Fläche (Kacheln) in Muster und Zierrahmen der Einstellung.
    re::optional<PageFrame> preview;
    // Textfarben des Menüs ($C4:2524) laden, wie Lade- und Speichermenü es tun.
    bool menu_colors = false;

    PageWindow* window(PageSlot slot);
};

// OBJ-Palette (Zeiger in Bank $90) in Zeile row ($90CFDB).
struct PagePalette {
    int row = 0;
    std::uint16_t pointer = 0;
};

// Was Seiten lesen und ändern. Alle Zeiger leben länger als die Seite.
struct PageContext {
    Bytes rom;
    const menu::RingRom& tables;
    const Font& font;
    evermore::span<std::uint8_t> wram;
    std::uint8_t* sound_option = nullptr;  // SRAM $306000 (1 Stereo, 0 Mono); nullptr: ohne Spielstände
};

enum class PageEvent : std::uint8_t {
    None,
    Changed,  // screen() neu zeigen
    Rebuild,  // ausblenden, neu aufbauen, einblenden (R)
    Leave,    // zurück aufs Feld
};

struct PageStep {
    PageEvent event = PageEvent::None;
    std::uint8_t sound = 0;       // Klang an den Treiber ($8C8662), 0 = keiner
    std::uint8_t apu_cmd = 0;     // Befehl an den Treiber ($8C84F1), 0 = keiner
    std::uint16_t apu_param = 0;  // dessen Y
};

// Was Speichermenü und Alchemy Setup gemeinsam haben: die Knopfhilfe oben rechts, Klänge und Tastengruppen.
constexpr std::uint32_t kPageExitIcon = 0xCD40EC;
constexpr std::uint8_t kPageIconAttr = 0x38, kPageMoveSound = 0x03, kPagePickSound = 0x12;
constexpr int kPageIconRow = 0x0E, kPageLeftIcon = 0xA0, kPageRightIcon = 0xD2;
constexpr std::uint16_t kPageKeys = 0xDF00, kPageBack = 0x0A00, kPageOn = 0x0500, kPageAllKeys = 0xFFF0;

class Page {
public:
    virtual ~Page() = default;
    // Inhalt aufbauen: screen() und palettes() gelten danach.
    virtual void build(const PageContext& c) = 0;
    // Tasten eines Durchgangs der Seitenschleife, aus $0104 abgeholt (latch).
    virtual PageStep input(const PageContext& c, PadLatch& latch) = 0;
    // Figuren eines Durchgangs in der Reihenfolge des Originals; jede Zeichnung ist ein Takt der Animationen.
    virtual void draw(const PageContext& c, std::vector<SpriteDraw>& out) = 0;

    const PageScreen& screen() const { return screen_; }
    evermore::span<const PagePalette> palettes() const { return palettes_; }

protected:
    PageScreen screen_;
    std::vector<PagePalette> palettes_;
};

// Seite zu einem Eintrag des Statusrings, nullptr, wenn sie noch fehlt (Alchemie).
std::unique_ptr<Page> make_page(menu::RingCommand command);
// Seite Player Status; dog: beginnt mit der Seite des Hundes.
std::unique_ptr<Page> make_status_page(bool dog = false);
std::unique_ptr<Page> make_weapon_skill_page();
std::unique_ptr<Page> make_window_prefs_page();
std::unique_ptr<Page> make_control_prefs_page();
std::unique_ptr<Page> make_action_page();
// Speichermenü ($8C): schreibt in sram, ruft danach saved. location: Ort mit abschließender 0.
std::unique_ptr<Page> make_save_page(Sram& sram, std::vector<std::uint8_t> location, std::function<void()> saved);

// "Alchemy Setup" ($63): legt gelernte Formeln in die Ringplätze.
std::unique_ptr<Page> make_alchemy_page();

// Bausteine der Seiten (page.cpp).

// Fenster wie die Seiten sie anlegen: ohne eigenen Rahmen, Leerzeichen 4, Abstand 1, Rand 0, Muster leer.
PageWindow page_window(PageSlot slot, int row, int col, int width, int height, int top = 0, int line_gap = 1);
// Titelfenster der Seiten; in einer anderen Sprache breiter ("Preferencias de Control").
PageWindow page_heading();
// Nullterminierter Text der ROM bzw. des WRAM (mit der Null); höchstens 256 Byte.
std::vector<std::uint8_t> page_rom_text(Bytes rom, std::uint32_t snes);
std::vector<std::uint8_t> page_ram_text(Bytes wram, std::size_t at);
// Ein Aufruf des Textsetzers $8CA198 an der Schreibposition des Fensters.
void page_print(const PageContext& c, TextWindow& w, std::vector<std::uint8_t> text);
void page_print(const PageContext& c, TextWindow& w, re::string_view text);
// Text der ROM in Bank $C5.
void page_print_rom(const PageContext& c, TextWindow& w, std::uint16_t offset);
void page_newline(const PageContext& c, TextWindow& w);

// Metasprite an einer festen Stelle ($809032).
SpriteDraw page_sprite(std::uint32_t metasprite, int x, int y, std::uint8_t attr);

// Animierte Figur einer Seite: Block mit Animationsskript, je Zeichnung ein Takt ($9080D2, $9081BD).
class PageIcon {
public:
    // animation: Eintrag der Aktionstabelle ($90817B); palette_row: Attributwort +$0C.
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
