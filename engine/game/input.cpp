#include "game/input.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <charconv>

#include "core/strings.h"
#include "core/utf8.h"
#include "platform/win32_util.h"

namespace evermore::game {
namespace {

struct NamedKey {
    std::string_view name;
    int vk;
};
constexpr NamedKey kNamedKeys[] = {
    {"up", VK_UP},         {"down", VK_DOWN},      {"left", VK_LEFT},     {"right", VK_RIGHT},     {"enter", VK_RETURN},
    {"space", VK_SPACE},   {"backspace", VK_BACK}, {"shift", VK_SHIFT},   {"ctrl", VK_CONTROL},    {"tab", VK_TAB},
    {"escape", VK_ESCAPE}, {"insert", VK_INSERT},  {"delete", VK_DELETE}, {"home", VK_HOME},       {"end", VK_END},
    {"pageup", VK_PRIOR},  {"pagedown", VK_NEXT},  {"plus", VK_OEM_PLUS}, {"minus", VK_OEM_MINUS},
};

struct NamedPad {
    std::string_view name;
    Pad pad;
};
constexpr NamedPad kNamedPads[] = {
    {"up", Pad::Up}, {"down", Pad::Down}, {"left", Pad::Left},   {"right", Pad::Right},
    {"a", Pad::A},   {"b", Pad::B},       {"x", Pad::X},         {"y", Pad::Y},
    {"l", Pad::L},   {"r", Pad::R},       {"start", Pad::Start}, {"select", Pad::Select},
};

struct DefaultBinding {
    Pad pad;
    std::string_view keys;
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
    const std::string n = lower(trim(name));
    if (n.size() == 1 && std::isalnum(static_cast<unsigned char>(n[0])))
        return std::toupper(static_cast<unsigned char>(n[0]));  // 'A'-'Z', '0'-'9' wie die virtuellen Codes
    for (const NamedKey& k : kNamedKeys)
        if (k.name == n) return k.vk;
    if (n.size() >= 2 && n[0] == 'f')
        if (const auto f = parse_int(std::string_view(n).substr(1)); f && *f >= 1 && *f <= kMaxFunctionKey)
            return VK_F1 + *f - 1;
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

std::optional<Pad> pad_from_name(std::string_view name) {
    const std::string n = lower(trim(name));
    for (const NamedPad& p : kNamedPads)
        if (p.name == n) return p.pad;
    return std::nullopt;
}

KeyMap KeyMap::defaults() {
    KeyMap m;
    std::string unused;
    for (const DefaultBinding& d : kDefaults) m.bind(d.pad, d.keys, unused);
    return m;
}

bool KeyMap::bind(Pad pad, std::string_view list, std::string& error) {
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
        wchar_t buf[128] = {};
        if (!GetPrivateProfileStringW(L"keys", key.c_str(), L"", buf, 128, ini.c_str())) continue;
        std::string value;
        for (const wchar_t* c = buf; *c; ++c) value += *c < 128 ? static_cast<char>(*c) : '?';
        std::string error;
        if (!m.bind(p.pad, value, error)) errors.push_back("[keys] " + std::string(p.name) + ": " + error);
    }
    wchar_t menu[128] = {};
    if (GetPrivateProfileStringW(L"keys", L"menu", L"", menu, 128, ini.c_str())) {
        std::string name;
        for (const wchar_t* c = menu; *c; ++c) name += *c < 128 ? static_cast<char>(*c) : '?';
        if (const int vk = key_code(name); vk >= 0)
            m.set_menu(vk);
        else
            errors.push_back("[keys] menu: unknown key name: " + name);
    }
    return m;
}

std::optional<std::string> read_key_list(const std::filesystem::path& file, std::string& error) {
    // Größe vor dem Lesen: eine falsch gewählte Datei (Film, Abbild) wird gar nicht erst in den Speicher geholt.
    const auto size = file_bytes(file);
    std::vector<std::uint8_t> bytes;
    if (!size || *size == 0 || *size > kMaxKeyListBytes || !read_file_bytes(file, bytes)) {
        error = "-keys: cannot read a key list from " + narrow(file.wstring());
        return std::nullopt;
    }
    std::string text(bytes.begin(), bytes.end());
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

void KeyScript::send(HWND hwnd, int frame) {
    for (; next_ < events_.size() && events_[next_].frame <= frame; ++next_) {
        const Event& e = events_[next_];
        // lParam wie von der Tastatur: Bit 30 vorheriger Zustand, Bit 31 Übergang (beim Loslassen beide gesetzt).
        const LPARAM lp = e.down ? 1 : static_cast<LPARAM>(0xC0000001u);
        // F10 kommt von der Tastatur als Systemtaste (platform/window.h, is_plain_f10), also auch hier.
        const bool sys = e.vk == VK_F10;
        const UINT msg = e.down ? (sys ? WM_SYSKEYDOWN : WM_KEYDOWN) : (sys ? WM_SYSKEYUP : WM_KEYUP);
        SendMessageW(hwnd, msg, static_cast<WPARAM>(e.vk), lp);
    }
}

}  // namespace evermore::game
