#include "debug/debug_keys.h"

#include "platform/os.h"

#include <algorithm>

namespace evermore::debug {
namespace {

struct LayerKey {
    int vk;
    std::uint8_t layer;
};
constexpr LayerKey kLayerKeys[] = {
    {VK_F2, kLayerBg1},
    {VK_F3, kLayerBg2},
    {VK_F4, kLayerBg3},
    {VK_F6, kLayerObj},
};

// Alle Tasten mit Flanke, in jedem Modus gemessen (Kopfkommentar in debug_keys.h).
constexpr int kEdgeKeys[] = {
    VK_F1,        'P',   VK_F2,   VK_F3,     VK_F4, VK_F5,     VK_F6,  VK_F8,       VK_F9,         VK_F10,
    VK_ESCAPE,    VK_UP, VK_DOWN, VK_RETURN, 'S',   VK_DELETE, VK_ADD, VK_SUBTRACT, VK_OEM_PERIOD, VK_OEM_PLUS,
    VK_OEM_MINUS, '1',   '2',     '3',       '4',   '5',       '6',    '7',         '8',           '9',
};

int digit_slot(const std::array<bool, 256>& e) {
    for (int s = 1; s <= kDevSlots; ++s)
        if (e['0' + s]) return s;
    return 0;
}

}  // namespace

int faster(int speed) {
    const auto it = std::upper_bound(kSpeeds.begin(), kSpeeds.end(), speed);
    return it == kSpeeds.end() ? kSpeeds.back() : *it;
}

int slower(int speed) {
    const auto it = std::lower_bound(kSpeeds.begin(), kSpeeds.end(), speed);
    return it == kSpeeds.begin() ? kSpeeds.front() : *(it - 1);
}

bool DebugInput::pressed(const KeyDown& down, int vk) {
    const bool now = down(vk);
    bool& before = prev_[static_cast<std::size_t>(vk & 0xFF)];
    const bool edge = now && !before;
    before = now;
    return edge;
}

DebugActions DebugInput::update(const KeyDown& down, DebugState& state) {
    Edges e{};
    for (const int vk : kEdgeKeys) e[static_cast<std::size_t>(vk)] = pressed(down, vk);
    // Eine eigene Menütaste außerhalb der Liste: ihre Flanke je Durchlauf genau einmal messen.
    if (std::find(std::begin(kEdgeKeys), std::end(kEdgeKeys), menu_key_) == std::end(kEdgeKeys))
        e[static_cast<std::size_t>(menu_key_)] = pressed(down, menu_key_);
    DebugActions a;
    // The menu key is only the menu key, also when it sits on F5, F9 or another key with a job: from here on as Esc.
    if (!state.loading && e[static_cast<std::size_t>(menu_key_)]) {
        e[static_cast<std::size_t>(menu_key_)] = false;
        e[VK_ESCAPE] = true;
    }
    if (state.loading) {
        a.cancel = e[VK_ESCAPE];
    } else if (state.menu) {
        menu_keys(e, state, a);
    } else {
        play_keys(e, down, state, a);
    }
    return a;
}

void DebugInput::play_keys(const Edges& e, const KeyDown& down, DebugState& state, DebugActions& a) {
    if (e[VK_F1]) state.overlay = !state.overlay;
    if (e['P']) state.paused = !state.paused;
    for (const LayerKey& k : kLayerKeys)
        if (e[static_cast<std::size_t>(k.vk)]) state.hidden_layers ^= k.layer;
    if (const int s = digit_slot(e)) state.slot = s;
    if (e[VK_OEM_PLUS] || e[VK_ADD]) state.speed = faster(state.speed);
    if (e[VK_OEM_MINUS] || e[VK_SUBTRACT]) state.speed = slower(state.speed);
    a.step = e[VK_OEM_PERIOD];
    a.save = e[VK_F5];
    a.load = e[VK_F9];
    a.restart = e[VK_F8];
    if (e[VK_ESCAPE]) state.menu = true;
    // Alt+Tab-Falle (HANDBUCH.md Abschnitt 9): solange Alt unten ist, gilt Tab als losgelassen.
    a.fast = down(VK_TAB) && !down(VK_MENU);
}

void DebugInput::menu_keys(const Edges& e, DebugState& state, DebugActions& a) {
    if (e[VK_UP]) state.slot = state.slot <= 1 ? kDevSlots : state.slot - 1;
    if (e[VK_DOWN]) state.slot = state.slot >= kDevSlots ? 1 : state.slot + 1;
    if (const int s = digit_slot(e)) state.slot = s;
    a.save = e[VK_F5] || e['S'];
    a.remove = e[VK_DELETE];
    a.load = e[VK_RETURN] || e[VK_F9];
    // Laden schließt das Menü: danach geht es mit dem geladenen Stand weiter.
    if (e[VK_ESCAPE] || a.load) {
        state.menu = false;
        a.menu_closed = true;
    }
}

}  // namespace evermore::debug
