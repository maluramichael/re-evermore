#include "save/sram.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace evermore {

namespace {
constexpr std::size_t kTextRoom = 0x24;

void check_slot(int k) {
    if (k < 0 || k >= kSaveSlots) throw std::out_of_range("Spielstand: Platz " + std::to_string(k));
}
}  // namespace

std::uint16_t save_checksum(Bytes data) {
    unsigned a = 0x16FF, carry = 0;
    for (std::size_t i = 0; i < data.size(); ++i) {
        if (i) {
            carry = (a >> 15) & 1;
            a = (a << 1) & 0xFFFF;
        }
        const unsigned s = (a & 0xFF) + data[i] + carry;
        a = (a & 0xFF00) | (s & 0xFF);
        carry = s >> 8;
    }
    return static_cast<std::uint16_t>(a);
}

std::vector<std::uint8_t> SaveSlot::text(std::size_t slot_offset) const {
    const auto first = data.begin() + static_cast<std::ptrdiff_t>(slot_offset - 2);
    const auto last = first + static_cast<std::ptrdiff_t>(kTextRoom);
    return std::vector<std::uint8_t>(first, std::find(first, last, std::uint8_t{0}));
}

void SaveSlot::set_text(std::size_t slot_offset, const std::vector<std::uint8_t>& s) {
    if (s.size() + 1 > kTextRoom) throw std::length_error("Spielstand: Text länger als 35 Zeichen");
    std::copy(s.begin(), s.end(), data.begin() + static_cast<std::ptrdiff_t>(slot_offset - 2));
    data[slot_offset - 2 + s.size()] = 0;
}

std::uint16_t Sram::stored_checksum(int k) const {
    check_slot(k);
    const std::size_t o = kSlotOffset[static_cast<std::size_t>(k)];
    return static_cast<std::uint16_t>(bytes[o] | bytes[o + 1] << 8);
}

bool Sram::slot_valid(int k) const {
    const SaveSlot s = slot(k);
    return save_checksum(s.data) == stored_checksum(k);
}

SaveSlot Sram::slot(int k) const {
    check_slot(k);
    SaveSlot s;
    const auto first = bytes.begin() + static_cast<std::ptrdiff_t>(kSlotOffset[static_cast<std::size_t>(k)] + 2);
    std::copy(first, first + static_cast<std::ptrdiff_t>(kSlotData), s.data.begin());
    return s;
}

void Sram::put_slot(int k, const SaveSlot& s) {
    check_slot(k);
    const std::size_t o = kSlotOffset[static_cast<std::size_t>(k)];
    std::copy(s.data.begin(), s.data.end(), bytes.begin() + static_cast<std::ptrdiff_t>(o + 2));
    const std::uint16_t c = save_checksum(s.data);
    bytes[o] = static_cast<std::uint8_t>(c & 0xFF);
    bytes[o + 1] = static_cast<std::uint8_t>(c >> 8);
}

Sram load_sram(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Spielstand: " + path.string() + " nicht lesbar");
    const std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    if (d.size() != kSramSize) throw std::runtime_error("Spielstand: " + path.string() + " ist nicht 8 KiB groß");
    Sram s;
    std::transform(d.begin(), d.end(), s.bytes.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
    return s;
}

void save_sram(const std::filesystem::path& path, const Sram& sram) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(sram.bytes.data()), static_cast<std::streamsize>(sram.bytes.size()));
    if (!f) throw std::runtime_error("Spielstand: " + path.string() + " nicht schreibbar");
}

}  // namespace evermore
