#include "debug/debug_keys.h"

#include <windows.h>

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

}  // namespace

bool DebugInput::pressed(const KeyDown& down, int vk) {
    const bool now = down(vk);
    bool& before = prev_[static_cast<std::size_t>(vk & 0xFF)];
    const bool edge = now && !before;
    before = now;
    return edge;
}

DebugActions DebugInput::update(const KeyDown& down, DebugState& state) {
    DebugActions a;
    if (pressed(down, VK_F1)) state.overlay = !state.overlay;
    if (pressed(down, 'P')) state.paused = !state.paused;
    for (const LayerKey& k : kLayerKeys)
        if (pressed(down, k.vk)) state.hidden_layers ^= k.layer;
    for (int s = 1; s <= kDevSlots; ++s)
        if (pressed(down, '0' + s)) state.slot = s;
    a.step = pressed(down, VK_OEM_PERIOD);
    a.save = pressed(down, VK_F5);
    a.load = pressed(down, VK_F9);
    a.restart = pressed(down, VK_F8);
    // Alt+Tab-Falle (HANDBUCH.md Abschnitt 9): solange Alt unten ist, gilt Tab als losgelassen.
    a.fast = down(VK_TAB) && !down(VK_MENU);
    return a;
}

}  // namespace evermore::debug
