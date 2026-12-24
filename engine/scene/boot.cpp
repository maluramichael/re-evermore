#include "scene/boot.h"

#include "scene/title_script.h"
#include "script/main_loop.h"

#include <algorithm>
#include <stdexcept>
#include "core/format.h"

#include "core/bytes.h"
#include "sprite/actor_snes.h"

namespace evermore {

// C++14 wants a definition for a constant that is used by reference.
constexpr std::array<std::uint16_t, 4> BootScene::kOracleRngSeed;
constexpr int BootScene::kSliceChecked;
namespace {

// ROM-Adressen der Daten (Europa)
constexpr std::uint32_t kLogoChr = 0xC70100, kLogoMap = 0xC713A0, kPresentsChr = 0xC7163B;  // LZSS
constexpr std::uint32_t kPresentsMap = 0xC71B2D, kLogoPalette = 0xC70000, kLogoPaletteHead = 0xC71633;
constexpr std::uint32_t kWobble1 = 0x80B531, kWobble2 = 0x80B551;
constexpr std::uint32_t kTitleRoomByte = 0x938006;  // Kopf der Skripttabelle: Karte der Titelszene
constexpr std::uint32_t kObjPaletteA = 0x90AD72, kObjPaletteB = 0x90AE12;
constexpr std::uint32_t kBlankFill = 0x8CAFD9, kBlankFill2 = 0x8CAFDB;
constexpr std::uint32_t kHudChar3FE = 0xC43E94;  // nach den 0x150 Byte von $C4:3D44

// Ausschnitt der ROM ab einer SNES-Adresse; wirft an der Extraktionsgrenze, wenn die ROM zu kurz ist.
Bytes rom_at(Bytes rom, std::uint32_t snes, std::size_t n) {
    const std::size_t at = hirom_to_file(snes);
    if (at + n > rom.size()) throw std::runtime_error(evermore::format("ROM zu kurz für ${:06X} + {}", snes, n));
    return rom.subspan(at, n);
}

template <std::size_t N, typename T>
void read_words(Bytes rom, std::uint32_t snes, T* out) {
    const Bytes b = rom_at(rom, snes, 2 * N);
    for (std::size_t i = 0; i < N; ++i) out[i] = static_cast<T>(read_u16(b, 2 * i));
}

// Bildzahlen, die von CPU-Zeit abhängen statt von Daten, gemessen mit Mesen2 2.1.1 (Europa-ROM, Kaltstart,
// tools/mesen/title_dump.lua mit den Schaltern des Slice-Orakels: RAM mit Nullen, Controller an Port 1, SRAM leer;
// docs/slice.md): ab hier gilt der Zustand am Bildanfang. Mit Zufalls-RAM verschiebt sich die Titelszene um Bilder.
constexpr int kFirstNmi = 4;         // erste Kopie der Schattenregister (nach der Toninitialisierung $8C8300)
constexpr int kLogoRegisters = 7;    // $80B3B0 schreibt die Register des Logos
constexpr int kBlank = 8;            // INIDISP-Schatten $80 (Zwangsaustastung zum Laden)
constexpr int kChrLoaded = 20;       // $C7:0100 entpackt und nach VRAM $8000 (Entpacken ab Bild 8)
constexpr int kMapLoaded = 23;       // $C7:13A0 nach VRAM $0000
constexpr int kPresentsLoaded = 29;  // $C7:163B nach VRAM $4000, BG3-Tilemap gefüllt
constexpr int kDisplayOn = 30;       // Zeilen "PRESENTS", Paletten und Schatten fertig, Bild an
// Aus dem Code: $80B639 wartet 24 Bilder ($12 = $18), dann läuft die Schleife $80B66B ein Bild pro Runde.
constexpr int kLoopFirst = kDisplayOn + 0x18;

// Titelszene, ebenso gemessen. Ab dem Laden der Karte steuert das Startskript den Ablauf (Skript-VM).
constexpr int kTitleOam = 386;     // OAM mit dem Byte an $808DB2 gefüllt ($808F26)
constexpr int kTitleSetup = 387;   // Register ($8EE08B, Lader $909010), erste Paletten, NMI wieder an
constexpr int kTitleSecond = 420;  // zweiter Durchlauf der Engine-Initialisierung: Paletten, Multiplikator
constexpr int kTitleScript = 422;  // Startskript von Karte 97 bis MUSIC (Port-Mitschnitt: $1A $2A $2C in Bild 422)
constexpr int kTitleFadeIn = 507;  // Helligkeit 1 bis 15 und Kamerafahrt beginnen
constexpr int kTitleMap = 506;     // Ergebnis des Kartenladers im VRAM, BG1-Tilemap gefüllt ($909380)

// VRAM (Byteadressen) und CGRAM (Farbnummern) der Titelszene
constexpr unsigned kVramLogoChr = 0x8000, kVramLogoMap = 0x0000, kVramPresentsChr = 0x4000;  // Logo
constexpr std::size_t kVramBg3Map = 0x1000;                                                  // BG3-Tilemap, Wort $0800
constexpr std::size_t kVramHudChars = 0x3E90;  // Zeichen $3E9-$3FD (HudAssets), danach $3FE
constexpr std::size_t kVramBlank2 = 0x3FE0, kVramBlank = 0x3FF0, kVramChrBase = 0x4000;
constexpr std::size_t kVramMaps = 0x1000;     // Tilemaps BG1/BG2 der Karte
constexpr std::size_t kVramBgChars = 0x8000;  // BG-Zeichen der Karte ab kVramChrBase
constexpr std::size_t kBank7fBg3 = 0xC800;    // $7F:C800, Puffer der BG3-Tilemap
constexpr std::size_t kHudRow0 = 24, kHudRow1 = 28, kHudCol0 = 3, kHudCol1 = 31;  // HUD-Rechteck ($8F87D4)
constexpr std::uint16_t kHudRectTile = 0x23FF;
constexpr std::size_t kCgHud = 0, kCgHud2 = 8, kCgRoom = 16, kCgObjA = 225, kCgObjB = 241, kCgObjShared = 193;
constexpr std::size_t kCgCleared = 190;  // $7E6303 nach dem Löschen des WRAM

}  // namespace

BootData extract_boot(Bytes rom) {
    BootData d;
    rom_at(rom, kPresentsMap, d.presents_map.size());  // Länge prüfen, bevor die Entpacker lesen
    d.logo_chr = lzss_decompress(rom, hirom_to_file(kLogoChr));
    d.logo_map = lzss_decompress(rom, hirom_to_file(kLogoMap));
    d.presents_chr = lzss_decompress(rom, hirom_to_file(kPresentsChr));
    if (d.logo_chr.size() != 0x1800 || d.logo_map.size() != 0x800 || d.presents_chr.size() != 0x1400)
        throw std::runtime_error("Logo-Grafik hat unerwartete Größe ($C7:0100, $C7:13A0, $C7:163B)");
    const Bytes pm = rom_at(rom, kPresentsMap, d.presents_map.size());
    std::copy(pm.begin(), pm.end(), d.presents_map.begin());
    read_words<256>(rom, kLogoPalette, d.palette.data());
    read_words<4>(rom, kLogoPaletteHead, d.palette_head.data());
    read_words<32>(rom, kWobble1, d.wobble1.data());
    read_words<32>(rom, kWobble2, d.wobble2.data());

    d.title_room = rom_at(rom, kTitleRoomByte, 1)[0];
    d.title_room_data = read_room(rom, d.title_room);
    const Room& room = d.title_room_data;
    std::copy_n(room.header.begin() + 4, 4, d.title_screens.begin());  // TM, TS, CGADSUB, CGWSEL
    for (std::size_t r = 0; r < 7; ++r) d.room_palettes[r] = room.cgram[r + 1];
    d.window_base = read_window_base(rom);
    d.hud = read_hud_assets(rom);
    read_words<15>(rom, kObjPaletteA, d.obj_palette_a.data());
    read_words<15>(rom, kObjPaletteB, d.obj_palette_b.data());
    const auto bytes = [&](std::uint32_t snes, std::size_t n) {
        const Bytes b = rom_at(rom, snes, n);
        return std::vector<std::uint8_t>(b.begin(), b.end());
    };
    d.hud_char_3fe = bytes(kHudChar3FE, 0x10);
    d.blank_fill = rom_at(rom, kBlankFill, 1)[0];
    d.blank_fill2 = rom_at(rom, kBlankFill2, 1)[0];
    return d;
}

BootScene::BootScene(const BootData& data, Bytes rom, std::array<std::uint16_t, 4> rng_seed, Kind kind)
    : d_(data), rom_(rom), vm_(rom), kind_(kind), rng_seed_(rng_seed), sprites_(rom), obj_pal_(rom) {
    // Reset ($808020): Register belegen, VRAM und WRAM mit dem Byte an $808000 (0) füllen. CGRAM und OAM schreibt
    // der Reset nicht; bis zum ersten Schreiben gilt der Einschaltzustand, hier wie im Orakel 0.
    reset_registers();
    // Schatten nach dem Löschen des WRAM: $0106 = $8F, die VOFS-Schatten $0110, $0114, $0118, $011C = $00FF ($808175).
    sh_.vofs = {0x00FF, 0x00FF, 0x00FF, 0x00FF};
}

void BootScene::reset_registers() {
    PpuRegs& r = ppu_.regs;
    auto w = [&](unsigned a, std::uint8_t v) { writer_.write(r, a, v); };
    w(0x2100, 0x8F);
    for (unsigned a : {0x2101u, 0x2105u, 0x2106u, 0x2107u, 0x2108u, 0x2109u, 0x210Au, 0x210Bu, 0x210Cu}) w(a, 0);
    for (unsigned a = 0x210D; a <= 0x2114; ++a) {
        const std::uint8_t v = (a & 1) ? 0x00 : 0xFF;  // HOFS 0, VOFS $FF, je zweimal
        w(a, v);
        w(a, v);
    }
    w(0x211A, 0);
    w(0x211B, 0);
    w(0x211B, 1);
    w(0x211C, 0);
    w(0x211C, 0);
    w(0x211D, 0);
    w(0x211D, 0);
    w(0x211E, 0);
    w(0x211E, 1);
    w(0x211F, 0);
    w(0x211F, 0);
    w(0x2120, 0);
    w(0x2120, 0);
    for (unsigned a = 0x2123; a <= 0x212F; ++a) w(a, 0);
    w(0x2130, 0x30);
    w(0x2131, 0);
    w(0x2132, 0xE0);
    w(0x2133, 0);
}

void BootScene::nmi_copy() {
    sh_.write(ppu_.regs, writer_);
}

void BootScene::logo_registers() {
    // $80B3B0: Mode 1, BG3 vorn, BG1 und BG2 mit 16x16-Kacheln auf derselben Tilemap, BG1 Haupt-, BG2 Nebenbild,
    // Farbmathematik halbe Addition auf BG1, BG2 und Hintergrund.
    PpuRegs& r = ppu_.regs;
    const unsigned seq[][2] = {{0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x00}, {0x2109, 0x08},
                               {0x210B, 0x44}, {0x210C, 0x02}, {0x2105, 0x79}, {0x212C, 0x05},
                               {0x212D, 0x02}, {0x212E, 0x00}, {0x212F, 0x00}, {0x2123, 0x00},
                               {0x2124, 0x00}, {0x2125, 0x00}, {0x2131, 0x63}, {0x2130, 0x02}};
    for (const auto& s : seq) writer_.write(r, s[0], static_cast<std::uint8_t>(s[1]));
    // Der Code setzt $0122 zweimal auf 0 und lässt $0123/$0124 stehen; nach dem Löschen des WRAM sind alle drei 0.
    sh_.w12sel = 0;
}

void BootScene::vram_copy(unsigned byte_addr, const std::uint8_t* src, std::size_t n) {
    std::copy(src, src + n, ppu_.vram.begin() + byte_addr);
}

void BootScene::logo_upload_presents() {
    vram_copy(kVramPresentsChr, d_.presents_chr.data(), d_.presents_chr.size());
    // $80B49F: BG3-Tilemap ab Wort $0800 mit $240 Einträgen $2000 (Kachel 0, Priorität) füllen.
    for (unsigned i = 0; i < 0x240; ++i) {
        ppu_.vram[kVramBg3Map + 2 * i] = 0x00;
        ppu_.vram[kVramBg3Map + 2 * i + 1] = 0x20;
    }
}

void BootScene::logo_upload_rest() {
    // $80B4B1: drei Zeilen zu 16 Einträgen nach Wort $08A0, $08C0, $08E0 (Zeilen 5 bis 7 von BG3).
    for (unsigned row = 0; row < 3; ++row) vram_copy(0x1140 + row * 0x40, d_.presents_map.data() + row * 0x20, 0x20);
    // $80B4CF, $80B4EA: ganze Palette, dann Farben 0-3; $80B620: Farben 2 und 3 schwarz (blendet "PRESENTS" ein).
    // CGRAM hält 15 Bit je Farbe, Bit 15 des geschriebenen Worts fällt weg.
    for (std::size_t i = 0; i < ppu_.cgram.size(); ++i) ppu_.cgram[i] = d_.palette[i] & 0x7FFF;
    for (std::size_t i = 0; i < d_.palette_head.size(); ++i) ppu_.cgram[i] = d_.palette_head[i] & 0x7FFF;
    ppu_.cgram[2] = ppu_.cgram[3] = 0;
    // $80B5FD: Startwerte der Scroll-Schatten, $80B633: Bild an.
    sh_.hofs[0] = 0x0128;
    sh_.vofs[0] = 0xFFBF;
    sh_.hofs[1] = 0x0120;
    sh_.vofs[1] = 0xFFC7;
    sh_.hofs[2] = 0;
    sh_.vofs[2] = 0x000F;
    sh_.inidisp = 0x0F;
    // $80B64A: Startwerte der Schleife.
    x1_ = sh_.hofs[0];
    y1_ = sh_.vofs[0];
    x2_ = sh_.hofs[1];
    y2_ = sh_.vofs[1];
    wobble_ = 0;
    fade_ = 0xFFF5;
}

void BootScene::logo_iteration_before_nmi() {
    // $80B66B: BG1 und BG2 wandern zwei Zeilen pro Bild nach oben und ein Pixel nach links, mit Welle aus zwei
    // Tabellen.
    const unsigned i = wobble_ >> 1;  // X ist ein Byteversatz in Viererschritten, die Tabellen sind Wörter
    x1_ = static_cast<std::uint16_t>(x1_ - 1);
    sh_.hofs[0] = static_cast<std::uint16_t>(x1_ + d_.wobble1[i]);
    y1_ = static_cast<std::uint16_t>(y1_ + 2);
    sh_.vofs[0] = y1_;
    x2_ = static_cast<std::uint16_t>(x2_ - 1);
    sh_.hofs[1] = static_cast<std::uint16_t>(x2_ + d_.wobble2[i]);
    y2_ = static_cast<std::uint16_t>(y2_ + 2);
    sh_.vofs[1] = y2_;
    wobble_ = static_cast<std::uint16_t>((wobble_ + 4) & 0x3F);
}

void BootScene::logo_iteration_after_nmi() {
    // $80B6B9: Farben 2 und 3 ("PRESENTS") in der Austastlücke nach der NMI, Zähler $0E von -11 bis $F1.
    const auto a = static_cast<std::int16_t>(fade_);
    int v = -1;
    if (a < 0x51) {
        fade_ = static_cast<std::uint16_t>(fade_ + 1);
        if (static_cast<std::int16_t>(fade_) >= 0) v = fade_ >> 2;  // einblenden
    } else {
        fade_ = static_cast<std::uint16_t>(fade_ + 1);
        if (a < 0xF1) v = ((0xF0 - a) >> 1) >> 2;  // ausblenden
    }
    if (v >= 0) {
        ppu_.cgram[2] = static_cast<std::uint16_t>(v & 0xFF);
        ppu_.cgram[3] = static_cast<std::uint16_t>((v & 0xFF) >> 1);
    }
    // $80B6FE: Ende, sobald BG1-VOFS $01BD erreicht.
    if (static_cast<std::int16_t>(y1_ - 0x01BD) >= 0) loop_on_ = false;
}

void BootScene::title_registers() {
    PpuRegs& r = ppu_.regs;
    // $8EE08B, Zwangsaustastung. Der 16-Bit-Schreibzugriff auf $2100 trifft auch $2101.
    const unsigned seq[][2] = {{0x2100, 0x8F}, {0x2101, 0x00}, {0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x04},
                               {0x2109, 0x08}, {0x210B, 0x22}, {0x210C, 0x00}, {0x2105, 0x39}, {0x212C, 0x17},
                               {0x212D, 0x11}, {0x212E, 0x00}, {0x212F, 0x00}, {0x2131, 0x42}, {0x2130, 0x02}};
    for (const auto& s : seq) writer_.write(r, s[0], static_cast<std::uint8_t>(s[1]));
    sh_.vofs[2] = 0xFFFF;
    sh_.hofs[2] = 0;
    // Kartenlader $909010: MOSAIC aus, dann TM, TS, CGADSUB, CGWSEL aus dem Kopf der Karte.
    writer_.write(r, 0x2106, 0x00);
    writer_.write(r, 0x212C, d_.title_screens[0]);
    writer_.write(r, 0x212D, d_.title_screens[1]);
    writer_.write(r, 0x2131, d_.title_screens[2]);
    writer_.write(r, 0x2130, d_.title_screens[3]);
    fill_multiply(r, writer_, kMirrorFill);
}

void BootScene::title_palettes(bool second) {
    // Reihenfolge der CGRAM-Übertragungen in der Initialisierung (docs/title.md dort).
    auto& c = ppu_.cgram;
    auto put = [&](std::size_t at, const std::uint16_t* src, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) c[at + i] = src[i] & 0x7FFF;
    };
    if (!second) {
        put(kCgHud2, d_.hud.colors.data(), 8);
        put(kCgObjA, d_.obj_palette_a.data(), 15);
        put(kCgObjB, d_.obj_palette_b.data(), 15);
        put(kCgObjShared, d_.obj_palette_a.data(), 15);
        put(kCgObjShared, d_.obj_palette_b.data(), 15);
        put_window_palettes();
        std::fill(c.begin() + kCgRoom, c.end(), std::uint16_t{0});  // $90CBF1: Farben 16-255 aus der Null an $808000
        for (std::size_t r = 0; r < 7; ++r) put(kCgRoom + 16 * r, d_.room_palettes[r].data(), 16);  // über $7E61A7
    } else {
        put(kCgObjA, d_.obj_palette_a.data(), 15);
        put(kCgObjB, d_.obj_palette_b.data(), 15);
        c[kCgCleared] = 0;
        put_window_palettes();
    }
}

void BootScene::put_window_palettes() {
    put_palette(ppu_.cgram, kCgHud, d_.window_base.pal_text);
    put_palette(ppu_.cgram, kCgHud + 4, d_.window_base.pal_pattern);
}

void BootScene::title_vram() {
    // Ergebnis der Engine-Initialisierung (Bilder 386-505, Zwangsaustastung): HUD-Grafik ($8CAF6F, $8CAFB5) und
    // BG3-Tilemap aus dem Puffer $7FC800 ($8CB39C, $700 Byte), den $8CB3C5 mit $0FFF und dem HUD-Rechteck
    // ($8F87D4: x 3, y 24, 28 x 4) mit $23FF gefüllt hat.
    auto& v = ppu_.vram;
    bg3_.fill();
    for (std::size_t row = kHudRow0; row < kHudRow1; ++row)
        for (std::size_t col = kHudCol0; col < kHudCol1; ++col)
            write_u16(bg3_.map(), kVramBg3Map + 2 * (row * 32 + col), kHudRectTile);
    bg3_.upload(v);
    put_vram(v, kVramPatternTiles, d_.window_base.pattern_tiles);    // BG3-Zeilen 28 und 29
    put_vram(v, kVramPatternTiles2, d_.window_base.pattern_tiles2);  // Zeichen $3E8
    std::copy(d_.hud.chars.begin(), d_.hud.chars.end(), v.begin() + kVramHudChars);
    std::copy(d_.hud_char_3fe.begin(), d_.hud_char_3fe.end(), v.begin() + kVramHudChars + d_.hud.chars.size());
    std::fill(v.begin() + kVramBlank2, v.begin() + kVramBlank, d_.blank_fill2);  // DMA mit festem Quellbyte
    std::fill(v.begin() + kVramBlank, v.begin() + kVramChrBase, d_.blank_fill);
    title_load_map();
}

void BootScene::title_load_script() {
    // Kartenlader und Startskript von Karte 97 im ersten Takt der Hauptschleife (Bilder 421-506): das Skript läuft
    // bis zu seinem ersten YIELD, Befehl $26 setzt die Kamera aufs Ziel (0, 528). Sein MUSIC schickt das Original in
    // Bild 422 (Port-Mitschnitt) und wartet im Lader, bis das Lied läuft; die Befehle danach kommen in Bild 505, kurz
    // bevor der Lader fertig ist. Zu sehen ist davon bis zum Ende des Laders nichts (Zwangsaustastung, title_load_map).
    field_.emplace(d_.title_room_data);
    title_host_.emplace(*field_, vm_);
    install_title_ops(vm_, *title_host_, sound_);
    actors_.emplace(rom_, *field_);
    actors_->reset(vm_, evermore::make_span(ppu_.cgram).subspan(ObjPaletteSnes::kFirstColor));
    actors_->install(vm_);
    title_host_->on_color_fade = [this](const script::ScriptHost::ColorFade& f) { actors_->color_fade(vm_, f); };
    std::copy(ppu_.cgram.begin() + ObjPaletteSnes::kFirstColor, ppu_.cgram.end(), obj_pal_.cgram.begin());
    for (std::size_t i = 0; i < rng_seed_.size(); ++i)
        vm_.w16(static_cast<std::uint32_t>(script::kRng + 2 * i), rng_seed_[i]);
    script::init_game_variables(vm_, false);  // wie das Orakel: SRAM leer
    script::set_map_bounds(vm_, {0, 0, static_cast<std::uint16_t>(d_.title_room_data.width * 16),
                                 static_cast<std::uint16_t>(d_.title_room_data.height * 16)});
    vm_.mem[script::kBrightness] = sh_.inidisp;
    vm_.w32(script::kTick, 1);
    // Das Startskript $93:E1D4, das Karte 97 lädt, belegt Slot $28FC noch; das Kartenskript bekommt den nächsten.
    vm_.w16(script::kSlotBase + script::kSlotState, static_cast<std::uint16_t>(script::SlotState::Run));
    vm_.start_map(d_.title_room);
    sound_.music_wait = kTitleMap - 1 - kTitleScript;
    vm_.run_slots();
    sound_.music_wait = 0;
    vm_.w16(script::kSlotBase + script::kSlotState, static_cast<std::uint16_t>(script::SlotState::Free));
}

// step() ruft diese erst, wenn field_ und actors_ (Bild 422) und snes_ (Bild 506) stehen.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void BootScene::title_load_map() {
    // Ende des Laders: Rest des ersten Takts ($8FAF5F bis $8C89B7) und die Tilemaps nach der Kamera des Skripts.
    FieldCarry before;  // Bank $7F vor dem Lader: nur der BG3-Puffer $7FC800
    before.bank7f.assign(0x10000, 0);
    std::copy_n(bg3_.map().begin() + kVramBg3Map, 0x800, before.bank7f.begin() + kBank7fBg3);
    snes_.emplace(*field_, std::move(before), ppu_.vram);
    actors_->tick(vm_);
    field_->set_camera(vm_.r16(script::kScrollX), vm_.r16(script::kScrollY));
    snes_->fill(*field_);
    script::step_fade(vm_);
    sound_.tick();
    script::move_camera(vm_);
    copy_map_vram();
}

void BootScene::title_exit_fade() {
    // $8EE563: je Bild Lautstärke ($28, Zähler * 16) und Helligkeit = Zähler, dann Zähler - 1; bei 0 oder darunter
    // alle Stimmen aus ($1A, $1C), dann schaltet $8085D8 im nächsten Bild das Bild ab ($8F). Abzug mit Start in Bild
    // 2200: F, E bis 1, dann $8F; ohne Start (Bild 2624) dasselbe bei abgeschaltetem Bild: 8F, 8E bis 81, 8F.
    if (exit_phase_ == ExitPhase::Waiting) {
        // Nach dem letzten Durchlauf wartet die Leerlaufschleife $8F97C8 auf den NMI, dann $8EE563 ($80858C) auf den
        // nächsten: erst danach kommt die erste Stufe (Abzug mit Start in Bild 2200: E in Bild 2205).
        exit_phase_ = ExitPhase::Fading;
    } else if (exit_phase_ == ExitPhase::Fading) {
        // Lautstärke zwei Bilder vor der Helligkeit, die sie zeigt (Port-Mitschnitt mit START in Bild 2153: $28 F0 in
        // Bild 2155, $1A und $1C in 2169; Namenseingabe ab 2173 wie im Orakel).
        sound_.frame = frame_ - 2 + lost_;
        sound_.send(TitleSound::kVolume, static_cast<std::uint16_t>(exit_counter_ << 4));
        sh_.inidisp = static_cast<std::uint8_t>((sh_.inidisp & 0x80) | exit_counter_);
        if (--exit_counter_ <= 0) {
            sound_.send(TitleSound::kKeyOffAll, 0);
            sound_.send(TitleSound::kKeyOff, 0x8000);
            sound_.faded_out = true;
            exit_phase_ = ExitPhase::Blank;
        }
    } else if (exit_phase_ == ExitPhase::Blank) {
        sh_.inidisp = 0x8F;
        exit_phase_ = ExitPhase::Done;
    }
}

void BootScene::copy_map_vram() {
    // SNES-Ausgabe der Karte: Tilemaps BG1/BG2 und BG-Zeichen; BG3, HUD und Sprites bleiben.
    std::copy_n(snes_->vram.begin(), kVramMaps, ppu_.vram.begin());
    std::copy_n(snes_->vram.begin() + kVramChrBase, kVramBgChars, ppu_.vram.begin() + kVramChrBase);
}

void BootScene::title_tick(bool first, std::uint16_t pad_new) {
    // Ein Takt der Hauptschleife ($8EE417); im ersten Bild nach dem Laden zeigt das Bild noch den Ladetakt.
    sprites_.begin_frame();  // $808F84 nach dem NMI
    if (!first) {
        PassInput in;
        for (std::size_t i = 0; i < in.rng.size(); ++i)
            in.rng[i] = vm_.r16(static_cast<std::uint32_t>(script::kRng + 2 * i));
        if (rng_source_ && rng_source_(vm_.r32(script::kTick) + 1, in))
            for (std::size_t i = 0; i < in.rng.size(); ++i)
                vm_.w16(static_cast<std::uint32_t>(script::kRng + 2 * i), in.rng[i]);
        // Der Takt läuft im Bild vor dem, das ihn zeigt (Port-Mitschnitt: Klang des Blitzes in Bild 1635).
        lost_ += in.frames - 1;
        sound_.frame = frame_ - 1 + lost_;
        vm_.tick();
        actors_->tick(vm_, in.frames);  // $8FAF5F
        field_->tick_objects();
        script::step_fade(vm_);
        sound_.tick();
        script::move_camera(vm_);
    }
    if (script::title_exit_flags(vm_)) {
        exit_phase_ = ExitPhase::Waiting;
        exit_counter_ = vm_.mem[script::kBrightness] & 0x0F;
    }
    // Anfang des nächsten Durchlaufs ($8EE3FB): Start setzt dort Flag $495, bevor dessen Skripte laufen.
    constexpr std::uint16_t kStartFlagByte = script::kVarsA + (0x495 >> 3);
    constexpr std::uint8_t kStartFlagBit = 1 << (0x495 & 7);
    const bool before = vm_.mem[kStartFlagByte] & kStartFlagBit;
    script::poll_start(vm_, pad_new & kPadStart);
    if (!before && (vm_.mem[kStartFlagByte] & kStartFlagBit)) start_taken_ = true;
    sh_.inidisp = vm_.mem[script::kBrightness];
    field_->set_camera(vm_.r16(script::kScrollX), vm_.r16(script::kScrollY));
    for (std::size_t i = 0; i < 2; ++i) {
        sh_.hofs[i] = field_->layer_x[i];
        sh_.vofs[i] = static_cast<std::uint16_t>(field_->layer_y[i] - 1);
    }
    // SNES-Ausgabe: Kachelanimation, Nachladen und Objektstempel überträgt die NMI; hier gleich ins VRAM.
    const int tile_changes = field_->tick_animation();
    title_sprites(first ? 0 : tile_changes);
    snes_->stream(*field_);
    snes_->stamp(*field_);
    snes_->sync(*field_);
    snes_->nmi();
    copy_map_vram();
    title_sprites_nmi();
}

void BootScene::title_sprites(int tile_changes) {
    // Reihenfolge eines Durchlaufs im Mitschnitt: Blitze direkt an sprite_compose ($91CA8D, im Figurendurchlauf),
    // dann nimmt die Kachelanimation ihr Budget ($90A288), dann die Anzeigeliste ($8FC5B3/$8096BA), dann $808FED.
    for (const SpriteDraw& d : actors_->bolt_draws()) sprites_.compose(d);
    constexpr int kTileUploads = 10;  // $90A1BF
    sprites_.share_budget_with_tiles(static_cast<std::uint16_t>(kTileUploads - tile_changes));
    ActorView view;
    view.cam_x = vm_.r16(script::kScrollX);
    view.cam_y = vm_.r16(script::kScrollY);
    const std::vector<Actor> actors = actors_->actors(vm_);
    for (const SpriteDraw& d : actor_draws(actors, view)) sprites_.compose(d);
    sprites_.finalize();
}

void BootScene::title_sprites_nmi() {
    // NMI: Sprite-Zeichen und OAM (nur nach finalize), CGRAM-Warteschlange der Paletten und Blenden.
    color_uploads_ = actors_->take_uploads();
    for (const ObjColorUpload& u : color_uploads_) obj_pal_.queue(u.first, u.colors);
    sprites_.nmi();
    obj_pal_.nmi();
    sprites_.write(ppu_);
    obj_pal_.write(ppu_);
}
// NOLINTEND(bugprone-unchecked-optional-access)

void BootScene::restart_logo(std::uint16_t pad_new) {
    constexpr std::uint16_t kSkipButtons = 0xF0F0;  // $0E6B ($80B5B1)
    constexpr int kBlackBeforeTitle = 5;            // Mitschnitt: Karte 97 fünf Bilder nach dem Ende des Logos
    if (kind_ != Kind::Restart) return;
    // Ohne Knopf endet das Logo von selbst; beim Einschalten lädt dann der Treiber, hier nicht.
    if (!skipped_ && loop_end_ > 0 && frame_ == loop_end_ + 3) frame_ = kTitleOam - kBlackBeforeTitle;
    if (skip_fade_ == 0) {  // $8085D8, dann der Titel
        sh_.inidisp = 0x8F;
        skip_fade_ = -1;
        frame_ = kTitleOam - kBlackBeforeTitle;
        return;
    }
    if (skip_fade_ > 0) {  // $8EE53B: je Bild eine Stufe dunkler
        sh_.inidisp = static_cast<std::uint8_t>(skip_fade_--);
        return;
    }
    if (skipped_ || !(pad_new & kSkipButtons) || frame_ < kDisplayOn || (loop_end_ > 0 && !loop_on_)) return;
    skipped_ = true;
    // In der Standzeit gleich abschalten ($80B647), in der Schleife erst ausblenden.
    skip_fade_ = loop_on_ ? sh_.inidisp & 0x0F : 0;
    loop_on_ = false;
    loop_end_ = 0;
}

void BootScene::step(std::uint16_t pad_new) {
    restart_logo(pad_new);
    const int f = ++frame_;
    // Tonbefehle im Takt des Originals: Bild f, mit rng_source plus die Bilder, die das Original bis hier länger
    // brauchte (nur in den Tests; das Spiel baut keine Ruckler nach, docs/plan.md).
    sound_.release(f + lost_);
    sound_.frame = f + lost_;

    // Hauptschleife vor der NMI.
    if (f == kBlank) sh_.inidisp = 0x80;
    if (f == kDisplayOn) logo_upload_rest();
    if (f == kLoopFirst && !skipped_) loop_on_ = true;
    const bool iterate = loop_on_;
    if (iterate) logo_iteration_before_nmi();
    // Nach der Schleife ($80B718): $8085D8 wartet ein Bild, setzt $0106 = $8F, wartet; dann $80858C und NMI aus.
    if (loop_end_ > 0 && f == loop_end_ + 2) sh_.inidisp = 0x8F;

    // Titelszene vor der NMI.
    if (f == kTitleOam) {  // $808E99: OAM-Schatten, Tabellen und OAM leer
        sprites_.full_init();
        sprites_.write(ppu_);
        // Tonbefehle beim Aufbau (Port-Mitschnitt des Slice-Orakels, .local/apu/slice/ports.txt): $16 in Bild 386,
        // nach der NMI $1A und $1C in Bild 387.
        sound_.send(TitleSound::kPanning, 0);
    }
    if (f == kTitleSetup) {
        sound_.send(TitleSound::kKeyOffAll, 0);
        sound_.send(TitleSound::kKeyOff, 0x8000);
        title_registers();
        title_palettes(false);
        nmi_on_ = true;
    }
    if (f == kTitleSecond) {
        title_palettes(true);
        fill_multiply(ppu_.regs, writer_, kMirrorFill);
        fill_multiply(ppu_.regs, writer_, kHudRectTile);
    }
    if (f == kTitleScript) title_load_script();
    if (f == kTitleMap) title_vram();
    if (f >= kTitleFadeIn && !title_done())
        title_tick(f == kTitleFadeIn, pad_new);
    else if (title_done())
        title_exit_fade();

    if (f == kFirstNmi) nmi_on_ = true;
    if (nmi_on_) nmi_copy();
    if (loop_end_ > 0 && f == loop_end_ + 3) nmi_on_ = false;

    // Austastlücke nach der NMI und Ladezeit in der Zwangsaustastung.
    if (f == kLogoRegisters) logo_registers();
    if (f == kChrLoaded) vram_copy(kVramLogoChr, d_.logo_chr.data(), d_.logo_chr.size());
    if (f == kMapLoaded) vram_copy(kVramLogoMap, d_.logo_map.data(), d_.logo_map.size());
    if (f == kPresentsLoaded) logo_upload_presents();
    if (iterate) {
        logo_iteration_after_nmi();
        if (!loop_on_) loop_end_ = f;
    }
}

}  // namespace evermore
