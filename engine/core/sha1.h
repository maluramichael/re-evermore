#pragma once
// SHA1, computed here (bcrypt does not exist on Windows XP). Only to recognise the ROM version, not for
// security.
#include <cstddef>
#include <cstdint>
#include <string>

namespace evermore {

// Hex representation in lower case (40 characters).
std::string sha1_hex(const std::uint8_t* data, std::size_t size);

}  // namespace evermore
