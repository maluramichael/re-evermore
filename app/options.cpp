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
}  // namespace

Options parse_options(const std::vector<std::wstring>& args) {
    Options o;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        const bool has_value = i + 1 < args.size();
        if (a == L"-background") {
            o.background = true;
        } else if (a == L"-quit" && has_value) {
            wchar_t* end = nullptr;
            o.quit_after = std::wcstod(args[++i].c_str(), &end);
            if (!end || *end || o.quit_after < 0) o.error = L"-quit expects seconds";
            o.background = true;  // unbeaufsichtigt: nie in den Vordergrund (HANDBUCH.md Abschnitt 18)
        } else if (a == L"-rom" && has_value) {
            o.rom = args[++i];
        } else if (a == L"-check") {
            o.check_only = true;
        } else if (a == L"-room" && has_value) {
            wchar_t* end = nullptr;
            const long v = std::wcstol(args[++i].c_str(), &end, 10);
            if (!end || *end || v < 0 || v >= kRoomCount) o.error = L"-room expects 0 to 126";
            o.room = static_cast<int>(v);
        } else if (a == L"-shot" && has_value) {
            o.shot = args[++i];
            o.background = true;  // unbeaufsichtigt (HANDBUCH.md Abschnitt 21)
        } else if (a == L"-mode" && has_value) {
            const std::wstring& v = args[++i];
            if (const auto m = parse_display_mode(v))
                o.mode = m;
            else
                o.error = L"-mode expects window, borderless or exclusive";
        } else if (a == L"-borders" && has_value) {
            const std::wstring& v = args[++i];
            if (v == L"blur")
                o.border = BorderMode::Blur;
            else if (v == L"black")
                o.border = BorderMode::Black;
            else
                o.error = L"-borders expects blur or black";
        } else if (a == L"-integer" && has_value) {
            const std::wstring& v = args[++i];
            if (v == L"on" || v == L"off")
                o.integer_scale = v == L"on";
            else
                o.error = L"-integer expects on or off";
        } else if (a == L"-renderer" && has_value) {
            const std::wstring& v = args[++i];
            if (v == L"d3d11" || v == L"warp")
                o.renderer = v == L"d3d11" ? "d3d11" : "warp";
            else
                o.error = L"-renderer expects d3d11 or warp";
        } else if (a == L"-start" && has_value) {
            o.start = ascii(args[++i]);
        } else if (a == L"-hz" && has_value) {
            const std::wstring& v = args[++i];
            if (v == L"50" || v == L"60")
                o.logic_hz = v == L"50" ? 50 : 60;
            else
                o.error = L"-hz expects 50 or 60";
        } else if (a == L"-sram" && has_value) {
            o.sram = args[++i];
        } else if (a == L"-keys" && has_value) {
            o.keys = ascii(args[++i]);
        } else if (a == L"-version") {
            o.version = true;
        } else {
            o.error = L"unknown option: " + a;
        }
    }
    if (o.check_only && o.rom.empty()) o.error = L"-check needs -rom <file>";
    if (!o.shot.empty() && o.rom.empty()) o.error = L"-shot needs -rom <file>";
    if (!o.start.empty() && o.rom.empty()) o.error = L"-start needs -rom <file>";
    return o;
}

}  // namespace evermore
