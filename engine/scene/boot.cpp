#include "scene/boot.h"

#include <algorithm>
#include <stdexcept>

namespace evermore {
namespace {

// Dateiversatz einer ROM-Adresse (HiROM ohne Kopierkopf, secret-of-evermore-re/docs/rom.md).
constexpr std::size_t file(std::uint32_t snes) { return snes & 0x3FFFFF; }

std::uint16_t le16(Bytes rom, std::size_t at) {
    if (at + 1 >= rom.size()) throw std::out_of_range("read past the end of the ROM");
    return static_cast<std::uint16_t>(rom[at] | rom[at + 1] << 8);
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

// Titelszene, ebenso gemessen. Die Kamerafahrt (Start, ein Pixel pro Bild, 512 nach rechts, 528 nach oben) steuert
// das Ereignisskript der Karte; bis es dekodiert ist, stehen die Bildzahlen hier (docs/title.md dort).
constexpr int kTitleOam = 386;       // OAM mit dem Byte an $808DB2 gefüllt ($808F26)
constexpr int kTitleSetup = 387;     // Register ($8EE08B, Lader $909010), erste Paletten, NMI wieder an
constexpr int kTitleSecond = 420;    // zweiter Durchlauf der Engine-Initialisierung: Paletten, Multiplikator
constexpr int kTitleFadeIn = 507;    // Helligkeit 1 bis 15 und Kamerafahrt beginnen
constexpr int kTitleMap = 506;       // Ergebnis des Kartenladers im VRAM, BG1-Tilemap gefüllt ($909380)
constexpr int kTitleMapBg2 = 507;    // BG2-Tilemap gefüllt; ab hier ein Takt der Hauptschleife je Bild
constexpr int kPanRight = 512;       // Pixel nach rechts, ab Kamera (0, 528)
constexpr int kPanUp = 528;          // Pixel nach oben

template <std::size_t N>
void read_words(Bytes rom, std::uint32_t snes, std::uint16_t* out) {
    for (std::size_t i = 0; i < N; ++i) out[i] = le16(rom, file(snes) + 2 * i);
}

}  // namespace

BootData extract_boot(Bytes rom) {
    BootData d;
    d.logo_chr = lzss_decompress(rom, file(0xC70100));
    d.logo_map = lzss_decompress(rom, file(0xC713A0));
    d.presents_chr = lzss_decompress(rom, file(0xC7163B));
    if (d.logo_chr.size() != 0x1800 || d.logo_map.size() != 0x800 || d.presents_chr.size() != 0x1400)
        throw std::runtime_error("Logo-Grafik hat unerwartete Größe");
    for (std::size_t i = 0; i < d.presents_map.size(); ++i) {
        if (file(0xC71B2D) + i >= rom.size()) throw std::out_of_range("read past the end of the ROM");
        d.presents_map[i] = rom[file(0xC71B2D) + i];
    }
    for (std::size_t i = 0; i < d.palette.size(); ++i) d.palette[i] = le16(rom, file(0xC70000) + 2 * i);
    for (std::size_t i = 0; i < d.palette_head.size(); ++i) d.palette_head[i] = le16(rom, file(0xC71633) + 2 * i);
    for (std::size_t i = 0; i < d.wobble1.size(); ++i) {
        d.wobble1[i] = static_cast<std::int16_t>(le16(rom, file(0x80B531) + 2 * i));
        d.wobble2[i] = static_cast<std::int16_t>(le16(rom, file(0x80B551) + 2 * i));
    }

    d.title_room = rom.size() > file(0x938006) ? rom[file(0x938006)] : -1;
    const Room room = read_room(rom, d.title_room);
    const std::size_t head = room_offset(rom, d.title_room);
    for (std::size_t i = 0; i < 4; ++i) d.title_screens[i] = rom[head + 4 + i];
    for (std::size_t r = 0; r < 7; ++r) d.room_palettes[r] = room.cgram[r + 1];
    read_words<4>(rom, 0xC424E4, d.hud_palette.data());
    read_words<4>(rom, 0xC424C4, d.hud_palette.data() + 4);
    read_words<4>(rom, 0xC43EA4, d.hud_palette2.data());
    read_words<4>(rom, 0xC43EAC, d.hud_palette2.data() + 4);
    read_words<15>(rom, 0x90AD72, d.obj_palette_a.data());
    read_words<15>(rom, 0x90AE12, d.obj_palette_b.data());
    d.oam_fill = rom[file(0x808DB2)];
    d.title_map = extract_map_screen(rom, d.title_room);
    auto bytes = [&](std::uint32_t snes, std::size_t n) {
        if (file(snes) + n > rom.size()) throw std::out_of_range("read past the end of the ROM");
        return std::vector<std::uint8_t>(rom.begin() + static_cast<std::ptrdiff_t>(file(snes)),
                                         rom.begin() + static_cast<std::ptrdiff_t>(file(snes) + n));
    };
    d.hud_map = bytes(0xC41FF4, 0xA0);
    d.hud_chr1 = bytes(0xC42054, 0x10);
    d.hud_chr2 = bytes(0xC43D44, 0x160);
    d.blank_fill = rom[file(0x8CAFD9)];
    d.blank_fill2 = rom[file(0x8CAFDB)];
    return d;
}

BootScene::BootScene(const BootData& data) : d_(data), map_(data.title_map) {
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
    // Reihenfolge wie im NMI-Handler $808256-$80838B.
    PpuRegs& r = ppu_.regs;
    writer_.write(r, 0x2100, sh_.inidisp);
    writer_.write_pair(r, 0x2113, sh_.hofs[3]);
    writer_.write_pair(r, 0x2114, sh_.vofs[3]);
    writer_.write_pair(r, 0x2111, sh_.hofs[2]);
    writer_.write_pair(r, 0x2112, sh_.vofs[2]);
    writer_.write_pair(r, 0x210F, sh_.hofs[1]);
    writer_.write_pair(r, 0x2110, sh_.vofs[1]);
    writer_.write_pair(r, 0x210D, sh_.hofs[0]);
    writer_.write_pair(r, 0x210E, sh_.vofs[0]);
    writer_.write(r, 0x2123, sh_.w12sel);
    writer_.write(r, 0x2124, sh_.w34sel);
    writer_.write(r, 0x2125, sh_.wobjsel);
}

void BootScene::logo_registers() {
    // $80B3B0: Mode 1, BG3 vorn, BG1 und BG2 mit 16x16-Kacheln auf derselben Tilemap, BG1 Haupt-, BG2 Nebenbild,
    // Farbmathematik halbe Addition auf BG1, BG2 und Hintergrund.
    PpuRegs& r = ppu_.regs;
    const unsigned seq[][2] = {
        {0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x00}, {0x2109, 0x08}, {0x210B, 0x44}, {0x210C, 0x02},
        {0x2105, 0x79}, {0x212C, 0x05}, {0x212D, 0x02}, {0x212E, 0x00}, {0x212F, 0x00}, {0x2123, 0x00},
        {0x2124, 0x00}, {0x2125, 0x00}, {0x2131, 0x63}, {0x2130, 0x02}};
    for (const auto& s : seq) writer_.write(r, s[0], static_cast<std::uint8_t>(s[1]));
    // Der Code setzt $0122 zweimal auf 0 und lässt $0123/$0124 stehen; nach dem Löschen des WRAM sind alle drei 0.
    sh_.w12sel = 0;
}

void BootScene::vram_copy(unsigned byte_addr, const std::uint8_t* src, std::size_t n) {
    std::copy(src, src + n, ppu_.vram.begin() + byte_addr);
}

void BootScene::logo_upload_presents() {
    vram_copy(0x4000, d_.presents_chr.data(), d_.presents_chr.size());
    // $80B49F: BG3-Tilemap ab Wort $0800 mit $240 Einträgen $2000 (Kachel 0, Priorität) füllen.
    for (unsigned i = 0; i < 0x240; ++i) {
        ppu_.vram[0x1000 + 2 * i] = 0x00;
        ppu_.vram[0x1000 + 2 * i + 1] = 0x20;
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
    // $80B66B: BG1 und BG2 wandern zwei Zeilen pro Bild nach oben und ein Pixel nach links, mit Welle aus zwei Tabellen.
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

void BootScene::title_multiply(std::uint16_t value) {
    // $8CB3C5: der Mode-7-Multiplikator liefert das Füllwort für die BG3-Tilemap (value * 1 über $2134).
    PpuRegs& r = ppu_.regs;
    writer_.write(r, 0x211B, static_cast<std::uint8_t>(value));
    writer_.write(r, 0x211B, static_cast<std::uint8_t>(value >> 8));
    writer_.write(r, 0x211C, 0x01);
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
    title_multiply(0x0FFF);
}

void BootScene::title_palettes(bool second) {
    // Reihenfolge der CGRAM-Übertragungen in der Initialisierung (docs/title.md dort).
    auto& c = ppu_.cgram;
    auto put = [&](std::size_t at, const std::uint16_t* src, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) c[at + i] = src[i] & 0x7FFF;
    };
    if (!second) {
        put(8, d_.hud_palette2.data(), 8);
        put(225, d_.obj_palette_a.data(), 15);
        put(241, d_.obj_palette_b.data(), 15);
        put(193, d_.obj_palette_a.data(), 15);
        put(193, d_.obj_palette_b.data(), 15);
        put(0, d_.hud_palette.data(), 8);
        std::fill(c.begin() + 16, c.end(), std::uint16_t{0});  // $90CBF1: Farben 16-255 aus der Null an $808000
        for (std::size_t r = 0; r < 7; ++r) put(16 * (r + 1), d_.room_palettes[r].data(), 16);  // über $7E61A7
    } else {
        put(225, d_.obj_palette_a.data(), 15);
        put(241, d_.obj_palette_b.data(), 15);
        c[190] = 0;  // $7E6303, nach dem Löschen des WRAM 0
        put(0, d_.hud_palette.data(), 8);
    }
}

void BootScene::title_vram() {
    // Ergebnis des Kartenladers und der Engine-Initialisierung (Bilder 386-505, Zwangsaustastung):
    // HUD-Grafik ($8CAF6F, $8CAFB5), BG3-Tilemap aus dem Puffer $7FC800 ($8CB39C, $700 Byte), Kartengrafik.
    auto& v = ppu_.vram;
    std::copy(map_.bank7f().begin() + 0xC800, map_.bank7f().begin() + 0xC800 + 0x700, v.begin() + 0x1000);
    std::copy(d_.hud_map.begin(), d_.hud_map.end(), v.begin() + 0x1700);
    std::copy(d_.hud_chr1.begin(), d_.hud_chr1.end(), v.begin() + 0x3E80);
    std::copy(d_.hud_chr2.begin(), d_.hud_chr2.end(), v.begin() + 0x3E90);
    std::fill(v.begin() + 0x3FE0, v.begin() + 0x3FF0, d_.blank_fill2);  // DMA mit festem Quellbyte
    std::fill(v.begin() + 0x3FF0, v.begin() + 0x4000, d_.blank_fill);
    map_.upload_graphics(ppu_);
    // $909380 mit der Startkamera (0, 528): Schatten HOFS 0, VOFS 527.
    map_.fill(ppu_, 0, 0, 527);
    map_.start_stream(0, 527);
}

void BootScene::step() {
    const int f = ++frame_;
    if (frame_ > kLastFrame) throw std::logic_error("BootScene: weiter als bisher nachgebaut");

    // Hauptschleife vor der NMI.
    if (f == kBlank) sh_.inidisp = 0x80;
    if (f == kDisplayOn) logo_upload_rest();
    if (f == kLoopFirst) loop_on_ = true;
    const bool iterate = loop_on_;
    if (iterate) logo_iteration_before_nmi();
    // Nach der Schleife ($80B718): $8085D8 wartet ein Bild, setzt $0106 = $8F, wartet; dann $80858C und NMI aus.
    if (loop_end_ > 0 && f == loop_end_ + 2) sh_.inidisp = 0x8F;

    // Titelszene vor der NMI.
    if (f == kTitleOam) std::fill(ppu_.oam.begin(), ppu_.oam.end(), d_.oam_fill);
    if (f == kTitleSetup) {
        title_registers();
        title_palettes(false);
        nmi_on_ = true;
    }
    if (f == kTitleSecond) {
        title_palettes(true);
        title_multiply(0x0FFF);
        title_multiply(0x23FF);
    }
    if (f == kTitleMap) title_vram();
    if (f == kTitleMapBg2) map_.fill(ppu_, 1, 0, 527);
    if (f >= kTitleFadeIn) {
        const int t = f - kTitleFadeIn;  // Bilder seit Beginn
        if (t < 15) sh_.inidisp = static_cast<std::uint8_t>(t + 1);
        cam_x_ = static_cast<std::uint16_t>(std::min(t + 1, kPanRight));
        cam_y_ = static_cast<std::uint16_t>(kPanUp - std::clamp(t + 1 - kPanRight, 0, kPanUp));
        sh_.hofs[0] = sh_.hofs[1] = cam_x_;
        sh_.vofs[0] = sh_.vofs[1] = static_cast<std::uint16_t>(cam_y_ - 1);
        // Ein Takt der Hauptschleife: Kachelanimation, dann Nachladen; die NMI überträgt beides.
        map_.tick_animation(ppu_);
        map_.stream(ppu_, sh_.hofs[0], sh_.vofs[0]);
    }

    if (f == kFirstNmi) nmi_on_ = true;
    if (nmi_on_) nmi_copy();
    if (loop_end_ > 0 && f == loop_end_ + 3) nmi_on_ = false;

    // Austastlücke nach der NMI und Ladezeit in der Zwangsaustastung.
    if (f == kLogoRegisters) logo_registers();
    if (f == kChrLoaded) vram_copy(0x8000, d_.logo_chr.data(), d_.logo_chr.size());
    if (f == kMapLoaded) vram_copy(0x0000, d_.logo_map.data(), d_.logo_map.size());
    if (f == kPresentsLoaded) logo_upload_presents();
    if (iterate) {
        logo_iteration_after_nmi();
        if (!loop_on_) loop_end_ = f;
    }
}

}  // namespace evermore
