#include "scene/boot.h"

#include "scene/text_screen_snes.h"
#include "scene/title_script.h"
#include "script/main_loop.h"

#include <algorithm>
#include <stdexcept>
#include "core/format.h"

#include "core/bytes.h"
#include "sprite/actor_snes.h"

namespace evermore {
namespace {

// ROM addresses of the data (Europe)
constexpr std::uint32_t kLogoChr = 0xC70100, kLogoMap = 0xC713A0, kPresentsChr = 0xC7163B;  // LZSS
constexpr std::uint32_t kPresentsMap = 0xC71B2D, kLogoPalette = 0xC70000, kLogoPaletteHead = 0xC71633;
constexpr std::uint32_t kWobble1 = 0x80B531, kWobble2 = 0x80B551;
constexpr std::uint32_t kTitleRoomByte = 0x938006;  // script table header: title scene map
constexpr std::uint32_t kObjPaletteA = 0x90AD72, kObjPaletteB = 0x90AE12;
constexpr std::uint32_t kBlankFill = 0x8CAFD9, kBlankFill2 = 0x8CAFDB;
constexpr std::uint32_t kHudChar3FE = 0xC43E94;  // after the 0x150 bytes at $C4:3D44

// ROM slice from a SNES address; throws at the extraction boundary if the ROM is too short.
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

// Frame numbers that depend on CPU timing rather than data, measured with Mesen2 2.1.1 (Europe ROM, cold boot,
// tools/mesen/title_dump.lua with the slice oracle settings: zeroed RAM, controller on port 1, empty SRAM;
// docs/slice.md): from here, state is at the start of the frame. Randomized RAM shifts the title scene by frames.
constexpr int kFirstNmi = 4;         // first copy of shadow registers (after sound initialization $8C8300)
constexpr int kLogoRegisters = 7;    // $80B3B0 writes the logo registers
constexpr int kBlank = 8;            // INIDISP shadow $80 (forced blank during loading)
constexpr int kChrLoaded = 20;       // $C7:0100 decompressed into VRAM $8000 (decompression starts at frame 8)
constexpr int kMapLoaded = 23;       // $C7:13A0 copied to VRAM $0000
constexpr int kPresentsLoaded = 29;  // $C7:163B after VRAM $4000, BG3 tilemap filled
constexpr int kDisplayOn = 30;       // "PRESENTS" rows, palettes, and shadows ready; screen on
// From code: $80B639 waits 24 frames ($12 = $18), then loop $80B66B runs once per frame.
constexpr int kLoopFirst = kDisplayOn + 0x18;

// Title scene, measured the same way. From map load onward, the start script drives the sequence (script VM).
constexpr int kTitleOam = 386;     // OAM filled with the byte at $808DB2 ($808F26)
constexpr int kTitleSetup = 387;   // registers ($8EE08B, loader $909010), first palettes, NMI enabled again
constexpr int kTitleSecond = 420;  // second pass of engine initialization: palettes, multiplier
constexpr int kTitleScript = 422;  // start script for map 97 through MUSIC (port capture: $1A $2A $2C in frame 422)
constexpr int kTitleFadeIn = 507;  // brightness 1 through 15 and camera movement begin
constexpr int kTitleMap = 506;     // map loader result in VRAM, BG1 tilemap filled ($909380)

// Title scene VRAM (byte addresses) and CGRAM (color indices)
constexpr unsigned kVramLogoChr = 0x8000, kVramLogoMap = 0x0000, kVramPresentsChr = 0x4000;  // Logo
constexpr std::size_t kVramBg3Map = 0x1000;                                                  // BG3 tilemap, word $0800
constexpr std::size_t kVramHudChars = 0x3E90;  // characters $3E9-$3FD (HudAssets), followed by $3FE
constexpr std::size_t kVramBlank2 = 0x3FE0, kVramBlank = 0x3FF0, kVramChrBase = 0x4000;
constexpr std::size_t kVramMaps = 0x1000;                                         // map tilemaps for BG1/BG2
constexpr std::size_t kVramBgChars = 0x8000;                                      // map BG characters from kVramChrBase
constexpr std::size_t kBank7fBg3 = 0xC800;                                        // $7F:C800, BG3 tilemap buffer
constexpr std::size_t kHudRow0 = 24, kHudRow1 = 28, kHudCol0 = 3, kHudCol1 = 31;  // HUD rectangle ($8F87D4)
constexpr std::size_t kCgHud = 0, kCgHud2 = 8, kCgRoom = 16, kCgObjA = 225, kCgObjB = 241, kCgObjShared = 193;
constexpr std::size_t kCgCleared = 190;  // $7E6303 after clearing WRAM

}  // namespace

BootData extract_boot(Bytes rom) {
    BootData d;
    rom_at(rom, kPresentsMap, d.presents_map.size());  // validate length before decompressors read it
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
    // Reset ($808020) initializes registers and fills VRAM and WRAM with the byte at $808000 (0). It does not write
    // CGRAM or OAM; until their first write, the power-on state applies, here 0 as in the oracle.
    reset_registers();
    // Shadow registers after clearing WRAM: $0106 = $8F, VOFS shadows $0110, $0114, $0118, $011C = $00FF ($808175).
    sh_.vofs = {0x00FF, 0x00FF, 0x00FF, 0x00FF};
}

void BootScene::reset_registers() {
    PpuRegs& r = ppu_.regs;
    auto w = [&](unsigned a, std::uint8_t v) { writer_.write(r, a, v); };
    w(0x2100, 0x8F);
    for (unsigned a : {0x2101u, 0x2105u, 0x2106u, 0x2107u, 0x2108u, 0x2109u, 0x210Au, 0x210Bu, 0x210Cu}) w(a, 0);
    for (unsigned a = 0x210D; a <= 0x2114; ++a) {
        const std::uint8_t v = (a & 1) ? 0x00 : 0xFF;  // HOFS 0, VOFS $FF, twice each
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
    // $80B3B0: Mode 1, BG3 in front, BG1 and BG2 use 16x16 tiles on the same tilemap, BG1 main and BG2 sub screen,
    // half-add color math on BG1, BG2, and the background.
    PpuRegs& r = ppu_.regs;
    const unsigned seq[][2] = {{0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x00}, {0x2109, 0x08},
                               {0x210B, 0x44}, {0x210C, 0x02}, {0x2105, 0x79}, {0x212C, 0x05},
                               {0x212D, 0x02}, {0x212E, 0x00}, {0x212F, 0x00}, {0x2123, 0x00},
                               {0x2124, 0x00}, {0x2125, 0x00}, {0x2131, 0x63}, {0x2130, 0x02}};
    for (const auto& s : seq) writer_.write(r, s[0], static_cast<std::uint8_t>(s[1]));
    // The code sets $0122 to 0 twice and leaves $0123/$0124 untouched; after clearing WRAM all three are 0.
    sh_.w12sel = 0;
}

void BootScene::vram_copy(unsigned byte_addr, const std::uint8_t* src, std::size_t n) {
    std::copy(src, src + n, ppu_.vram.begin() + byte_addr);
}

void BootScene::logo_upload_presents() {
    vram_copy(kVramPresentsChr, d_.presents_chr.data(), d_.presents_chr.size());
    // $80B49F: fill BG3 tilemap from word $0800 with $240 entries of $2000 (tile 0, priority).
    for (unsigned i = 0; i < 0x240; ++i) {
        ppu_.vram[kVramBg3Map + 2 * i] = 0x00;
        ppu_.vram[kVramBg3Map + 2 * i + 1] = 0x20;
    }
}

void BootScene::logo_upload_rest() {
    // $80B4B1: write three rows of 16 entries at words $08A0, $08C0, $08E0 (BG3 rows 5 through 7).
    for (unsigned row = 0; row < 3; ++row) vram_copy(0x1140 + row * 0x40, d_.presents_map.data() + row * 0x20, 0x20);
    // $80B4CF, $80B4EA: full palette, then colors 0-3; $80B620: colors 2 and 3 black (fades in "PRESENTS").
    // CGRAM stores 15 bits per color; bit 15 of each written word is discarded.
    for (std::size_t i = 0; i < ppu_.cgram.size(); ++i) ppu_.cgram[i] = d_.palette[i] & 0x7FFF;
    for (std::size_t i = 0; i < d_.palette_head.size(); ++i) ppu_.cgram[i] = d_.palette_head[i] & 0x7FFF;
    ppu_.cgram[2] = ppu_.cgram[3] = 0;
    // $80B5FD: initial scroll shadow values; $80B633: screen on.
    sh_.hofs[0] = 0x0128;
    sh_.vofs[0] = 0xFFBF;
    sh_.hofs[1] = 0x0120;
    sh_.vofs[1] = 0xFFC7;
    sh_.hofs[2] = 0;
    sh_.vofs[2] = 0x000F;
    sh_.inidisp = 0x0F;
    // $80B64A: loop initial values.
    x1_ = sh_.hofs[0];
    y1_ = sh_.vofs[0];
    x2_ = sh_.hofs[1];
    y2_ = sh_.vofs[1];
    wobble_ = 0;
    fade_ = 0xFFF5;
}

void BootScene::logo_iteration_before_nmi() {
    // $80B66B: BG1 and BG2 move up two rows and left one pixel per frame, with a wave from two
    // tables.
    const unsigned i = wobble_ >> 1;  // X is a byte offset in steps of four; table entries are words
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
    // $80B6B9: colors 2 and 3 ("PRESENTS") during VBlank after NMI, counter $0E from -11 to $F1.
    const auto a = static_cast<std::int16_t>(fade_);
    int v = -1;
    if (a < 0x51) {
        fade_ = static_cast<std::uint16_t>(fade_ + 1);
        if (static_cast<std::int16_t>(fade_) >= 0) v = fade_ >> 2;  // fade in
    } else {
        fade_ = static_cast<std::uint16_t>(fade_ + 1);
        if (a < 0xF1) v = ((0xF0 - a) >> 1) >> 2;  // fade out
    }
    if (v >= 0) {
        ppu_.cgram[2] = static_cast<std::uint16_t>(v & 0xFF);
        ppu_.cgram[3] = static_cast<std::uint16_t>((v & 0xFF) >> 1);
    }
    // $80B6FE: end when BG1-VOFS reaches $01BD.
    if (static_cast<std::int16_t>(y1_ - 0x01BD) >= 0) loop_on_ = false;
}

void BootScene::title_registers() {
    PpuRegs& r = ppu_.regs;
    // $8EE08B, forced blank. The 16-bit write to $2100 also reaches $2101.
    const unsigned seq[][2] = {{0x2100, 0x8F}, {0x2101, 0x00}, {0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x04},
                               {0x2109, 0x08}, {0x210B, 0x22}, {0x210C, 0x00}, {0x2105, 0x39}, {0x212C, 0x17},
                               {0x212D, 0x11}, {0x212E, 0x00}, {0x212F, 0x00}, {0x2131, 0x42}, {0x2130, 0x02}};
    for (const auto& s : seq) writer_.write(r, s[0], static_cast<std::uint8_t>(s[1]));
    sh_.vofs[2] = 0xFFFF;
    sh_.hofs[2] = 0;
    // Map loader $909010: disable MOSAIC, then use TM, TS, CGADSUB, CGWSEL from the map header.
    writer_.write(r, 0x2106, 0x00);
    writer_.write(r, 0x212C, d_.title_screens[0]);
    writer_.write(r, 0x212D, d_.title_screens[1]);
    writer_.write(r, 0x2131, d_.title_screens[2]);
    writer_.write(r, 0x2130, d_.title_screens[3]);
    fill_multiply(r, writer_, kMirrorFill);
}

void BootScene::title_palettes(bool second) {
    // Order of CGRAM transfers during initialization (see docs/title.md).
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
        std::fill(c.begin() + kCgRoom, c.end(), std::uint16_t{0});  // $90CBF1: colors 16-255 from the zero at $808000
        for (std::size_t r = 0; r < 7; ++r) put(kCgRoom + 16 * r, d_.room_palettes[r].data(), 16);  // via $7E61A7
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
    // Engine initialization result (frames 386-505, forced blank): HUD graphics ($8CAF6F, $8CAFB5) and
    // BG3 tilemap from buffer $7FC800 ($8CB39C, $700 bytes), which $8CB3C5 fills with $0FFF and the HUD rectangle
    // ($8F87D4: x 3, y 24, 28 x 4) filled with $23FF.
    auto& v = ppu_.vram;
    bg3_.fill();
    for (std::size_t row = kHudRow0; row < kHudRow1; ++row)
        for (std::size_t col = kHudCol0; col < kHudCol1; ++col)
            write_u16(bg3_.map(), kVramBg3Map + 2 * (row * 32 + col), kBg3HoleEntry);
    bg3_.upload(v);
    put_vram(v, kVramPatternTiles, d_.window_base.pattern_tiles);    // BG3 rows 28 and 29
    put_vram(v, kVramPatternTiles2, d_.window_base.pattern_tiles2);  // character $3E8
    std::copy(d_.hud.chars.begin(), d_.hud.chars.end(), v.begin() + kVramHudChars);
    std::copy(d_.hud_char_3fe.begin(), d_.hud_char_3fe.end(), v.begin() + kVramHudChars + d_.hud.chars.size());
    std::fill(v.begin() + kVramBlank2, v.begin() + kVramBlank, d_.blank_fill2);  // DMA with a fixed source byte
    std::fill(v.begin() + kVramBlank, v.begin() + kVramChrBase, d_.blank_fill);
    title_load_map();
}

void BootScene::title_load_script() {
    // Map loader and start script for map 97 in the first main-loop tick (frames 421-506): the script runs
    // until its first YIELD; command $26 sets the camera target to (0, 528). Its MUSIC sends the original into
    // in frame 422 (port capture) and waits in the loader until the song starts; following commands run in frame 505,
    // shortly before the loader finishes. Nothing is visible until then (forced blank, title_load_map).
    field_.emplace(d_.title_room_data);
    title_host_.emplace(*field_, vm_);
    install_title_ops(vm_, *title_host_, sound_);
    actors_.emplace(rom_, *field_);
    actors_->reset(vm_, evermore::span(ppu_.cgram).subspan(ObjPaletteSnes::kFirstColor));
    actors_->install(vm_);
    title_host_->on_color_fade = [this](const script::ScriptHost::ColorFade& f) { actors_->color_fade(vm_, f); };
    std::copy(ppu_.cgram.begin() + ObjPaletteSnes::kFirstColor, ppu_.cgram.end(), obj_pal_.cgram.begin());
    for (std::size_t i = 0; i < rng_seed_.size(); ++i)
        vm_.w16(static_cast<std::uint32_t>(script::kRng + 2 * i), rng_seed_[i]);
    script::init_game_variables(vm_, false);  // as in the oracle: SRAM empty
    script::set_map_bounds(vm_, {0, 0, static_cast<std::uint16_t>(d_.title_room_data.width * 16),
                                 static_cast<std::uint16_t>(d_.title_room_data.height * 16)});
    vm_.mem[script::kBrightness] = sh_.inidisp;
    vm_.w32(script::kTick, 1);
    // The start script $93:E1D4 that loads map 97 still occupies slot $28FC; the map script gets the next one.
    vm_.w16(script::kSlotBase + script::kSlotState, static_cast<std::uint16_t>(script::SlotState::Run));
    vm_.start_map(d_.title_room);
    sound_.music_wait = kTitleMap - 1 - kTitleScript;
    vm_.run_slots();
    sound_.music_wait = 0;
    vm_.w16(script::kSlotBase + script::kSlotState, static_cast<std::uint16_t>(script::SlotState::Free));
}

// step() calls this only after field_ and actors_ (frame 422) and snes_ (frame 506) are ready.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void BootScene::title_load_map() {
    // End of loader: finish the first tick ($8FAF5F through $8C89B7) and update tilemaps after the script camera.
    FieldCarry before;  // bank $7F before the loader: only BG3 buffer $7FC800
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
    // $8EE563: each frame set volume ($28, counter * 16) and brightness to counter, then decrement counter; at 0 or
    // less turn off all voices ($1A, $1C), then $8085D8 disables the screen ($8F) next frame. Starting the fade with
    // Start in frame 2200: $0F, $0E through $01, then $8F; without Start (frame 2624), the same with the screen already
    // disabled: $8F, $8E through $81, then $8F. After the last pass, idle loop $8F97C8 waits for NMI, then $8EE563
    // ($80858C) waits a frame. The next frame begins at 2200, and the first fade step follows (capture with Start in
    // frame 2200: $0E in frame 2205).
    const LeaveFade::Sound sound = leave_->step(sh_.inidisp);
    if (!sound.volume) return;
    // Volume is set two frames before the brightness that displays it (port capture with START in frame 2153: $28 F0 in
    // frame 2155, $1A and $1C in 2169; name entry from 2173, as in the oracle).
    sound_.frame = frame_ - 2 + lost_;
    sound_.send(TitleSound::kVolume, *sound.volume);
    if (!sound.voices_off) return;
    sound_.send(TitleSound::kKeyOffAll, 0);
    sound_.send(TitleSound::kKeyOff, 0x8000);
    sound_.faded_out = true;
}

void BootScene::copy_map_vram() {
    // Map SNES output: BG1/BG2 tilemaps and BG characters; BG3, HUD, and sprites remain.
    std::copy_n(snes_->vram.begin(), kVramMaps, ppu_.vram.begin());
    std::copy_n(snes_->vram.begin() + kVramChrBase, kVramBgChars, ppu_.vram.begin() + kVramChrBase);
}

void BootScene::title_tick(bool first, std::uint16_t pad_new) {
    // One main loop tick ($8EE417); the first frame after loading still displays the loader tick.
    sprites_.begin_frame();  // $808F84 nach dem NMI
    if (!first) {
        PassInput in;
        for (std::size_t i = 0; i < in.rng.size(); ++i)
            in.rng[i] = vm_.r16(static_cast<std::uint32_t>(script::kRng + 2 * i));
        if (rng_source_ && rng_source_(vm_.r32(script::kTick) + 1, in))
            for (std::size_t i = 0; i < in.rng.size(); ++i)
                vm_.w16(static_cast<std::uint32_t>(script::kRng + 2 * i), in.rng[i]);
        // The tick runs one frame before it is displayed (port capture: lightning sound in frame 1635).
        lost_ += in.frames - 1;
        sound_.frame = frame_ - 1 + lost_;
        vm_.tick();
        actors_->tick(vm_, in.frames);  // $8FAF5F
        field_->tick_objects();
        script::step_fade(vm_);
        sound_.tick();
        script::move_camera(vm_);
    }
    if (script::title_exit_flags(vm_)) leave_.emplace(vm_.mem[script::kBrightness]);
    // Start of the next pass ($8EE3FB): Start sets flag $495 there before its scripts run.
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
    // SNES output: NMI transfers tile animation, streaming, and object stamps; write directly to VRAM here.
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
    // Order of one pass in the capture: lightning directly in sprite_compose ($91CA8D, during figure pass),
    // then tile animation uses its budget ($90A288), then the display list ($8FC5B3/$8096BA), then $808FED.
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
    // NMI: sprite characters and OAM (only after finalize), CGRAM queue for palettes and blends.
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
    constexpr int kBlackBeforeTitle = 5;            // capture: map 97 starts five frames after the logo ends
    if (kind_ != Kind::Restart) return;
    // Without a button the logo ends on its own; on power-up the driver loads then, but not here.
    if (!skipped_ && loop_end_ > 0 && frame_ == loop_end_ + 3) frame_ = kTitleOam - kBlackBeforeTitle;
    if (skip_fade_ == 0) {  // $8085D8, then the title
        sh_.inidisp = 0x8F;
        skip_fade_ = -1;
        frame_ = kTitleOam - kBlackBeforeTitle;
        return;
    }
    if (skip_fade_ > 0) {  // $8EE53B: one step darker per frame
        sh_.inidisp = static_cast<std::uint8_t>(skip_fade_--);
        return;
    }
    if (skipped_ || !(pad_new & kSkipButtons) || frame_ < kDisplayOn || (loop_end_ > 0 && !loop_on_)) return;
    skipped_ = true;
    // During the pause, switch off immediately ($80B647); in the loop, fade out first.
    skip_fade_ = loop_on_ ? sh_.inidisp & 0x0F : 0;
    loop_on_ = false;
    loop_end_ = 0;
}

void BootScene::step(std::uint16_t pad_new) {
    restart_logo(pad_new);
    const int f = ++frame_;
    // Sound commands at the original's timing: frame f, plus rng_source and the extra frames the original needed by
    // this point (tests only; the game does not reconstruct frame drops, docs/plan.md).
    sound_.release(f + lost_);
    sound_.frame = f + lost_;

    // Main loop before NMI.
    if (f == kBlank) sh_.inidisp = 0x80;
    if (f == kDisplayOn) logo_upload_rest();
    if (f == kLoopFirst && !skipped_) loop_on_ = true;
    const bool iterate = loop_on_;
    if (iterate) logo_iteration_before_nmi();
    // After the loop ($80B718): $8085D8 waits one frame, sets $0106 = $8F, and waits; then $80858C and disable NMI.
    if (loop_end_ > 0 && f == loop_end_ + 2) sh_.inidisp = 0x8F;

    title_before_nmi(f, pad_new);

    if (f == kFirstNmi) nmi_on_ = true;
    if (nmi_on_) nmi_copy();
    if (loop_end_ > 0 && f == loop_end_ + 3) nmi_on_ = false;

    logo_loads(f);
    if (iterate) {
        logo_iteration_after_nmi();
        if (!loop_on_) loop_end_ = f;
    }
}

void BootScene::title_before_nmi(int f, std::uint16_t pad_new) {
    if (f == kTitleOam) {  // $808E99: OAM shadow, tables, and OAM empty
        sprites_.full_init();
        sprites_.write(ppu_);
        // Sound commands during setup (slice oracle port capture, .local/apu/slice/ports.txt): $16 in frame 386,
        // then $1A and $1C after NMI in frame 387.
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
        fill_multiply(ppu_.regs, writer_, kBg3HoleEntry);
    }
    if (f == kTitleScript) title_load_script();
    if (f == kTitleMap) title_vram();
    if (f >= kTitleFadeIn && !title_done())
        title_tick(f == kTitleFadeIn, pad_new);
    else if (title_done())
        title_exit_fade();
}

// VBlank after NMI and loading time during forced blank.
void BootScene::logo_loads(int f) {
    if (f == kLogoRegisters) logo_registers();
    if (f == kChrLoaded) vram_copy(kVramLogoChr, d_.logo_chr.data(), d_.logo_chr.size());
    if (f == kMapLoaded) vram_copy(kVramLogoMap, d_.logo_map.data(), d_.logo_map.size());
    if (f == kPresentsLoaded) logo_upload_presents();
}

}  // namespace evermore
