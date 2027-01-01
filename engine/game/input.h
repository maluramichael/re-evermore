#pragma once
// Keyboard to pad (scene/pad.h): mapping with defaults, changeable in evermore.ini under [keys] (HANDBUCH.md
// sections 9 and 10), plus the test channel -keys, which sends keys as window messages to our own window.
//
// Default: arrow keys d-pad, W = X, A = Y, S = B, D = A (button diamond of the SNES pad), Q = L, E = R,
// Enter = START, Backspace = SELECT. Left free are P, Tab, period, Esc, Del, + and -, the digits and the F keys
// (developer keys, debug/debug_keys.h). In the slot menu (Esc) arrows, Enter and S are menu keys; the game then
// stands still and does not get them. In evermore.ini a list of key names per pad button, e.g.
//   [keys]
//   b=K,Space
//   start=Enter
//   menu_key=F10
#include "platform/os.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "debug/debug_keys.h"
#include "re/gamepad.h"
#include "scene/pad.h"

namespace evermore::game {

// Virtual-key code of a name as evermore.ini writes it ("Up", "Enter", "K", "F3"; re/key_names.h), -1 if unknown.
int key_code(std::string_view name);
// The reverse; the number for a code without a name.
std::string key_name(int vk);
// Pad button to its key in evermore.ini ("up", "b", "start", ...).
std::optional<Pad> pad_from_name(std::string_view name);

std::uint16_t gamepad_buttons(const re::GamepadState& state);

class KeyMap {
public:
    static KeyMap defaults();
    // Replaces the keys of a pad button with a list "Up,W". false with an error text for an unknown name (the mapping
    // then stays unchanged).
    bool bind(Pad pad, std::string_view list, std::string& error);
    const std::vector<int>& keys(Pad pad) const;
    void set_keys(Pad pad, std::vector<int> codes);
    // Key of the internal menu (debug/debug_keys.h), in the ini [keys] menu_key=F10; -menukey takes precedence.
    int menu() const { return menu_; }
    void set_menu(int vk) { menu_ = vk; }
    // Pad bits from the key state.
    std::uint16_t buttons(const debug::KeyDown& down) const;

private:
    std::array<std::vector<int>, std::size(kPadButtons)> keys_;
    int menu_ = debug::kDefaultMenuKey;
};

// Defaults, overridden by [keys] in the ini (missing keys keep the default). Errors (unknown key names) go to
// errors.
KeyMap load_key_map(const std::wstring& ini, std::vector<std::string>& errors);

// Key list for -keys @<file>: the same text as on the command line, line breaks separate like commas, a UTF-8
// BOM does not count. Empty with an error text if the file is missing, empty or too large.
std::optional<std::string> read_key_list(const std::filesystem::path& file, std::string& error);

// Test channel -keys "<frame>:<key>[:<frames>],...": the key goes down at the start of frame F (frame number as
// in the oracle) and up again after <frames> frames (default 1), via Window::post_key (on Windows as WM_KEYDOWN/
// WM_KEYUP to the window), so the same way as real keys (HANDBUCH.md section 22). Example:
// "2121:Enter,2300:Right:20".
class KeyScript {
public:
    static std::optional<KeyScript> parse(std::string_view text, std::string& error);
    // Sends all pending key changes up to and including frame frame to post (Window::post_key: the window's key state
    // is correct right after).
    void send(const std::function<void(int vk, bool down)>& post, int frame);
    bool done() const { return next_ >= events_.size(); }

private:
    struct Event {
        int frame;
        int vk;
        bool down;
    };
    std::vector<Event> events_;  // sorted by frame
    std::size_t next_ = 0;
};

}  // namespace evermore::game
