#pragma once
// Replacement for std::format (C++20), built with v141_xp: only what the engine uses. Placeholders are {} and
// {:[+][0][width][.digits][X|f]}, without position numbers. Numbers, texts, char and bool; floating point numbers only with
// {:.Nf}. Everything else is a programming error and throws std::logic_error.
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace evermore {
namespace detail {

// NOLINTBEGIN(google-explicit-constructor): the arguments are wrapped without the caller doing anything, as in std::format.

struct FormatArg {
    enum class Kind { Signed, Unsigned, Text, Float };
    Kind kind;
    std::int64_t i = 0;
    std::uint64_t u = 0;
    double f = 0;
    char c = 0;
    std::string_view text;

    template <class T,
              std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char>, int> = 0>
    FormatArg(T v) : kind(std::is_signed_v<T> ? Kind::Signed : Kind::Unsigned) {
        if constexpr (std::is_signed_v<T>)
            i = v;
        else
            u = v;
    }
    FormatArg(bool v) : kind(Kind::Text), text(v ? "true" : "false") {}
    FormatArg(char v) : kind(Kind::Text), c(v) {}
    FormatArg(double v) : kind(Kind::Float), f(v) {}
    FormatArg(const char* v) : kind(Kind::Text), text(v) {}
    FormatArg(std::string_view v) : kind(Kind::Text), text(v) {}
    FormatArg(const std::string& v) : kind(Kind::Text), text(v) {}
    template <class T>
    FormatArg(const T*) = delete;  // else every pointer would become bool
};

// NOLINTEND(google-explicit-constructor)

struct FormatSpec {
    bool plus = false, zero = false, hex = false, fixed = false;
    int width = 0, precision = -1;
};

inline FormatSpec parse_spec(std::string_view s) {
    FormatSpec spec;
    std::size_t at = 0;
    const auto number = [&] {
        int n = 0;
        while (at < s.size() && s[at] >= '0' && s[at] <= '9') n = n * 10 + (s[at++] - '0');
        return n;
    };
    if (at < s.size() && s[at] == '+') spec.plus = true, ++at;
    if (at < s.size() && s[at] == '0') spec.zero = true, ++at;
    spec.width = number();
    if (at < s.size() && s[at] == '.') ++at, spec.precision = number();
    if (at < s.size() && s[at] == 'X') spec.hex = true, ++at;
    if (at < s.size() && s[at] == 'f') spec.fixed = true, ++at;
    if (at != s.size()) throw std::logic_error("format: unbekannte Angabe");
    return spec;
}

inline void append_number(std::string& out, bool negative, std::string_view digits, const FormatSpec& spec) {
    const char* sign = negative ? "-" : spec.plus ? "+" : "";
    const std::size_t used = digits.size() + std::string_view(sign).size();
    const std::size_t fill = static_cast<std::size_t>(spec.width) > used ? spec.width - used : 0;
    if (!spec.zero) out.append(fill, ' ');
    out += sign;
    if (spec.zero) out.append(fill, '0');
    out += digits;
}

inline void append_arg(std::string& out, const FormatArg& a, const FormatSpec& spec) {
    using Kind = FormatArg::Kind;
    if (a.kind == Kind::Text) {
        if (spec.plus || spec.zero || spec.width || spec.precision >= 0 || spec.hex || spec.fixed)
            throw std::logic_error("format: Angabe für Text");
        if (a.c)
            out += a.c;
        else
            out += a.text;
        return;
    }
    if (a.kind == Kind::Float) {
        if (!spec.fixed || spec.precision < 0) throw std::logic_error("format: Gleitkomma nur mit {:.Nf}");
        char buffer[400];
        std::snprintf(buffer, sizeof buffer, "%.*f", spec.precision, a.f < 0 ? -a.f : a.f);
        append_number(out, a.f < 0, buffer, spec);
        return;
    }
    if (spec.precision >= 0 || spec.fixed) throw std::logic_error("format: Angabe für Ganzzahl");
    const bool negative = a.kind == Kind::Signed && a.i < 0;
    std::uint64_t v = a.kind == Kind::Unsigned ? a.u : static_cast<std::uint64_t>(a.i);
    if (negative) v = 0 - v;
    char digits[24];
    char* end = digits + sizeof digits;
    char* at = end;
    const unsigned base = spec.hex ? 16 : 10;
    do {
        *--at = "0123456789ABCDEF"[v % base];
        v /= base;
    } while (v);
    append_number(out, negative, std::string_view(at, static_cast<std::size_t>(end - at)), spec);
}

inline std::string vformat(std::string_view fmt, std::initializer_list<FormatArg> args) {
    std::string out;
    const FormatArg* arg = args.begin();
    for (std::size_t at = 0; at < fmt.size(); ++at) {
        const char c = fmt[at];
        if ((c == '{' || c == '}') && at + 1 < fmt.size() && fmt[at + 1] == c) {
            out += c;
            ++at;
        } else if (c == '{') {
            const std::size_t close = fmt.find('}', at);
            if (close == std::string_view::npos || arg == args.end()) throw std::logic_error("format: Platzhalter");
            std::string_view spec = fmt.substr(at + 1, close - at - 1);
            if (!spec.empty()) {
                if (spec.front() != ':') throw std::logic_error("format: Platzhalter");
                spec.remove_prefix(1);
            }
            append_arg(out, *arg++, parse_spec(spec));
            at = close;
        } else if (c == '}') {
            throw std::logic_error("format: einzelne }");
        } else {
            out += c;
        }
    }
    return out;
}

}  // namespace detail

template <class... Args>
std::string format(std::string_view fmt, const Args&... args) {
    return detail::vformat(fmt, {detail::FormatArg(args)...});
}

}  // namespace evermore
