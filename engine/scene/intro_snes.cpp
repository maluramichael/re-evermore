// SNES-Ausgabe des Vorspanns (IntroScene::compose): macht aus dem Zustand der Szene ein Bild im SNES-Format. Alles
// hier dient der Gleichheit mit dem Original; eine Ausgabe ohne SNES-Grenzen zeichnet Karte, TextWindow und Figuren
// direkt.
#include "core/bytes.h"
#include "scene/intro.h"
#include "script/text_box.h"

namespace evermore {

namespace {
constexpr std::uint8_t kBg3Map = 0x08;          // BG3SC: Tilemap Wort $0800, 32x32 (Prüfpunkt 21)
constexpr std::uint16_t kBg3Vofs = 0x3FF;       // Schatten $0118 im Feld
constexpr std::size_t kBg3MapByte = 0x1000;     // VRAM-Byte der BG3-Tilemap
constexpr std::size_t kBg3MirrorBytes = 0x700;  // $8CB397 lädt die Zeilen 0-27 hoch, 28-31 bleiben
constexpr std::size_t kBg3MapBytes = 0x800;     // ganze 32x32-Tilemap, dahinter liegen die Fensterkacheln
constexpr std::size_t kHudCharsByte = 0x3E90;
// Zeilen 0-23: dort steht in bg3_ dasselbe wie im Spiegel $7F:C800; darunter liegen die HUD-Kästen nur im VRAM.
constexpr std::size_t kBg3PlainBytes = 24 * 64;
constexpr std::size_t kHudColor = 8;
}  // namespace

void IntroScene::init_bg3(const PpuState& before) {
    // Das neue Spiel leert den Spiegel $7F:C800: Leerkachel $0FFF, dazu ein Feld $23FF in den Zeilen 24-27, Spalten
    // 3-30 (Abzug Prüfpunkt 21; welche Routine das schreibt, ist noch nicht verfolgt). Die Zeilen 28-31 lädt $8CB397
    // nicht hoch, dort bleibt das VRAM der Namenseingabe.
    constexpr std::uint16_t kBox = 0x23FF;
    constexpr int kBoxRow = 24, kBoxRows = 4, kBoxCol = 3, kBoxCols = 28;
    before_ = before;
    // Das neue Spiel lädt die HUD-Grafik ($CF86E6: Zeichen $3E9-$3FD nach VRAM $3E90, Farben nach CGRAM 8-15), auch
    // wenn das HUD noch nicht zu sehen ist (Abzug Prüfpunkt 21).
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    // Das Fenstersystem ($8CAED7) füllt per DMA Kachel $3FE mit $FF und die Leerkachel $3FF mit 0 (VRAM-Wort $1FF0
    // und $1FF8, je 16 Byte); die Fenster und der leere Spiegel stehen auf $3FF.
    constexpr std::size_t kSolidTile = 0x3FE0, kBlankTile = 0x3FF0, kTileBytes = 16;
    std::fill_n(before_.vram.begin() + kSolidTile, kTileBytes, std::uint8_t{0xFF});
    std::fill_n(before_.vram.begin() + kBlankTile, kTileBytes, std::uint8_t{0x00});
    // Die Fensterkacheln liegen im VRAM von $1800 an; was ein Fenster nicht überschreibt, bleibt stehen.
    std::copy(before_.vram.begin() + kBg3MapByte + kBg3MirrorBytes, before_.vram.begin() + kBg3HudCharsByte,
              text_out_.vram.begin() + kBg3MapByte + kBg3MirrorBytes);
    for (int row = 0; row < 28; ++row)
        for (int col = 0; col < 32; ++col) {
            const bool box = row >= kBoxRow && row < kBoxRow + kBoxRows && col >= kBoxCol && col < kBoxCol + kBoxCols;
            text_out_.put_entry(row, col, box ? kBox : kBg3BlankEntry);
        }
}

void IntroScene::init_obj_output(const PpuState& before) {
    // OBJ-Farben (CGRAM 128-255), Sprite-Zeichen und OAM wie die Namenseingabe sie hinterlässt; was keine Figur neu
    // belegt, bleibt als Rest stehen wie im Original.
    std::copy(before.cgram.begin() + ObjPaletteSnes::kFirstColor, before.cgram.end(), obj_pal_.cgram.begin());
    sprites_.inherit(before.vram, before.oam);
}

void IntroScene::request_loader_output() {
    std::vector<std::uint16_t> colors(ObjPaletteSnes::map_load_colors(room_->families.size()));
    for (std::size_t i = 0; i < colors.size(); ++i)
        colors[i] = vm_.r16(script::kPaletteBuffer + 2 * static_cast<std::uint32_t>(ObjPaletteSnes::kFirstColor + i));
    loader_output_ = std::move(colors);
}

void IntroScene::apply_loader_output() {
    // Kartenlader in der Zwangsaustastung: CGRAM-Füllung und Palettenladen (ObjPaletteSnes::map_load; die BG-Seite
    // führt FieldSnes), $808E99 setzt Sprite-Tabellen, Schatten und OAM neu.
    if (!loader_output_) return;
    obj_pal_.map_load(*loader_output_);
    loader_output_.reset();
    sprites_.full_init();
}

void IntroScene::send_obj_colors() {
    // CGRAM-Warteschlange der OBJ-Farben ($8085FA): Paletten und Blenden des vorigen Durchlaufs, im NMI.
    for (const ObjColorUpload& u : actors_.take_uploads()) obj_pal_.queue(u.first, u.colors);
    obj_pal_.nmi();
}

void IntroScene::compose(PpuState& s) {
    // Was die Szene nicht schreibt, bleibt wie nach der vorigen Szene (VRAM-Reste, CGRAM 0-15 außer den
    // Textfarben, Register ohne Bedeutung im Feld).
    s = before_;
    snes_->write(*field_, s);
    sprites_.write(s);
    obj_pal_.write(s);
    PpuRegs& r = s.regs;
    // Lader, $82 und $83 schreiben die Schirme direkt in die Register.
    r.tm = layers_[0];
    r.ts = layers_[1];
    r.cgadsub = layers_[2];
    r.cgwsel = layers_[3];
    r.inidisp = vm_.mem[script::kBrightness];
    r.bgsc[2] = kBg3Map;
    r.bg34nba = 0x00;
    r.hofs[2] = 0;
    r.vofs[2] = kBg3Vofs;
    // Farbe 0 (Hintergrund) setzt auch die Farbblende ($97 mit erster Farbe 0); CGRAM 1-3 sind die Textfarben.
    s.cgram[0] = field_->colors[0];
    text_out_.write(s, text_.window, placement());
}

void IntroScene::sync_window_mirror() {
    snes_->set_window_mirror(std::span<const std::uint8_t>(bg3_).subspan(kBg3MapByte, kBg3PlainBytes));
}

void IntroScene::put_hud_box(const Field::Hud& box) {
    // $8F87D4 schreibt die Kästen nur ins VRAM (nicht in den Spiegel); text_out_.vram steht hier für das VRAM.
    const auto entries = hud_box(hud_, box.hp, box.max_hp);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 10; ++x)
            write_u16(bg3_,
                      kBg3MapByte + 2 * static_cast<std::size_t>(((box.row + y) & 31) * 32 + ((box.col + x) & 31)),
                      entries[static_cast<std::size_t>(y * 10 + x)]);
}

void IntroScene::fill_bg3_map(int row0, int rows, int col0, int cols, std::uint16_t entry) {
    for (int row = row0; row < row0 + rows; ++row)
        for (int col = col0; col < col0 + cols; ++col)
            write_u16(bg3_, kBg3MapByte + 2 * static_cast<std::size_t>((row & 31) * 32 + (col & 31)), entry);
}

void IntroScene::clear_window_map() {
    // $8CB1AC (Fenster der Skripte, +$2A Bit 0: ohne Schließ-Animation), Abzug Prüfpunkt 32.
    text_window_close_map(text_, placement(), bg3_);
}

void restore_bg3_hidden_rows(std::span<const std::uint8_t> vram_before, std::span<std::uint8_t> bg3) {
    constexpr std::size_t kFrom = kBg3MapByte + kBg3MirrorBytes, kTo = kBg3MapByte + kBg3MapBytes;
    if (vram_before.size() < kTo || bg3.size() < kTo) return;
    std::copy(vram_before.begin() + kFrom, vram_before.begin() + kTo, bg3.begin() + kFrom);
}

void IntroScene::reset_bg3_map() {
    // Beim Laden einer Karte steht der Spiegel danach ganz auf der Leerkachel (Abzug Prüfpunkt 27). Die Zeilen 28-31
    // im VRAM sind danach wieder die der Namenseingabe, auch wo ein Fensterrand sie überschrieben hatte (Abzüge
    // Prüfpunkt 42 und 43; welche Übertragung des Laders das macht, ist nicht verfolgt). Die Fensterkacheln ab $1800
    // fasst der Lader nicht an (Orakel: an 26/27, 34/35 und 42/43 über den Kartenwechsel Byte für Byte gleich).
    fill_bg3_map(0, 28, 0, 32, kBlankEntry);
    restore_bg3_hidden_rows(before_.vram, bg3_);
}

void IntroScene::place_window() {
    // $8CB097: Tilemap-Einträge des Fensters in den Spiegel $7F:C800; sie bleiben nach CLEAR_TEXT stehen.
    text_window_tilemap(text_, placement(), bg3_);
    window_built_ = true;
}

}  // namespace evermore
