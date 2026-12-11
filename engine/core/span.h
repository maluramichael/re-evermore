#pragma once
// Ersatz für std::span (C++20), gebaut mit v141_xp: nur, was die Engine benutzt. Wie bei std::span prüft nichts die
// Grenzen.
#include <array>
#include <cstddef>
#include <iterator>
#include <type_traits>
#include <utility>

namespace evermore {

// NOLINTBEGIN(readability-identifier-naming,google-explicit-constructor): Namen und Umwandlungen wie std::span.
inline constexpr std::size_t dynamic_extent = static_cast<std::size_t>(-1);

template <class T, std::size_t Extent = dynamic_extent>
class span;

namespace detail {

template <class T>
struct IsSpanOrArray : std::false_type {};
template <class T, std::size_t N>
struct IsSpanOrArray<span<T, N>> : std::true_type {};
template <class T, std::size_t N>
struct IsSpanOrArray<std::array<T, N>> : std::true_type {};

template <class C>
using DataElement = std::remove_pointer_t<decltype(std::data(std::declval<C&>()))>;

// Qualifizierung darf nur dazukommen (T -> const T), nie eine Basisklasse.
template <class From, class To>
using IfElement = std::enable_if_t<std::is_convertible_v<From (*)[], To (*)[]>, int>;

}  // namespace detail

template <class T, std::size_t Extent>
class span {
public:
    using element_type = T;
    using value_type = std::remove_cv_t<T>;
    using size_type = std::size_t;
    using pointer = T*;
    using reference = T&;
    using iterator = T*;
    using reverse_iterator = std::reverse_iterator<T*>;

    constexpr span() noexcept = default;
    constexpr span(T* data, std::size_t size) noexcept : data_(data), size_(size) {}

    template <std::size_t N, std::enable_if_t<Extent == dynamic_extent || Extent == N, int> = 0>
    constexpr span(T (&a)[N]) noexcept : data_(a), size_(N) {}
    template <class U, std::size_t N, std::enable_if_t<Extent == dynamic_extent || Extent == N, int> = 0,
              detail::IfElement<U, T> = 0>
    constexpr span(std::array<U, N>& a) noexcept : data_(a.data()), size_(N) {}
    template <class U, std::size_t N, std::enable_if_t<Extent == dynamic_extent || Extent == N, int> = 0,
              detail::IfElement<const U, T> = 0>
    constexpr span(const std::array<U, N>& a) noexcept : data_(a.data()), size_(N) {}

    // Jeder zusammenhängende Behälter (vector, string). Ein Temporärer nur an span<const T>.
    template <class C, std::size_t E = Extent, std::enable_if_t<E == dynamic_extent, int> = 0,
              std::enable_if_t<!detail::IsSpanOrArray<std::remove_cv_t<std::remove_reference_t<C>>>::value &&
                                   !std::is_array_v<std::remove_reference_t<C>> &&
                                   (std::is_lvalue_reference_v<C> || std::is_const_v<T>),
                               int> = 0,
              detail::IfElement<detail::DataElement<C>, T> = 0>
    constexpr span(C&& c) noexcept : data_(std::data(c)), size_(std::size(c)) {}

    template <
        class U, std::size_t N,
        std::enable_if_t<(Extent == dynamic_extent || Extent == N) && !(std::is_same_v<U, T> && N == Extent), int> = 0,
        detail::IfElement<U, T> = 0>
    constexpr span(const span<U, N>& s) noexcept : data_(s.data()), size_(s.size()) {}

    constexpr T* data() const noexcept { return data_; }
    constexpr std::size_t size() const noexcept { return size_; }
    constexpr std::size_t size_bytes() const noexcept { return size_ * sizeof(T); }
    constexpr bool empty() const noexcept { return size_ == 0; }
    constexpr T& operator[](std::size_t i) const { return data_[i]; }
    constexpr T& front() const { return data_[0]; }
    constexpr T& back() const { return data_[size_ - 1]; }
    constexpr T* begin() const noexcept { return data_; }
    constexpr T* end() const noexcept { return data_ + size_; }
    reverse_iterator rbegin() const noexcept { return reverse_iterator(end()); }
    reverse_iterator rend() const noexcept { return reverse_iterator(begin()); }

    constexpr span<T> first(std::size_t n) const { return {data_, n}; }
    constexpr span<T> last(std::size_t n) const { return {data_ + size_ - n, n}; }
    constexpr span<T> subspan(std::size_t offset, std::size_t n = dynamic_extent) const {
        return {data_ + offset, n == dynamic_extent ? size_ - offset : n};
    }

private:
    T* data_ = nullptr;
    std::size_t size_ = Extent == dynamic_extent ? 0 : Extent;
};

template <class T>
span(T*, std::size_t) -> span<T>;
template <class T, std::size_t N>
span(T (&)[N]) -> span<T>;
template <class T, std::size_t N>
span(std::array<T, N>&) -> span<T>;
template <class T, std::size_t N>
span(const std::array<T, N>&) -> span<const T>;
template <class C>
span(C&) -> span<detail::DataElement<C>>;

template <class T, std::size_t N>
span<const std::byte> as_bytes(span<T, N> s) noexcept {
    return {reinterpret_cast<const std::byte*>(s.data()), s.size_bytes()};
}

// NOLINTEND(readability-identifier-naming,google-explicit-constructor)

}  // namespace evermore
