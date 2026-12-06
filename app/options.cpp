#include "options.h"

#include <cwchar>

namespace evermore {

std::optional<DisplayMode> parse_display_mode(const std::wstring& v) {
    if (v == L"window") return DisplayMode::Window;
    if (v == L"borderless") return DisplayMode::Borderless;
    if (v == L"exclusive") return DisplayMode::Exclusive;
    return std::nullopt;
}

const wchar_t* display_mode_name(DisplayMode m) {
    return m == DisplayMode::Window ? L"window" : m == DisplayMode::Borderless ? L"borderless" : L"exclusive";
}

namespace {

// Prüfpunktnamen und Tastenlisten sind ASCII (docs/slice.md); andere Zeichen werden zu '?'.
std::string ascii(const std::wstring& w) {
    std::string s;
    for (const wchar_t c : w) s += c < 128 ? static_cast<char>(c) : '?';
    return s;
}

// Liest die Option a mit Wert v (Grundfunktionen: ROM, Prüfen, Karte, Bild, unbeaufsichtigt). false, wenn a keine
// davon ist.
bool parse_base(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-quit") {
        wchar_t* end = nullptr;
        o.quit_after = std::wcstod(v.c_str(), &end);
        // !(x >= 0) lehnt auch nan ab
        if (!end || *end || !(o.quit_after >= 0)) o.error = L"-quit expects seconds";
        o.background = true;  // unbeaufsichtigt: nie in den Vordergrund (HANDBUCH.md Abschnitt 18)
    } else if (a == L"-rom") {
        o.rom = v;
    } else if (a == L"-room") {
        wchar_t* end = nullptr;
        const long n = std::wcstol(v.c_str(), &end, 10);
        if (!end || *end || n < 0 || n >= kRoomCount) o.error = L"-room expects 0 to 126";
        o.room = static_cast<int>(n);
    } else if (a == L"-shot") {
        o.shot = v;
        o.background = true;  // unbeaufsichtigt (HANDBUCH.md Abschnitt 21)
    } else if (a == L"-shot-at") {
        wchar_t* end = nullptr;
        const long n = std::wcstol(v.c_str(), &end, 10);
        if (!end || *end || n < 0 || n > 1000000) o.error = L"-shot-at expects a frame 0 to 1000000";
        o.shot_at = static_cast<int>(n);
    } else {
        return false;
    }
    return true;
}

// Anzeige (HANDBUCH.md Abschnitt 5 bis 7).
bool parse_display(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-mode") {
        if (const auto m = parse_display_mode(v))
            o.mode = m;
        else
            o.error = L"-mode expects window, borderless or exclusive";
    } else if (a == L"-borders") {
        if (v == L"blur" || v == L"black")
            o.border = v == L"blur" ? BorderMode::Blur : BorderMode::Black;
        else
            o.error = L"-borders expects blur or black";
    } else if (a == L"-integer") {
        if (v == L"on" || v == L"off")
            o.integer_scale = v == L"on";
        else
            o.error = L"-integer expects on or off";
    } else if (a == L"-renderer") {
        if (v == L"d3d11" || v == L"warp")
            o.renderer = v == L"d3d11" ? "d3d11" : "warp";
        else
            o.error = L"-renderer expects d3d11 or warp";
    } else {
        return false;
    }
    return true;
}

// Szenenablauf (engine/game).
bool parse_game(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-start") {
        o.start = ascii(v);
    } else if (a == L"-hz") {
        if (v == L"50" || v == L"60")
            o.logic_hz = v == L"50" ? 50 : 60;
        else
            o.error = L"-hz expects 50 or 60";
    } else if (a == L"-sram") {
        o.sram = v;
    } else if (a == L"-keys") {
        o.keys = ascii(v);
    } else if (a == L"-skipintro") {
        if (v == L"on" || v == L"off")
            o.skip_intro = v == L"on";
        else
            o.error = L"-skipintro expects on or off";
    } else {
        return false;
    }
    return true;
}

void check_needs_rom(Options& o) {
    if (o.shot_at >= 0 && o.shot.empty()) o.error = L"-shot-at needs -shot <file.bmp>";
    if (!o.rom.empty()) return;
    if (o.check_only) o.error = L"-check needs -rom <file>";
    if (!o.shot.empty()) o.error = L"-shot needs -rom <file>";
    if (!o.start.empty()) o.error = L"-start needs -rom <file>";
    if (!o.sram.empty()) o.error = L"-sram needs -rom <file>";
    if (!o.keys.empty()) o.error = L"-keys needs -rom <file>";
}

}  // namespace

Options parse_options(const std::vector<std::wstring>& args) {
    Options o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (a == L"-background") {
            o.background = true;
        } else if (a == L"-check") {
            o.check_only = true;
        } else if (a == L"-version") {
            o.version = true;
        } else if (i + 1 < args.size() && (parse_base(a, args[i + 1], o) || parse_display(a, args[i + 1], o) ||
                                           parse_game(a, args[i + 1], o))) {
            ++i;
        } else {
            o.error = L"unknown option: " + a;
        }
    }
    check_needs_rom(o);
    return o;
}

}  // namespace evermore
