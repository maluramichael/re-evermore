#include "game/input.h"
#include "core/from_chars.h"

#include <algorithm>
#include <cctype>

#include "core/strings.h"
#include "core/utf8.h"
#include "platform/ini.h"
#include "platform/win32_util.h"
#include "re/filesystem.h"
#include "re/optional.h"
#include "re/string_view.h"

namespace evermore {
namespace game {
namespace {

struct NamedKey {
    re::string_view name;
    int vk;
};
constexpr NamedKey kNamedKeys[] = {
    {"up", VK_UP},         {"down", VK_DOWN},      {"left", VK_LEFT},     {"right", VK_RIGHT},     {"enter", VK_RETURN},
    {"space", VK_SPACE},   {"backspace", VK_BACK}, {"shift", VK_SHIFT},   {"ctrl", VK_CONTROL},    {"tab", VK_TAB},
    {"escape", VK_ESCAPE}, {"insert", VK_INSERT},  {"delete", VK_DELETE}, {"home", VK_HOME},       {"end", VK_END},
    {"pageup", VK_PRIOR},  {"pagedown", VK_NEXT},  {"plus", VK_OEM_PLUS}, {"minus", VK_OEM_MINUS},
};

struct NamedPad {
    re::string_view name;
    Pad pad;
};
constexpr NamedPad kNamedPads[] = {
    {"up", Pad::Up}, {"down", Pad::Down}, {"left", Pad::Left},   {"right", Pad::Right},
    {"a", Pad::A},   {"b", Pad::B},       {"x", Pad::X},         {"y", Pad::Y},
    {"l", Pad::L},   {"r", Pad::R},       {"start", Pad::Start}, {"select", Pad::Select},
};

struct DefaultBinding {
    Pad pad;
    re::string_view keys;
};
constexpr DefaultBinding kDefaults[] = {
    // Vorgabe: Pfeiltasten Steuerkreuz, WASD wie die Tastenraute des SNES-Pads (X oben, Y links,
    // B unten, A rechts), Q/E Schultertasten.
    {Pad::Up, "Up"}, {Pad::Down, "Down"}, {Pad::Left, "Left"},   {Pad::Right, "Right"},
    {Pad::X, "W"},   {Pad::Y, "A"},       {Pad::B, "S"},         {Pad::A, "D"},
    {Pad::L, "Q"},   {Pad::R, "E"},       {Pad::Start, "Enter"}, {Pad::Select, "Backspace"},
};

constexpr int kFirstPadBit = 4;  // Pad::R = 0x0010
constexpr int kMaxFunctionKey = 12;
constexpr int kMaxScriptFrame = 1 << 24;           // gut 93 Stunden mit 50 Hz
constexpr std::size_t kMaxKeyListBytes = 1 << 20;  // gut 90000 Einträge, mehr ist keine Tastenliste
constexpr re::string_view kUtf8Bom = "\xEF\xBB\xBF";

std::string lower(re::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

re::string_view trim(re::string_view s) {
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

std::vector<re::string_view> split(re::string_view s, char sep) {
    std::vector<re::string_view> parts;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t end = std::min(s.find(sep, start), s.size());
        parts.push_back(trim(s.substr(start, end - start)));
        start = end + 1;
    }
    return parts;
}

re::optional<int> parse_int(re::string_view s) {
    int v = 0;
    const FromCharsResult parsed = from_chars(s.data(), s.data() + s.size(), v);
    if (parsed.ec != std::errc() || parsed.ptr != s.data() + s.size()) return re::nullopt;
    return v;
}

}  // namespace

int key_code(re::string_view name) {
    const std::string n = lower(trim(name));
    if (n.size() == 1 && std::isalnum(static_cast<unsigned char>(n[0])))
        return std::toupper(static_cast<unsigned char>(n[0]));  // 'A'-'Z', '0'-'9' wie die virtuellen Codes
    for (const NamedKey& k : kNamedKeys)
        if (k.name == n) return k.vk;
    if (n.size() >= 2 && n[0] == 'f') {
        const auto f = parse_int(re::string_view(n).substr(1));
        if (f && *f >= 1 && *f <= kMaxFunctionKey) return VK_F1 + *f - 1;
    }
    return -1;
}

std::string key_name(int vk) {
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F1 + kMaxFunctionKey - 1) return "F" + std::to_string(vk - VK_F1 + 1);
    for (const NamedKey& k : kNamedKeys)
        if (k.vk == vk) {
            std::string n(k.name);
            n[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(n[0])));
            return n;
        }
    return std::to_string(vk);
}

re::optional<Pad> pad_from_name(re::string_view name) {
    const std::string n = lower(trim(name));
    for (const NamedPad& p : kNamedPads)
        if (p.name == n) return p.pad;
    return re::nullopt;
}

KeyMap KeyMap::defaults() {
    KeyMap m;
    std::string unused;
    for (const DefaultBinding& d : kDefaults) m.bind(d.pad, d.keys, unused);
    return m;
}

bool KeyMap::bind(Pad pad, re::string_view list, std::string& error) {
    std::vector<int> codes;
    for (const re::string_view name : split(list, ',')) {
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

const std::vector<int>& KeyMap::keys(Pad pad) const {
    return keys_[pad_index(pad)];
}

std::uint16_t KeyMap::buttons(const debug::KeyDown& down) const {
    std::uint16_t b = 0;
    for (const NamedPad& p : kNamedPads)
        for (const int vk : keys(p.pad))
            if (down(vk)) b = b | p.pad;
    return b;
}

KeyMap load_key_map(const std::wstring& ini, std::vector<std::string>& errors) {
    KeyMap m = KeyMap::defaults();
    for (const NamedPad& p : kNamedPads) {
        const std::wstring key(p.name.begin(), p.name.end());
        const std::wstring buf = ini_read(ini, L"keys", key.c_str());
        if (buf.empty()) continue;
        std::string value;
        for (const wchar_t c : buf) value += c < 128 ? static_cast<char>(c) : '?';
        std::string error;
        if (!m.bind(p.pad, value, error)) errors.push_back("[keys] " + std::string(p.name) + ": " + error);
    }
    const std::wstring menu = ini_read(ini, L"keys", L"menu");
    if (!menu.empty()) {
        std::string name;
        for (const wchar_t c : menu) name += c < 128 ? static_cast<char>(c) : '?';
        const int vk = key_code(name);
        if (vk >= 0)
            m.set_menu(vk);
        else
            errors.push_back("[keys] menu: unknown key name: " + name);
    }
    return m;
}

re::optional<std::string> read_key_list(const re::fs::path& file, std::string& error) {
    // Größe vor dem Lesen: eine falsch gewählte Datei (Film, Abbild) wird gar nicht erst in den Speicher geholt.
    const auto size = file_bytes(file);
    std::vector<std::uint8_t> bytes;
    if (!size || *size == 0 || *size > kMaxKeyListBytes || !read_file_bytes(file, bytes)) {
        error = "-keys: cannot read a key list from " + narrow(file.wstring());
        return re::nullopt;
    }
    std::string text(bytes.begin(), bytes.end());
    if (starts_with(text, kUtf8Bom)) text.erase(0, kUtf8Bom.size());
    std::replace(text.begin(), text.end(), '\n', ',');
    return text;
}

re::optional<KeyScript> KeyScript::parse(re::string_view text, std::string& error) {
    KeyScript s;
    for (const re::string_view item : split(text, ',')) {
        if (item.empty()) continue;
        const std::vector<re::string_view> f = split(item, ':');
        const auto frame = f.size() >= 2 ? parse_int(f[0]) : re::nullopt;
        const int vk = f.size() >= 2 ? key_code(f[1]) : -1;
        const auto hold = f.size() >= 3 ? parse_int(f[2]) : re::optional<int>(1);
        // Bildnummer und Dauer begrenzt, damit frame + hold nicht überläuft.
        const bool in_range =
            frame && hold && *frame >= 0 && *frame <= kMaxScriptFrame && *hold >= 1 && *hold <= kMaxScriptFrame;
        if (!in_range || vk < 0 || f.size() > 3) {
            error = "-keys expects <frame>:<key>[:<frames>], got " + std::string(item);
            return re::nullopt;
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

}  // namespace game
}  // namespace evermore
