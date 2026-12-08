// Tod auf einer Karte (scene/script_map.h): der Ablauf des Game Over ($8EE124, Zustand scene/game_over) und der
// Heilbefehl, mit dem Todesskripte den Jungen am Leben halten. Das Original ruft in jedem Schritt der Blenden und des
// Textsetzers einen Durchlauf der Hauptschleife ohne Läufer und Figuren; hier ist das ein Durchlauf je Bild. Die Zeit,
// die das Original dabei verliert (zwei Bilder je Blendschritt, Hochladen des Lieds), baut die Engine nicht nach.
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "core/bytes.h"
#include "scene/fight.h"
#include "scene/script_map.h"
#include "script/main_loop.h"
#include "script/text_box.h"
#include "sprite/actor_word.h"

namespace evermore {

using script::u16;

namespace {

constexpr std::uint16_t kRunning = 0xFFFF;   // $143E: das Game Over läuft
constexpr std::uint16_t kHudFlags = 0x0B29;  // Bit 0: HUD an
constexpr std::uint16_t kDogNamed = 0x228B;  // Bit 0: der Hund hat einen eigenen Namen
constexpr std::uint16_t kShake = 0x00C3;     // vier Wörter ab $C3 ($909893)
constexpr std::uint16_t kEndFlags = 0x22EA;  // Bit 6 (Flag $496): neues Spiel statt Neustart
constexpr std::uint16_t kRetry = 0x0040;
constexpr std::uint32_t kDogUnnamed = 0xC5071B, kText = 0xC50723;  // "his dog", "Sadly, ... never came back..."
constexpr std::uint16_t kBoyPose = 0x47FA, kDogPose = 0x1449;      // Aktion bzw. Zeiger darauf ($8EE2CD, $8EE2E0)
constexpr std::uint16_t kGameOverSong = 0x17;                      // $8C85E7, $0E4D zählt eins mehr
constexpr std::size_t kNameBytes = script::kDogName - script::kBoyName;

// Fensterstruktur $034D, wie $8EE254-$8EE2A5 sie setzt: Spalte 3, Zeile 4, 26 mal 10 Kacheln, ohne Rahmen, aufgebaut.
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

// Text bis zur 0, die eine Pause (0x80 nn tt) nicht ist.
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

std::string name_at(std::span<const std::uint8_t> memory, std::size_t at) {
    std::string name;
    for (std::size_t i = 0; i + 1 < kNameBytes && memory[at + i] != 0; ++i) name += static_cast<char>(memory[at + i]);
    return name;
}

}  // namespace

// $8CE821 ($95): Figur und Betrag als Ausdrücke, dann $8FC03A: KP dazu bis zum Höchstwert, kein Schaden steht mehr an.
void ScriptMap::install_heal_op() {
    // $AA ($8CEBF0): Statuseffekte von Junge und Hund nehmen ($91B896): alle der Art 2, mit $23C7 nur den Effekt $154.
    // ponytail: ohne das Neurechnen der Werte ($90CDFF); die Engine legt noch keine Statuseffekte an.
    vm_.set_op(0xAA, [](script::Vm& v) {
        constexpr std::uint16_t kNone = 0xFFFF, kFirst = 0x46, kSize = 6, kSlots = 4, kSingle = 0x23C7, kEffect = 0x154;
        const bool one = v.r16(kSingle) != 0;
        if (one) v.w16(kSingle, 0);
        for (const std::uint16_t e : {script::kBoyEntity, script::kDogEntity}) {
            for (unsigned slot = e + kFirst; slot < static_cast<unsigned>(e + kFirst + kSize * kSlots); slot += kSize) {
                const std::uint16_t at = u16(slot);
                const std::uint16_t id = v.r16(at);
                if (id == kNone) continue;
                const std::uint16_t effect = id & 0x7FFF;
                if (one ? effect != kEffect : (v.rom16(0x91AE17u + effect) & 0xFF) != 2) continue;
                v.w16(at, kNone);
                v.w16(u16(at + 2), 0);
                v.w16(u16(at + 4), 0);
                if (one) break;
            }
        }
        return true;
    });
    vm_.set_op(0x95, [this](script::Vm& v) {
        constexpr std::uint16_t kMaxHp = 0x0F, kRamRecords = 0x2000, kFlagsKept = 0xFB87;
        const std::uint16_t e = v.expr();
        const std::uint16_t amount = v.expr();
        const auto field = [e](ActorWord w) { return u16(e + static_cast<unsigned>(w)); };
        const std::uint16_t record = u16(v.r16(field(ActorWord::Stats)) + kMaxHp);
        const std::uint16_t max = record < kRamRecords ? v.r16(record) : v.rom16(0x8E0000u | record);
        const std::uint16_t sum = u16(v.r16(field(ActorWord::Hp)) + amount);
        v.w16(field(ActorWord::Hp), cmp_negative(sum, max) ? sum : max);
        if (e >= script::kBoyEntity) redraw_hp(e);
        v.w16(field(ActorWord::Field76), 0);
        v.w16(field(ActorWord::Flags), v.r16(field(ActorWord::Flags)) & kFlagsKept);
        return true;
    });
}

// $8EE124-$8EE1B3: was läuft, hört auf; Meldungen, Beben und HUD weg, die Musik blendet aus.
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
    if (brightness == 0 || (brightness & script::kForcedBlank)) {  // $8EE12A: ohne Bild gleich neu starten
        over_->phase = GameOver::Phase::Done;
        return;
    }
    vm_.w16(kHudFlags, vm_.r16(kHudFlags) & 0xFFFE);
    script::hold_messages(vm_, *this);  // $8CC8B9, $8CC906
    vm_.w16(0x0B2F, 0);
    vm_.w16(0x0B31, 0);
    vm_.w16(script::kMessageTimer, 0x8000);
    if (text_.open) clear_text();
    for (std::uint16_t a = kShake; a < kShake + 8; a = u16(a + 2)) vm_.w16(a, 0);
    if (!(vm_.mem[kDogNamed] & 1)) {
        const std::vector<std::uint8_t> name = text_at(rom_, kDogUnnamed);
        std::copy(name.begin(), name.end(), vm_.mem.begin() + script::kDogName);
    }
    vm_.mem[script::kVolumeStep] = 0xF8;  // $8EE1B9
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): mit sichtbarem Bild ist die Karte geladen.
    over_out_.emplace(*field_, vm_.mem, read_hud_assets(rom_));
}

// $8EE22C-$8EE2FC: nur BG3 und Sprites, Figuren zurückgesetzt, Fenster, Lied, Junge und Hund liegen, Text.
void ScriptMap::lay_down() {
    out_.layers = {0x14, 0x00, 0x00, 0x00};
    actors_.reset_figures(vm_);
    for (const Field16& f : kWindow) vm_.w16(u16(script::kTextWindows + f.at), f.value);
    text_box();
    vm_.w16(kSong, kGameOverSong + 1);
    send_apu(kSoundKeyOff, 0x8080);
    send_apu(kSoundKeyOffAll, 0);
    vm_.mem[script::kApuCounter] = 3;  // wie nach jedem Hochladen (ScriptMap::music)
    actors_.pose(vm_, script::kBoyEntity, kBoyPose);
    actors_.pose(vm_, script::kDogEntity, vm_.r16(kDogPose));
    play_figure_sounds();
    std::array<std::string, 0x30> names{};
    names[1] = name_at(vm_.mem, script::kBoyName);
    names[2] = name_at(vm_.mem, script::kDogName);
    writer_.emplace(text_.window, font_, text_at(rom_, kText), std::move(names), true);
}

void ScriptMap::game_over_frame() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit over_ gerufen.
    GameOver& over = *over_;
    switch (over.phase) {
        case GameOver::Phase::Dim:
            ++over.step;
            // NOLINTNEXTLINE(bugprone-unchecked-optional-access): mit Bild beim Tod gesetzt, field_ ab dem Laden.
            over_out_->scene(over.scene_light(), *field_, actors_, vm_.mem);
            inner_pass();
            if (over.step < GameOver::kFadeSteps) return;
            lay_down();  // $8EE22C, noch vor dem ersten Durchlauf des Textsetzers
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
            // $8EE3A9: der Text "86": warten auf einen Knopf, dann leert sich das Fenster.
            writer_.emplace(text_.window, font_, std::vector<std::uint8_t>{0x86, 0x00}, std::array<std::string, 0x30>{},
                            true);
            over.phase = GameOver::Phase::Wait;
            return;
        }
        case GameOver::Phase::Dark: {  // $8EE53B: je Bild eine Stufe dunkler, dann abgeschaltet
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
