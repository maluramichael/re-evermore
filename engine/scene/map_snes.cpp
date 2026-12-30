#include "scene/map_snes.h"

#include <algorithm>
#include <utility>

#include "scene/page_snes.h"

namespace evermore {

namespace {
constexpr std::uint8_t kBg3Map = 0x08;     // BG3SC: Tilemap Wort $0800, 32x32 (Prüfpunkt 21)
constexpr std::uint16_t kBg3Vofs = 0x3FF;  // Schatten $0118 im Feld
constexpr std::size_t kHudColor = 8;
// Fläche der HUD-Kästen auf BG3, die $8F87D4 und $8F8A20 im Spiegel $7F:C800 leeren (Zeilen 24-27, Spalten 3-30).
constexpr int kHudAreaRow = 24, kHudAreaRows = 4, kHudAreaCol = 3, kHudAreaCols = 28;
constexpr std::uint16_t kHudAreaEntry = 0x23FF;
constexpr int kBg3Rows = 28, kBg3Cols = 32;

// Das Fenstersystem ($8CAED7) füllt per DMA Kachel $3FE mit $FF und die Leerkachel $3FF mit 0 (VRAM-Wort $1FF0 und
// $1FF8, je 16 Byte); die Fenster und der leere Spiegel stehen auf $3FF.
void put_window_fill_tiles(std::vector<std::uint8_t>& vram) {
    constexpr std::size_t kSolidTile = 0x3FE0, kBlankTile = 0x3FF0, kTileBytes = 16;
    std::fill_n(vram.begin() + kSolidTile, kTileBytes, std::uint8_t{0xFF});
    std::fill_n(vram.begin() + kBlankTile, kTileBytes, std::uint8_t{0x00});
}
}  // namespace

MapSnes::MapSnes(Bytes rom) : rom_(rom), figures_(rom), obj_colors_(rom), text_(rom), hud_(read_hud_assets(rom)) {}

void MapSnes::new_game(const PpuState& before) {
    before_ = before;
    // OBJ-Farben (CGRAM 128-255), Sprite-Zeichen und OAM wie die Namenseingabe sie hinterlässt; was keine Figur neu
    // belegt, bleibt als Rest stehen wie im Original.
    std::copy(before.cgram.begin() + ObjPaletteSnes::kFirstColor, before.cgram.end(), obj_colors_.cgram.begin());
    figures_.inherit(before.vram, before.oam);
    // Das neue Spiel lädt die HUD-Grafik ($CF86E6: Zeichen $3E9-$3FD nach VRAM $3E90, Farben nach CGRAM 8-15), auch
    // wenn das HUD noch nicht zu sehen ist (Abzug Prüfpunkt 21).
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    put_window_fill_tiles(before_.vram);
    // Die Fensterkacheln liegen im VRAM von $1800 an; was ein Fenster nicht überschreibt, bleibt stehen.
    std::copy(before_.vram.begin() + kBg3MapByte + kBg3MirrorBytes, before_.vram.begin() + kBg3HudCharsByte,
              text_.vram.begin() + kBg3MapByte + kBg3MirrorBytes);
    // Das neue Spiel leert den Spiegel $7F:C800: Leerkachel $0FFF, dazu das Feld der HUD-Kästen (Abzug Prüfpunkt 21;
    // welche Routine das schreibt, ist noch nicht verfolgt). Die Zeilen 28-31 lädt $8CB397 nicht hoch.
    text_.fill(0, kBg3Rows, 0, kBg3Cols, kBg3BlankEntry);
    clear_hud_area();
}

void MapSnes::restore(const Field& field, evermore::span<const std::uint8_t> wram, const PpuState& base) {
    before_ = base;
    // Zeichen wie im Abzug: dort liegen neben den Grafikslots der Karte auch Vorspann-Texte und Figurengrafik, die
    // FieldSnes nicht kennt; die Animationskanäle setzt restore_from_wram danach selbst.
    map_.emplace(field);
    map_->vram = base.vram;
    map_->restore_from_wram(field, wram);
    map_->fill(field);  // restore_from_wram füllt die Tilemaps nicht
    figures_.restore(wram, base.vram, base.oam);
    std::copy(base.cgram.begin() + ObjPaletteSnes::kFirstColor, base.cgram.end(), obj_colors_.cgram.begin());
    std::copy(base.vram.begin() + kBg3MapByte, base.vram.begin() + kBg3HudCharsByte, text_.vram.begin() + kBg3MapByte);
    layers = {base.regs.tm, base.regs.ts, base.regs.cgadsub, base.regs.cgwsel};
}

void MapSnes::load_map(const Field& field, FieldCarry carry, evermore::span<const std::uint8_t> vram_before) {
    map_.emplace(field, std::move(carry), vram_before);
}

void MapSnes::apply_loader_output() {
    // CGRAM-Füllung und Palettenladen (ObjPaletteSnes::map_load; die BG-Seite führt FieldSnes), $808E99 setzt
    // Sprite-Tabellen, Schatten und OAM neu.
    if (!loader_colors_) return;
    obj_colors_.map_load(*loader_colors_);
    loader_colors_.reset();
    figures_.full_init();
}

void MapSnes::queue_colors(const std::vector<ObjColorUpload>& uploads) {
    for (const ObjColorUpload& u : uploads) obj_colors_.queue(u.first, u.colors);
}

void MapSnes::nmi() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ ab load_map gesetzt.
    map_->nmi();
    apply_loader_output();
    figures_.begin_frame();
    obj_colors_.nmi();
}

void MapSnes::return_from_menu(const Field& field, const PpuState& menu, std::uint16_t style) {
    // Was die Karte nicht selbst schreibt, bleibt wie im Menü (VRAM-Reste, CGRAM); die Register der Karte gelten
    // weiter ($8EE08B).
    before_.vram = menu.vram;
    before_.cgram = menu.cgram;
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);  // $8F86E6
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    text_.reset_after_menu(menu.vram);
    load_frame_style(rom_, style, text_.vram, before_.cgram);
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ ab load_map gesetzt.
    map_->set_window_mirror(text_.mirror_rows());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    map_->reload(field, menu.vram);
    clear_hud_area();
}

void MapSnes::return_from_flight(std::uint16_t style) {
    constexpr std::size_t kFirstCleared = 16;  // $90CBCD
    std::fill(before_.vram.begin(), before_.vram.end(), std::uint8_t{0});
    std::fill(before_.cgram.begin() + kFirstCleared, before_.cgram.end(), std::uint16_t{0});
    obj_colors_.cgram.fill(0);
    figures_.full_init();
    SpriteSnes& sprites = figures_.sprites();
    std::fill(sprites.vram.begin(), sprites.vram.end(), std::uint8_t{0});
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ ab load_map gesetzt.
    map_->clear_for_flight();
    layers = {0x17, 0x11, 0x42, 0x02};  // TM, TS, CGADSUB, CGWSEL aus $8EE08B
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);  // $8F86E6
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    // $8CAED7: Füllkacheln und Rahmenzeichen neu; die nächste Karte baut ihre Fenster darauf.
    put_window_fill_tiles(before_.vram);
    load_frame_style(rom_, style, before_.vram, before_.cgram);
    text_.reset_after_menu(before_.vram);
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    map_->set_window_mirror(text_.mirror_rows());
    clear_hud_area();
}

void MapSnes::clear_hud_area() {
    text_.fill(kHudAreaRow, kHudAreaRows, kHudAreaCol, kHudAreaCols, kHudAreaEntry);
}

void MapSnes::put_hud_box(const Field::Hud& box) {
    // $8F87D4 schreibt die Kästen nur ins VRAM (nicht in den Spiegel); text_.vram steht hier für das VRAM.
    const auto entries = hud_box(hud_, box.hp, box.max_hp);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 10; ++x)
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): höchstens 29.
            text_.put_entry(box.row + y, box.col + x, entries[static_cast<std::size_t>(y * 10 + x)]);
}

void MapSnes::put_hud_frame(const Field::Hud& box) {
    const auto entries = hud_frame(hud_);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 10; ++x)
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): höchstens 29.
            text_.put_entry(box.row + y, box.col + x, entries[static_cast<std::size_t>(y * 10 + x)]);
}

void MapSnes::put_hud_hp(const Field::Hud& box) {
    // $8F911A schreibt sieben Einträge ab Spalte 2 der oberen Zeile.
    const auto entries = hud_box(hud_, box.hp, box.max_hp);
    for (int x = 2; x < 9; ++x) text_.put_entry(box.row, box.col + x, entries[static_cast<std::size_t>(x)]);
}

void MapSnes::put_hud_charge(const Field::Hud& box, bool solid, int percent) {
    const auto entries = hud_charge_entries(solid, percent);
    for (int x = 0; x < 8; ++x) text_.put_entry(box.row + 1, box.col + 1 + x, entries[static_cast<std::size_t>(x)]);
}

void MapSnes::compose(const Field& field, std::uint8_t inidisp, const TextScreen& text,
                      evermore::span<const std::uint8_t> memory, PpuState& out) {
    // Was die Szene nicht schreibt, bleibt wie nach der vorigen Szene (VRAM-Reste, CGRAM 0-15 außer den
    // Textfarben, Register ohne Bedeutung im Feld).
    out = before_;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ ab load_map gesetzt.
    map_->write(field, out);
    figures_.write(out);
    obj_colors_.write(out);
    PpuRegs& r = out.regs;
    r.tm = layers[0];
    r.ts = layers[1];
    r.cgadsub = layers[2];
    r.cgwsel = layers[3];
    r.inidisp = inidisp;
    r.bgsc[2] = kBg3Map;
    r.bg34nba = 0x00;
    r.hofs[2] = 0;
    r.vofs[2] = kBg3Vofs;
    // Farbe 0 (Hintergrund) setzt auch die Farbblende ($97 mit erster Farbe 0); CGRAM 1-3 sind die Textfarben.
    out.cgram[0] = field.colors[0];
    text_.write(out, text, memory);
}

}  // namespace evermore
