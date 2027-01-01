#pragma once
// Developer keys (only to iterate faster, not part of the game):
//   F1 overlay with key help, P pause, period one frame on (while paused), Tab held fast forward (at least 8x),
//   + and - speed 1x, 2x, 4x, 8x, 16x (also on the number pad),
//   F2/F3/F4 BG1/BG2/BG3 off and on, F6 figures (OBJ) off and on, F8 restart the scene,
//   1 to 9 choose a slot, F5 save into the slot at once, F9 load at once,
//   F10 (changeable, DebugInput::set_menu_key) or Esc opens the internal menu, the slot menu
//   (the game stands, pad buttons do not go to the game):
//     up/down or 1 to 9 choose, Enter (or F9) load and close, F5 or S save, Del delete,
//     Esc or the menu key close.
//   While a slot loads from a file (replay over several frames), Esc aborts loading.
// The keys act on press (edge), measured once per pass of the main loop, in every mode for all keys: so a key
// that is still down when the menu closes triggers nothing afterwards.
#include <array>
#include <cstdint>
#include <functional>

namespace evermore::debug {

// Layers as bits as in the TM register ($212C): so the renderer can mask them out directly.
constexpr std::uint8_t kLayerBg1 = 0x01;
constexpr std::uint8_t kLayerBg2 = 0x02;
constexpr std::uint8_t kLayerBg3 = 0x04;
constexpr std::uint8_t kLayerObj = 0x10;

constexpr int kDevSlots = 9;
// Default of the menu key: F10 (VK_F10); loading is only on F9.
constexpr int kDefaultMenuKey = 0x79;

// Speed steps (+ and -): logic frames per due tick.
constexpr std::array<int, 5> kSpeeds = {1, 2, 4, 8, 16};
// Tab held: at least this fast.
constexpr int kTabSpeed = 8;
// Next step up or down, stays at the ends.
int faster(int speed);
int slower(int speed);

// Is the key (Windows virtual key code) down right now?
using KeyDown = std::function<bool(int vk)>;

struct DebugState {
    bool overlay = false;
    bool paused = false;
    std::uint8_t hidden_layers = 0;  // bits as kLayer*
    int slot = 1;                    // 1 to kDevSlots, in the menu the chosen one
    int speed = 1;                   // one of kSpeeds
    bool menu = false;               // slot menu open (the game stands, a pause of its own besides paused)
    bool loading = false;            // a slot is being replayed (set by Game): only Esc works
};

// What is to do in this pass, besides the toggles that change DebugState directly.
struct DebugActions {
    bool step = false;  // one frame on (works while paused)
    bool fast = false;  // fast forward (Tab held, not with Alt because of Alt+Tab)
    bool save = false;
    bool load = false;
    bool remove = false;  // delete slot (Del in the menu)
    bool restart = false;
    bool menu_closed = false;  // menu just closed: pad buttons go to the game again only after release
    bool cancel = false;       // abort loading (Esc during replay)
};

class DebugInput {
public:
    // Key that opens and closes the internal menu (virtual key code), default kDefaultMenuKey.
    void set_menu_key(int vk) { menu_key_ = vk & 0xFF; }
    int menu_key() const { return menu_key_; }
    DebugActions update(const KeyDown& down, DebugState& state);

private:
    using Edges = std::array<bool, 256>;
    bool pressed(const KeyDown& down, int vk);
    static void play_keys(const Edges& e, const KeyDown& down, DebugState& state, DebugActions& a);
    static void menu_keys(const Edges& e, DebugState& state, DebugActions& a);
    std::array<bool, 256> prev_{};
    int menu_key_ = kDefaultMenuKey;
};

}  // namespace evermore::debug
