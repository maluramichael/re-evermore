#pragma once
// Replacement for std::from_chars (C++17), integers only: optional minus, digits, no blanks and no plus. ptr is the
// first character that does not belong to the number; without a digit ptr is first and out stays as it was.
#include <limits>
#include <system_error>
#include <type_traits>

namespace evermore {

struct FromCharsResult {
    const char* ptr;
    std::errc ec;
};

template <class T>
FromCharsResult from_chars(const char* first, const char* last, T& out, int base = 10) {
    static_assert(std::is_integral<T>::value, "integers only");
    const char* p = first;
    const bool negative = std::is_signed<T>::value && p != last && *p == '-';
    if (negative) ++p;
    const unsigned long long limit =
        static_cast<unsigned long long>((std::numeric_limits<T>::max)()) + (negative ? 1u : 0u);
    const auto wide_base = static_cast<unsigned long long>(base);
    unsigned long long value = 0;
    const char* const digits = p;
    bool overflow = false;
    for (; p != last; ++p) {
        int digit = base;
        if (*p >= '0' && *p <= '9') digit = *p - '0';
        if (*p >= 'a' && *p <= 'z') digit = *p - 'a' + 10;
        if (*p >= 'A' && *p <= 'Z') digit = *p - 'A' + 10;
        if (digit >= base) break;
        const auto d = static_cast<unsigned long long>(digit);
        if (overflow || value > (limit - d) / wide_base)
            overflow = true;
        else
            value = value * wide_base + d;
    }
    if (p == digits) return {first, std::errc::invalid_argument};
    if (overflow) return {p, std::errc::result_out_of_range};
    out = static_cast<T>(negative ? 0 - value : value);
    return {p, std::errc()};
}

}  // namespace evermore
