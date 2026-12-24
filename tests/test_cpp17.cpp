// Ersatz für C++20 (core/format.h, core/span.h).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "core/format.h"
#include "core/from_chars.h"
#include "core/span.h"

using evermore::test::check;

// Solange der Build C++20 kann, muss std::format dasselbe liefern.
#if __cplusplus >= 202002L
#include <format>
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): beide Formatierer mit denselben Argumenten
#define SAME(expected, ...)                                                 \
    check(evermore::format(__VA_ARGS__) == (expected), "format " expected); \
    check(std::format(__VA_ARGS__) == (expected), "std::format " expected)
#else
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): beide Formatierer mit denselben Argumenten
#define SAME(expected, ...) check(evermore::format(__VA_ARGS__) == (expected), "format " expected)
#endif

EVERMORE_TEST(core_format) {
    const std::string name = "hund";
    const std::uint8_t byte = 200;
    SAME("a { } b", "a {{ }} b");
    SAME("200 -5 18446744073709551615", "{} {} {}", byte, -5, UINT64_MAX);
    SAME("hund x y true false", "{} {} {} {} {}", name, "x", 'y', true, false);
    SAME("00FF 0A ABCDEF -A -009", "{:04X} {:02X} {:X} {:X} {:04}", 255, byte - 190, 0xABCDEF, -10, -9);
    SAME("07 0012 00001234 000FFF 123", "{:02} {:04} {:08X} {:06X} {:02}", 7, 12u, 0x1234, 0xFFF, 123);
    SAME("1.5 -0.25 +2.000 -2.500", "{:.1f} {:.2f} {:+.3f} {:+.3f}", 1.5, -0.25f, 2.0, -2.5);
    SAME("-9223372036854775808", "{}", INT64_MIN);
}

EVERMORE_TEST(core_span) {
    std::vector<int> v = {1, 2, 3, 4};
    const std::array<int, 3> a = {5, 6, 7};
    int raw[2] = {8, 9};
    const evermore::span<int> s = v;
    s[0] = 10;
    check(v[0] == 10 && s.size() == 4 && s.back() == 4 && !s.empty(), "span über vector");
    check(s.subspan(1, 2).front() == 2 && s.subspan(3).size() == 1 && s.first(2).back() == 2 && s.last(2)[0] == 3,
          "Ausschnitte");
    const evermore::span<const int> c = a;
    const evermore::span<int> from_raw(raw);  // ohne Typ: interner Fehler in cl 14.16 (v141)
    const auto from_array = evermore::make_span(a);
    check(c.size() == 3 && from_raw.size() == 2 && from_array.data() == a.data(), "array");
    evermore::span<const std::int16_t, 4>::element_type zero = 0;
    const std::array<std::int16_t, 4> four = {zero, 1, 2, 3};
    const evermore::span<const std::int16_t, 4> fixed = four;
    const evermore::span<const std::int16_t> loose = fixed;
    check(loose.size() == 4 && loose[3] == 3, "feste Länge");
    check(evermore::as_bytes(c).size() == 3 * sizeof(int), "as_bytes");
}

EVERMORE_TEST(core_from_chars) {
    const auto parse = [](const std::string& s, auto& out, int base = 10) {
        const evermore::FromCharsResult r = evermore::from_chars(s.data(), s.data() + s.size(), out, base);
        return std::make_pair(static_cast<int>(r.ptr - s.data()), r.ec);
    };
    const std::errc fine{};
    int i = 7;
    check(parse("-12x", i) == std::make_pair(3, fine) && i == -12, "stops behind the number");
    check(parse("-2147483648", i) == std::make_pair(11, fine) && i == INT32_MIN, "smallest int");
    check(parse("2147483648", i) == std::make_pair(10, std::errc::result_out_of_range) && i == INT32_MIN,
          "too large: the value stays");
    for (const char* bad : {"", "-", "+1", " 1", "x"})
        check(parse(bad, i) == std::make_pair(0, std::errc::invalid_argument), std::string("no number: ") + bad);
    std::uint16_t u = 0;
    check(parse("fFfF", u, 16) == std::make_pair(4, fine) && u == 0xFFFF, "hex");
    check(parse("-1", u) == std::make_pair(0, std::errc::invalid_argument), "no minus for unsigned");
    std::uint64_t w = 0;
    check(parse("18446744073709551615", w) == std::make_pair(20, fine) && w == UINT64_MAX, "largest uint64");
    check(parse("18446744073709551616", w).second == std::errc::result_out_of_range, "one more");
}
