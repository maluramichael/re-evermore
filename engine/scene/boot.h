#pragma once
// Power-on through the title screen as a scene (slice 1, steps S1 and S2, docs/plan.md).
//
// The scene builds PpuState frame by frame as the game does from power-on (cold boot, no input)
// builds: the same register writes in the same order, the same VRAM and CGRAM contents, the same
// tick. No ROM code runs: graphics, palettes, tilemaps, and tables come from the ROM through extract_boot(); behavior
// is reconstructed from game code (address references: secret-of-evermore-re/docs/title.md).
//
// Frame number F as in the oracle: Mesen2 ppu.frameCount at frame start; the first frame after power-on is F = 1.
// The Europe ROM runs at 50 Hz (PAL); all frame numbers are PAL frames. state() is the state at the start of frame F.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/leave_fade.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"
#include "scene/title_script.h"
#include "scene/title_script_actors.h"
#include "script/vm.h"
#include "sprite/obj_palette_snes.h"
#include "sprite/sprite_snes.h"
#include "world/room.h"

namespace evermore {

// Squaresoft logo data ($80B5B6), read from the ROM once.
struct BootData {
    std::vector<std::uint8_t> logo_chr;                 // $C7:0100, LZSS, 0x1800 bytes, 4bpp for BG1/BG2 -> VRAM $8000
    std::vector<std::uint8_t> logo_map;                 // $C7:13A0, LZSS, 0x800 bytes, BG1/BG2 tilemap -> VRAM $0000
    std::vector<std::uint8_t> presents_chr;             // $C7:163B, LZSS, 0x1400 bytes, 2bpp for BG3 -> VRAM $4000
    std::array<std::uint8_t, 0x60> presents_map{};      // $C7:1B2D, three tilemap rows of 16 entries ("PRESENTS")
    std::array<std::uint16_t, 256> palette{};           // $C7:0000, full CGRAM
    std::array<std::uint16_t, 4> palette_head{};        // $C7:1633, colors 0-3
    std::array<std::int16_t, 32> wobble1{}, wobble2{};  // $80B531, $80B551: logo loop wave tables

    // Title scene: map 97 through the normal map loader, plus engine HUD and sprite palettes.
    int title_room = 0;                           // $938006 (script table header), 97
    std::array<std::uint8_t, 4> title_screens{};  // map header bytes 4-7: TM, TS, CGADSUB, CGWSEL ($90901E)
    std::array<std::array<std::uint16_t, 16>, 7> room_palettes{};  // map BG palettes 1-7 ($9D:C323 + 32 * family)
    WindowBaseData window_base;                                    // window pattern 0 ($C4:1FF4, $C4:2054), colors 0-7
    HudAssets hud;                                  // $C4:3D44 characters $3E9-$3FD, $C4:3EA4 colors 8-15
    std::array<std::uint16_t, 15> obj_palette_a{};  // $90:AD72: colors 1-15 of one sprite row
    std::array<std::uint16_t, 15> obj_palette_b{};  // $90:AE12
    Room title_room_data;                           // map 97
    std::vector<std::uint8_t> hud_char_3fe;  // $C4:3E94, 16 bytes: character $3FE (also loaded by the title scene)
    std::uint8_t blank_fill = 0, blank_fill2 = 0;  // bytes at $8CAFD9/$8CAFDB: VRAM $3FF0 and $3FE0 (16 bytes)
};

// Read data from the headerless Europe ROM. Throws if the ROM is too short or invalid.
BootData extract_boot(Bytes rom);

class BootScene {
public:
    // rom: for the title scene's script VM (start script for map 97) and figures. rng_seed: random state $0133-$0139
    // when the title scene starts (frame 506). On real hardware it depends on PPU counters and the open bus at
    // power-on ($8081A1); the default is the oracle state (Mesen2, zeroed RAM).
    static constexpr std::array<std::uint16_t, 4> kOracleRngSeed = {0x75FA, 0xEF97, 0xB9C8, 0xB6CD};
    // Restart: restart after Game Over ($8084C9, boot type 1): B, Y, Select, Start, A, X, L, or R exits the logo
    // ($80B5B1), then the title follows immediately (the driver is not uploaded again).
    enum class Kind : std::uint8_t { PowerOn, Restart };
    BootScene(const BootData& data, Bytes rom, std::array<std::uint16_t, 4> rng_seed = kOracleRngSeed,
              Kind kind = Kind::PowerOn);
    // Script VM handlers point to this scene: do not copy or move it.
    BootScene(const BootScene&) = delete;
    BootScene& operator=(const BootScene&) = delete;

    int frame() const { return frame_; }
    const PpuState& state() const { return ppu_; }
    // Advance one frame: run what the game does between the start of frame F and F + 1 (NMI copies shadow registers,
    // then the main loop runs during VBlank).
    // pad_new: buttons newly pressed this frame, such as $0104 (Start = kPadStart). The title scene checks Start
    // once its script sets flag $493 (from map load onward).
    void step(std::uint16_t pad_new = 0);
    static constexpr std::uint16_t kPadStart = 0x1000;
    // The map loop has left the title scene ($8EE518: after one pass with flags $493, $494, and $495); then $8EE563
    // fades out one step per frame and disables the screen.
    bool title_done() const { return leave_.has_value(); }
    // Fade complete, screen disabled ($8F). title_exit() selects what follows: with Start, load name entry next frame
    // (NameEntryScene with state() as its initial state, checked against name/oracle_boy at frames 2172/2173); without
    // Start, reload the starting map and play the demo (map 49, then 24, 10, 25 ...; frame 2665 with script $93:E1D4),
    // which is no longer part of the title scene.
    bool title_faded() const { return leave_ && leave_->done(); }
    enum class TitleExit : std::uint8_t { None, Start, Attract };
    TitleExit title_exit() const {
        if (!title_faded()) return TitleExit::None;
        return start_taken_ ? TitleExit::Start : TitleExit::Attract;
    }
    // Sound: all commands sent to the sound driver through the current frame (out, each paired with its frame at the
    // original timing: setup 386/387, loader 422/505, ticks in the preceding frame, fade two frames before brightness;
    // no frame drops unless rng_source supplies them), volume, and song; music is off after the fade (faded_out).
    const TitleSound& sound() const { return sound_; }
    // Handoff to the next map (bank $7F, title scene streaming buffer).
    FieldCarry carry() const { return snes_ ? snes_->carry() : FieldCarry{}; }
    // Title scene map (state with palette buffer $7E6187), nullptr before loading; handed to the next scene.
    const Field* title_field() const { return field_ ? &*field_ : nullptr; }
    // Title scene game state (script variables, camera, brightness, figures) in VM memory.
    const script::Vm& script() const { return vm_; }
    // What one original pass consumes from CPU time: random state ($0133-$0139), which the game also draws in idle loop
    // $8F97C8 as often as the frame's remaining time allows (one to four times), and frames since the previous pass
    // ($0100, more than 1 under load from the lightning onward). Neither can be predicted without a CPU timing model;
    // the scene does not draw in the idle loop and needs one frame per tick.
    // Before each tick, the caller may set both (tick like $0B19 after incrementing; true = use the supplied values),
    // as the tests do with the oracle state.
    struct PassInput {
        std::array<std::uint16_t, 4> rng{};
        int frames = 1;
    };
    using RngSource = std::function<bool(std::uint32_t tick, PassInput& in)>;
    void set_rng_source(RngSource source) { rng_source_ = std::move(source); }
    // Figure SNES output (OAM shadow, slot lists) for tests.
    const SpriteSnes& sprites() const { return sprites_; }
    // CGRAM uploads sent by NMI at the end of the last step(), in order.
    const std::vector<ObjColorUpload>& color_uploads() const { return color_uploads_; }
    // Title scene figures and lightning (from map load onward), for tests.
    const TitleActors* title_actors() const { return actors_ ? &*actors_ : nullptr; }

    // How far the scene reconstructs the original (tests/test_title.cpp, tick by tick against nmi.txt): registers,
    // VRAM, CGRAM and OAM each frame through kLastFrame (no input; loading frames 387-506 only compare registers during
    // forced blank, and skip VRAM in frames where NMI interrupted a tick). Afterward (last tick $809 with HUD from
    // UPD_LAYERS, transition to demo) left open. With Start, through the disabled screen. kSliceChecked: individual
    // slice oracle checkpoints through this frame (afterward the original loses ticks).
    static constexpr int kLastFrame = 2616;
    static constexpr int kSliceChecked = 1635;

private:
    void reset_registers();
    // Restart: button press in the logo and transition from logo end to title setup.
    void restart_logo(std::uint16_t pad_new);
    // Frame f of the title scene before NMI.
    void title_before_nmi(int f, std::uint16_t pad_new);
    void logo_loads(int f);
    void nmi_copy();
    void logo_registers();
    void logo_upload_presents();
    void logo_upload_rest();
    void logo_iteration_before_nmi();
    void logo_iteration_after_nmi();
    void vram_copy(unsigned byte_addr, const std::uint8_t* src, std::size_t n);
    void title_registers();
    void put_window_palettes();
    void title_palettes(bool second);
    void title_vram();
    void title_load_script();
    void title_load_map();
    void title_tick(bool first, std::uint16_t pad_new);
    void title_exit_fade();
    void copy_map_vram();
    void title_sprites(int tile_changes);
    void title_sprites_nmi();

    const BootData& d_;
    Bytes rom_;
    PpuState ppu_;
    PpuRegWriter writer_;
    TilemapMirror bg3_;  // $7F:C800, BG3 tilemap from engine initialization
    NmiShadows sh_;      // shadow registers in WRAM ($0106, $010E-$011D, $0122-$0124)
    Kind kind_ = Kind::PowerOn;
    int skip_fade_ = -1;  // steps until screen-off after a button press in the logo ($80B708), -1 = none
    bool skipped_ = false;
    int frame_ = 1;
    int lost_ = 0;  // extra frames the original needed (PassInput::frames, only with rng_source)
    bool nmi_on_ = false;
    // State of logo loop $80B66B (direct page $02-$0E).
    std::uint16_t x1_ = 0, y1_ = 0, x2_ = 0, y2_ = 0, wobble_ = 0, fade_ = 0;
    bool loop_on_ = false;
    int loop_end_ = 0;  // last frame of the loop
    // Title scene: script, map state, and SNES output, from map 97 load onward.
    script::Vm vm_;
    std::optional<Field> field_;
    std::optional<FieldSnes> snes_;
    std::optional<TitleHost> title_host_;  // script command host, points to field_
    TitleSound sound_;
    std::array<std::uint16_t, 4> rng_seed_;
    RngSource rng_source_;
    SpriteSnes sprites_;
    ObjPaletteSnes obj_pal_;
    std::optional<TitleActors> actors_;
    std::vector<ObjColorUpload> color_uploads_;
    bool start_taken_ = false;        // flag $495 came from Start ($8EE3FB), not the script
    std::optional<LeaveFade> leave_;  // the map loop has been left
};

}  // namespace evermore
