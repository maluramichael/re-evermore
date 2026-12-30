#include "script/main_loop.h"

#include <algorithm>
#include <array>

#include "core/bytes.h"

namespace evermore::script {

namespace {
// Eine Achse von $909F46: steht das Ziel näher als ein Schritt, springt die Kamera hin, sonst ein Schritt.
// Die Vergleiche prüfen wie im Original nur das Vorzeichen der 16-Bit-Differenz.
std::uint16_t approach(std::uint16_t from, std::uint16_t target, std::uint16_t step) {
    const std::uint16_t d = u16(target - from);
    if (d == 0) return target;
    if (!(d & 0x8000)) return (u16(d - 1 - step) & 0x8000) ? target : u16(from + step);
    return (u16(u16(~d) - step) & 0x8000) ? target : u16(from - step);
}

std::uint16_t clamp_view(std::uint16_t pos, std::uint16_t shake, std::uint16_t max) {
    std::uint16_t v = u16(pos + shake);
    if (v & 0x8000) v = 0;
    if (!(u16(v - max) & 0x8000)) v = max;
    return v;
}
}  // namespace

void move_camera(Vm& vm) {
    const std::uint16_t old_x = vm.r16(kCamX), old_y = vm.r16(kCamY);
    if (vm.r16(kCamTargetX) & 0x8000) return;
    const std::uint16_t speed = vm.r16(kCamSpeed);
    std::uint16_t step = speed >> 4;
    std::uint16_t frac = u16((speed & 0x0F) + vm.r16(kCamFraction));
    if (frac & 0xFFF0) {
        ++step;
        frac &= 0x0F;
    }
    vm.w16(kCamFraction, frac);
    const std::uint16_t x = approach(old_x, vm.r16(kCamTargetX), step);
    const std::uint16_t y = approach(old_y, vm.r16(kCamTargetY), step);
    vm.w16(kCamX, x);
    vm.w16(kCamY, y);
    vm.w16(kScrollX, clamp_view(x, vm.r16(kShakeX), vm.r16(kScrollMaxX)));
    vm.w16(kScrollY, clamp_view(y, vm.r16(kShakeY), vm.r16(kScrollMaxY)));
    // $2401-$2407: Ränder des Ausschnitts für Figuren und Auslöser
    vm.w16(kCamView, x);
    vm.w16(kCamView + 2u, u16(x + 0x100));
    vm.w16(kCamView + 4u, y);
    vm.w16(kCamView + 6u, u16(y + 0xE0));
}

void shake_camera(Vm& vm, bool carry) {
    if (vm.r16(kShakeOn) == 0) return;
    const std::uint16_t r = vm.rand(carry);
    // Multiplikation 8 x 8 Bit ($4202/$4203), oberes Byte des Produkts.
    const auto offset = [&vm](std::uint8_t random, std::uint16_t amount_at) {
        const std::uint8_t amount = vm.mem[amount_at];
        const unsigned product = random * static_cast<std::uint8_t>(amount * 2 + 1);
        return u16((product >> 8) - vm.r16(amount_at));
    };
    vm.w16(kShakeX, offset(static_cast<std::uint8_t>(r), kShakeAmount));
    vm.w16(kShakeY, offset(vm.mem[kRng + 1u], u16(kShakeAmount + 2)));
}

void set_map_bounds(Vm& vm, const MapBounds& b) {
    vm.w16(kMapBounds, b.left);
    vm.w16(kMapBounds + 2u, b.top);
    vm.w16(kMapBounds + 4u, b.right);
    vm.w16(kMapBounds + 6u, b.bottom);
    // Im Abzug von Karte 97 (Bild 1600) gilt $08F6 = rechts - 256 und $08F8 = unten - 224.
    vm.w16(kScrollMaxX, u16(b.right - 0x100));
    vm.w16(kScrollMaxY, u16(b.bottom - 0xE0));
}

void place_camera(Vm& vm) {
    // $9094B0: mit negativem $242B steht die gesteuerte Figur ($0F44) in der Mitte, sonst das Ziel; beides begrenzt auf
    // die Kartenränder.
    std::uint16_t want_x = vm.r16(kCamTargetX), want_y = vm.r16(kCamTargetY);
    if (want_x & 0x8000) {
        const std::uint16_t figure = vm.r16(kPlayer);
        if (figure == 0) return;  // ohne Figur (Titel) bliebe im Original zufälliger Speicher
        want_x = u16(vm.r16(figure + kEntityX) - 0x80);
        want_y = u16(vm.r16(figure + kEntityY) - 0x70);
    }
    const auto fit = [&](std::uint16_t pos, std::uint16_t lo, std::uint16_t hi, std::uint16_t size) {
        if (u16(pos - lo) & 0x8000) return lo;
        if (!(u16(pos + size - hi) & 0x8000)) return u16(hi - size);
        return pos;
    };
    const std::uint16_t x = fit(want_x, vm.r16(kMapBounds), vm.r16(kMapBounds + 4u), 0x100);
    const std::uint16_t y = fit(want_y, vm.r16(kMapBounds + 2u), vm.r16(kMapBounds + 6u), 0xE0);
    vm.w16(kCamX, x);
    vm.w16(kScrollX, x);
    vm.w16(kCamY, y);
    vm.w16(kScrollY, y);
}

void poll_start(Vm& vm, bool start_pressed) {
    constexpr std::uint16_t kFlagStartArmed = 0x493, kFlagStart = 0x495;
    const auto bit = [&](std::uint16_t f) -> std::uint8_t& { return vm.mem[kVarsA + (f >> 3)]; };
    const auto mask = [](std::uint16_t f) { return static_cast<std::uint8_t>(1u << (f & 7)); };
    if (start_pressed && (bit(kFlagStartArmed) & mask(kFlagStartArmed))) bit(kFlagStart) |= mask(kFlagStart);
}

bool title_exit_flags(const Vm& vm) {
    constexpr std::uint8_t kFlags493to495 = 0x38;  // $22EA Bits 3-5
    return (vm.mem[kVarsA + (0x493 >> 3)] & kFlags493to495) == kFlags493to495;
}

bool demo_running(const Vm& vm) {
    return (vm.mem[kVarsA + (kDemoFlag >> 3)] & (1u << (kDemoFlag & 7))) != 0;
}

void init_game_variables(Vm& vm, bool save_present) {
    constexpr std::uint16_t kFlagNoSave = 0x492;
    constexpr std::uint16_t kVar2DD = kVarsA + 0x2DD;
    if (!save_present) vm.mem[kVarsA + (kFlagNoSave >> 3)] |= 1u << (kFlagNoSave & 7);
    vm.w16(kVar2DD, 1);
    // Tastenbelegung: im Orakel ab Prüfpunkt 6 gesetzt (Titelkarte laden, Bilder 298-507; Schreibzugriffe nicht über
    // $7E oder $00 beobachtet, die Routine $CD:9EFA setzt sie im Menü "Control Prefs", der Start ist nicht verfolgt).
    vm.w16(kRunButton, kRunButtonDefault);
    vm.w16(kAttackButton, kAttackButtonDefault);
}

void new_game(Vm& vm) {
    constexpr std::uint16_t kFlags = 0x22E9;
    constexpr std::uint16_t kVarsSize = 0x301;  // DMA $808D4C
    constexpr std::uint16_t kVar2DD = kVarsA + 0x2DD;
    const std::uint8_t keep[3] = {static_cast<std::uint8_t>(vm.mem[kFlags] & 0x20),
                                  static_cast<std::uint8_t>(vm.mem[kFlags + 1u] & 0x04),
                                  static_cast<std::uint8_t>(vm.mem[kFlags + 2u] & 0x06)};
    std::fill_n(vm.mem.begin() + kVarsA, kVarsSize, std::uint8_t{0});
    vm.reset_list();
    for (unsigned i = 0; i < 3; ++i) vm.mem[kFlags + i] |= keep[i];
    vm.w16(kVar2DD, 1);
}

void count_pass(evermore::span<std::uint8_t> memory) {
    write_u32(memory, kTick, peek_u32(memory, kTick) + 1);
}

void clear_map_variables(Vm& vm) {
    constexpr std::uint16_t kSize = 0xC8;  // DMA $808D81
    std::fill_n(vm.mem.begin() + kVarsB, kSize, std::uint8_t{0});
}

void step_fade(Vm& vm) {
    if (vm.mem[kFadeMax] < vm.mem[kFadeRequest]) vm.mem[kFadeRequest] = vm.mem[kFadeMax];
    if ((vm.mem[kBrightness] & 0x80) || !(vm.r16(kFadeRequest) & 0x8000)) return;
    const std::uint8_t goal = vm.mem[kFadeRequest];
    std::uint8_t& b = vm.mem[kBrightness];
    if (goal != b) b = static_cast<std::uint8_t>(static_cast<std::int8_t>(goal - b) > 0 ? b + 1 : b - 1);
    if (goal == b) vm.w16(kFadeRequest, 0);
}

}  // namespace evermore::script
