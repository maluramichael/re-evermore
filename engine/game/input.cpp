#include "game/input.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <utility>

#include "core/strings.h"
#include "core/utf8.h"
#include "platform/settings_file.h"
#include "re/file.h"
#include "re/key_names.h"
#include "re/settings_keys.h"

namespace evermore::game {
namespace {

// Spellings this game wrote before anvil's table, still in players' ini files.
constexpr std::pair<std::string_view, int> kOldKeyNames[] = {{"plus", VK_OEM_PLUS}, {"minus", VK_OEM_MINUS}};

constexpr int kFirstPadBit = 4;                    // Pad::R = 0x0010
constexpr int kMaxScriptFrame = 1 << 24;           // gut 93 Stunden mit 50 Hz
constexpr std::size_t kMaxKeyListBytes = 1 << 20;  // gut 90000 Einträge, mehr ist keine Tastenliste
constexpr std::string_view kUtf8Bom = "\xEF\xBB\xBF";

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

// Nummer des untersten gesetzten Bits (std::countr_zero ist C++20).
int bit_index(unsigned v) {
    int n = 0;
    while (n < 32 && !(v >> n & 1U)) ++n;
    return n;
}

std::size_t pad_index(Pad pad) {
    return static_cast<std::size_t>(bit_index(static_cast<unsigned>(pad)) - kFirstPadBit);
}

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t end = std::min(s.find(sep, start), s.size());
        parts.push_back(trim(s.substr(start, end - start)));
        start = end + 1;
    }
    return parts;
}

std::optional<int> parse_int(std::string_view s) {
    int v = 0;
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || p != s.data() + s.size()) return std::nullopt;
    return v;
}

}  // namespace

int key_code(std::string_view name) {
    const std::string_view n = trim(name);
    for (const auto& [old, vk] : kOldKeyNames)
        if (lower(n) == old) return vk;
    const int vk = re::key_from_name(n);
    return vk > 0 ? vk : -1;
}

std::string key_name(int vk) {
    if (vk == VK_OEM_COMMA) return "Comma";  // "," is the separator of a key list
    const std::string name = re::key_name(vk);
    return name.empty() ? std::to_string(vk) : name;
}

std::optional<Pad> pad_from_name(std::string_view name) {
    const std::string n = lower(trim(name));
    for (const PadButton& p : kPadButtons)
        if (p.key == n) return p.pad;
    return std::nullopt;
}

std::uint16_t gamepad_buttons(const re::GamepadState& state) {
    if (!state.present) return 0;
    std::uint16_t buttons = 0;
    const float x = re::stick(state.left_x);
    const float y = re::stick(state.left_y);
    if ((state.buttons & re::kPadLeft) || x < 0) buttons = buttons | Pad::Left;
    if ((state.buttons & re::kPadRight) || x > 0) buttons = buttons | Pad::Right;
    if ((state.buttons & re::kPadUp) || y > 0) buttons = buttons | Pad::Up;
    if ((state.buttons & re::kPadDown) || y < 0) buttons = buttons | Pad::Down;
    // The SNES diamond has B at the bottom and A on the right, opposite the XInput labels.
    constexpr std::pair<re::GamepadButton, Pad> kLayout[] = {{re::kPadA, Pad::B},
                                                             {re::kPadB, Pad::A},
                                                             {re::kPadX, Pad::Y},
                                                             {re::kPadY, Pad::X},
                                                             {re::kPadStart, Pad::Start},
                                                             {re::kPadBack, Pad::Select},
                                                             {re::kPadLeftShoulder, Pad::L},
                                                             {re::kPadRightShoulder, Pad::R}};
    for (const auto& [button, pad] : kLayout)
        if (state.buttons & button) buttons = buttons | pad;
    return buttons;
}

KeyMap KeyMap::defaults() {
    KeyMap m;
    std::string unused;
    for (const PadButton& p : kPadButtons) m.bind(p.pad, p.default_key, unused);
    return m;
}

bool KeyMap::bind(Pad pad, std::string_view list, std::string& error) {
    if (re::is_no_key(list)) list = {};
    std::vector<int> codes;
    for (const std::string_view name : split(list, ',')) {
        if (name.empty()) continue;
        const int vk = key_code(name);
        if (vk < 0) {
            error = "unknown key name: " + std::string(name);
            return false;
        }
        codes.push_back(vk);
    }
    keys_[pad_index(pad)] = std::move(codes);
    return true;
}

void KeyMap::set_keys(Pad pad, std::vector<int> codes) {
    keys_[pad_index(pad)] = std::move(codes);
}

const std::vector<int>& KeyMap::keys(Pad pad) const {
    return keys_[pad_index(pad)];
}

std::uint16_t KeyMap::buttons(const debug::KeyDown& down) const {
    std::uint16_t b = 0;
    for (const PadButton& p : kPadButtons)
        for (const int vk : keys(p.pad))
            if (down(vk)) b = b | p.pad;
    return b;
}

KeyMap load_key_map(const std::wstring& ini, std::vector<std::string>& errors) {
    KeyMap m = KeyMap::defaults();
    const re::IniFile settings = load_settings(ini);
    for (const PadButton& p : kPadButtons) {
        const std::string value = settings.get("keys", p.key).value_or("");
        if (value.empty()) continue;
        std::string error;
        if (!m.bind(p.pad, value, error)) errors.push_back("[keys] " + std::string(p.key) + ": " + error);
    }
    std::string name = settings.get("keys", re::settings::kMenuKeyKey).value_or("");
    if (name.empty()) name = settings.get("keys", "menu").value_or("");  // the name of earlier releases
    if (!name.empty()) {
        if (const int vk = key_code(name); vk >= 0)
            m.set_menu(vk);
        else
            errors.push_back("[keys] menu_key: unknown key name: " + name);
    }
    return m;
}

std::optional<std::string> read_key_list(const std::filesystem::path& file, std::string& error) {
    // Größe vor dem Lesen: eine falsch gewählte Datei (Film, Abbild) wird gar nicht erst in den Speicher geholt.
    const std::string name = file.u8string();
    const std::uint64_t size = re::file_size(name);  // 0 if missing
    std::string text;
    if (size == 0 || size > kMaxKeyListBytes || !re::read_file(name, &text)) {
        error = "-keys: cannot read a key list from " + narrow(file.wstring());
        return std::nullopt;
    }
    if (starts_with(text, kUtf8Bom)) text.erase(0, kUtf8Bom.size());
    std::replace(text.begin(), text.end(), '\n', ',');
    return text;
}

std::optional<KeyScript> KeyScript::parse(std::string_view text, std::string& error) {
    KeyScript s;
    for (const std::string_view item : split(text, ',')) {
        if (item.empty()) continue;
        const std::vector<std::string_view> f = split(item, ':');
        const auto frame = f.size() >= 2 ? parse_int(f[0]) : std::nullopt;
        const int vk = f.size() >= 2 ? key_code(f[1]) : -1;
        const auto hold = f.size() >= 3 ? parse_int(f[2]) : std::optional<int>(1);
        // Bildnummer und Dauer begrenzt, damit frame + hold nicht überläuft.
        const bool in_range =
            frame && hold && *frame >= 0 && *frame <= kMaxScriptFrame && *hold >= 1 && *hold <= kMaxScriptFrame;
        if (!in_range || vk < 0 || f.size() > 3) {
            error = "-keys expects <frame>:<key>[:<frames>], got " + std::string(item);
            return std::nullopt;
        }
        s.events_.push_back({*frame, vk, true});
        s.events_.push_back({*frame + *hold, vk, false});
    }
    std::stable_sort(s.events_.begin(), s.events_.end(),
                     [](const Event& a, const Event& b) { return a.frame < b.frame; });
    return s;
}

void KeyScript::send(const std::function<void(int vk, bool down)>& post, int frame) {
    for (; next_ < events_.size() && events_[next_].frame <= frame; ++next_)
        post(events_[next_].vk, events_[next_].down);
}

}  // namespace evermore::game
