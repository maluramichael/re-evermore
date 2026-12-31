// Death on a map (scene/script_map.h): the Game Over sequence ($8EE124, state in scene/game_over) and the heal
// command that death scripts use to keep the boy alive. In the original, every fade and text writer step runs a
// main loop pass without the script runner or actors. Here it runs one pass per frame. The engine omits the
// original's lost time (two frames per fade step and the song upload).
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "core/bytes.h"
#include "scene/fight.h"
#include "scene/party.h"
#include "scene/script_map.h"
#include "script/main_loop.h"
#include "script/text_box.h"
#include "sprite/actor_word.h"

namespace evermore {

using script::u16;

namespace {
// First words of the 16 slots for active effects and projectiles, nine of $40 and seven of $76 bytes.
constexpr std::uint16_t kEffectSlots[] = {0x3378, 0x33B8, 0x33F8, 0x3438, 0x3478, 0x34B8, 0x34F8, 0x3538,
                                          0x3578, 0x35EE, 0x3664, 0x36DA, 0x3750, 0x37C6, 0x383C, 0x38B2};

constexpr std::uint16_t kRunning = 0xFFFF;   // $143E: Game Over in progress
constexpr std::uint16_t kHudFlags = 0x0B29;  // Bit 0: HUD enabled
constexpr std::uint16_t kDogNamed = 0x228B;  // Bit 0: the dog has a name of its own
constexpr std::uint16_t kShake = 0x00C3;     // Four words starting at $C3 ($909893)
constexpr std::uint16_t kEndFlags = 0x22EA;  // Bit 6 (flag $496): new game instead of retry
constexpr std::uint16_t kRetry = 0x0040;
constexpr std::uint32_t kDogUnnamed = 0xC5071B, kText = 0xC50723;  // "his dog", "Sadly, ... never came back..."
constexpr std::uint16_t kBoyPose = 0x47FA, kDogPose = 0x1449;      // Action and its pointer ($8EE2CD, $8EE2E0)
constexpr std::uint16_t kGameOverSong = 0x17;                      // $8C85E7, $0E4D counts one higher

// Window structure $034D as set by $8EE254-$8EE2A5: column 3, row 4, 26 by 10 tiles, unframed and open.
struct Field16 {
    std::uint16_t at, value;
};
constexpr std::array<Field16, 17> kWindow = {{{script::kTextCol, 3},
                                              {script::kTextRow, 4},
                                              {script::kTextWidth, 26},
                                              {script::kTextHeight, 10},
                                              {script::kTextPixelHeight, 80},
                                              {0x24, 0},
                                              {script::kTextAttr, 0},
                                              {script::kTextPattern, 0x1F64},
                                              {script::kTextState, 3},
                                              {script::kTextSpacing, 1},
                                              {script::kTextGap, 0},
                                              {script::kTextSpace, 4},
                                              {script::kTextTop, 4},
                                              {script::kTextMargin, 4},
                                              {script::kTextX, 4},
                                              {script::kTextY, 4},
                                              {script::kTextFlags, 0}}};

// Read text up to the first 0 outside a pause (0x80 nn tt).
std::vector<std::uint8_t> text_at(Bytes rom, std::uint32_t address) {
    std::vector<std::uint8_t> out;
    std::size_t at = hirom_to_file(address);
    while (out.size() < 256) {
        const std::uint8_t b = read_u8(rom, at++);
        out.push_back(b);
        if (b == 0) break;
        if (b == 0x80) {
            out.push_back(read_u8(rom, at++));
            out.push_back(read_u8(rom, at++));
        }
    }
    return out;
}

}  // namespace

// $8CE821 ($95): actor and amount are expressions. Then $8FC03A adds HP up to the maximum and clears pending
// damage.
void ScriptMap::install_heal_op() {
    // $AA ($8CEBF0): remove status effects from the boy and dog ($91B896). Remove all of type 2, or only effect
    // $154 with $23C7.
    vm_.set_op(0xAA, [](script::Vm& v) {
        constexpr std::uint16_t kSingle = 0x23C7;
        const bool one = v.r16(kSingle) != 0;
        if (one) v.w16(kSingle, 0);
        for (const std::uint16_t e : {script::kBoyEntity, script::kDogEntity}) remove_status_effects(v, e, one);
        return true;
    });
    vm_.set_op(0x95, [this](script::Vm& v) {
        const std::uint16_t e = v.expr();
        heal_figure(v, e, v.expr());
        if (e >= script::kBoyEntity) redraw_hp(e);
        return true;
    });
}

// $8EE124-$8EE1B3: stop active effects, clear messages, shaking and HUD, and fade out the music.
void ScriptMap::start_game_over() {
    vm_.w16(kGameOverRequest, kRunning);
    writer_.reset();
    button_wait_.reset();
    choosing_.reset();
    script_page_ = false;
    closing_.reset();
    opening_.reset();
    waits_.clear();
    pass_rest_ = nullptr;
    pause_left_ = 0;
    clear_waits_ = 0;
    nmi_ = true;
    over_.emplace();
    const std::uint8_t brightness = vm_.mem[script::kBrightness];
    if (brightness == 0 || (brightness & script::kForcedBlank)) {  // $8EE12A: restart immediately with the screen blank
        over_->phase = GameOver::Phase::Done;
        return;
    }
    for (const std::uint16_t slot : kEffectSlots) vm_.w16(slot, 0);  // $8EE13A
    vm_.w16(kHudFlags, vm_.r16(kHudFlags) & 0xFFFE);
    script::hold_messages(vm_, *this);  // $8CC8B9, $8CC906
    vm_.w16(0x0B2F, 0);
    vm_.w16(0x0B31, 0);
    vm_.w16(script::kMessageTimer, 0x8000);
    if (text_.main.open) clear_text();
    for (std::uint16_t a = kShake; a < kShake + 8; a = u16(a + 2)) vm_.w16(a, 0);
    if (!(vm_.mem[kDogNamed] & 1)) {
        const std::vector<std::uint8_t> name = text_at(rom_, kDogUnnamed);
        std::copy(name.begin(), name.end(), vm_.mem.begin() + script::kDogName);
    }
    vm_.mem[script::kVolumeStep] = 0xF8;  // $8EE1B9
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a visible screen means the map is loaded.
    over_out_.emplace(*field_, vm_.mem, read_hud_assets(rom_));
}

// $8EE22C-$8EE2FC: show BG3 and sprites only, reset actors, set up window and song, lay down the boy and dog, then
// write text.
void ScriptMap::lay_down() {
    out_.layers = {0x14, 0x00, 0x00, 0x00};
    actors_.reset_figures(vm_);
    for (const Field16& f : kWindow) vm_.w16(u16(script::kTextWindows + f.at), f.value);
    text_box();
    send_apu(kSoundKeyOff, 0x8080);
    send_apu(kSoundKeyOffAll, 0);
    vm_.w16(kSong, kGameOverSong + 1);
    vm_.mem[script::kApuCounter] = 3;  // As after every upload (ScriptMap::music)
    actors_.pose(vm_, script::kBoyEntity, kBoyPose);
    actors_.pose(vm_, script::kDogEntity, vm_.r16(kDogPose));
    play_figure_sounds();
    writer_.emplace(text_.main.content, font_, text_at(rom_, kText), script::character_names(vm_.mem), true);
}

void ScriptMap::game_over_frame() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): only called with over_ set.
    GameOver& over = *over_;
    switch (over.phase) {
        case GameOver::Phase::Dim:
            ++over.step;
            // NOLINTNEXTLINE(bugprone-unchecked-optional-access): set on a visible death, with field_ set by
            // loading.
            over_out_->scene(over.scene_light(), *field_, actors_, vm_.mem);
            inner_pass();
            if (over.step < GameOver::kFadeSteps) return;
            lay_down();  // $8EE22C, before the first pass of the text writer
            over.phase = GameOver::Phase::Text;
            return;
        case GameOver::Phase::Text:
        case GameOver::Phase::Wait: {
            const TextStep step = advance_text();
            if (step == TextStep::Pass) return inner_pass();
            if (step == TextStep::Wait) return;
            writer_.reset();
            if (over.phase == GameOver::Phase::Text) {
                over.phase = GameOver::Phase::Hide;
                over.step = 0;
            } else {
                over.phase = GameOver::Phase::Dark;
                over.step = vm_.mem[script::kBrightness] & 0x0F;
            }
            return;
        }
        case GameOver::Phase::Hide: {
            ++over.step;
            std::array<std::uint16_t, 8> hud{};
            // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
            over_out_->party(over.party_light(), actors_, vm_.mem, hud);
            out_.set_hud_colors(hud);
            inner_pass();
            if (over.step < GameOver::kFadeSteps) return;
            // $8EE3A9: text "86" waits for a button, then clears the window.
            writer_.emplace(text_.main.content, font_, std::vector<std::uint8_t>{0x86, 0x00},
                            std::array<std::string, 0x30>{}, true);
            over.phase = GameOver::Phase::Wait;
            return;
        }
        case GameOver::Phase::Dark: {  // $8EE53B: darken one step per frame, then disable the display
            std::uint8_t& brightness = vm_.mem[script::kBrightness];
            if (over.step > 0) {
                brightness = static_cast<std::uint8_t>((brightness & script::kForcedBlank) | over.step);
                --over.step;
                return;
            }
            brightness = 0x8F;
            over.end = (vm_.mem[kEndFlags] & kRetry) ? GameOver::End::NewGame : GameOver::End::Title;
            over.phase = GameOver::Phase::Done;
            return;
        }
        case GameOver::Phase::Done:
            return;
    }
}

}  // namespace evermore
