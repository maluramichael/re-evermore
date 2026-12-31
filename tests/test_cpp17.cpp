// C++20 substitutes (core/format.h, core/span.h).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "core/format.h"
#include "core/span.h"

using evermore::test::check;

// On builds with C++20 support, std::format must produce the same result.
#if __cplusplus >= 202002L
#include <format>
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): both formatters take the same arguments
#define SAME(expected, ...)                                                 \
    check(evermore::format(__VA_ARGS__) == (expected), "format " expected); \
    check(std::format(__VA_ARGS__) == (expected), "std::format " expected)
#else
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): both formatters take the same arguments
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
    check(v[0] == 10 && s.size() == 4 && s.back() == 4 && !s.empty(), "span over a vector");
    check(s.subspan(1, 2).front() == 2 && s.subspan(3).size() == 1 && s.first(2).back() == 2 && s.last(2)[0] == 3,
          "subspans");
    const evermore::span<const int> c = a;
    const evermore::span<int> from_raw(raw);  // Omitting the type triggers an internal error in cl 14.16 (v141).
    const evermore::span from_array(a);
    check(c.size() == 3 && from_raw.size() == 2 && from_array.data() == a.data(), "array");
    evermore::span<const std::int16_t, 4>::element_type zero = 0;
    const std::array<std::int16_t, 4> four = {zero, 1, 2, 3};
    const evermore::span<const std::int16_t, 4> fixed = four;
    const evermore::span<const std::int16_t> loose = fixed;
    check(loose.size() == 4 && loose[3] == 3, "fixed extent");
    check(evermore::as_bytes(c).size() == 3 * sizeof(int), "as_bytes");
}
