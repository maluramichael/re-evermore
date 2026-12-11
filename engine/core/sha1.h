#pragma once
// SHA1, selbst gerechnet (bcrypt gibt es unter Windows XP nicht). Nur für die Erkennung der ROM-Fassung, nicht für
// Sicherheit.
#include <cstddef>
#include <cstdint>
#include <string>

namespace evermore {

// Kleingeschriebene Hexdarstellung (40 Zeichen).
std::string sha1_hex(const std::uint8_t* data, std::size_t size);

}  // namespace evermore
