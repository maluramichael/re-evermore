#include "save/sram.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include "core/bytes.h"

namespace evermore {

namespace {
constexpr std::size_t kTextRoom = 0x24;
// The four original slots end at $0CC6. Keep optional positions in the unused tail of the same SRAM file.
constexpr std::uint32_t kPositionMagic = 0x31534F50;  // POS1
constexpr std::size_t kPositionRecordSize = 16, kPositionBase = kSramSize - kSaveSlots * kPositionRecordSize;
constexpr std::size_t kPositionSlotSum = 4, kPositionRecordSum = 6, kPositionData = 8;
constexpr std::size_t kSavedPointSize = 4, kSavedY = 2;

std::size_t position_record(int slot) {
    return kPositionBase + static_cast<std::size_t>(slot) * kPositionRecordSize;
}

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
    const std::size_t at = position_record(k);
    if (peek_u32(bytes, at) == kPositionMagic && read_u16(bytes, at + kPositionSlotSum) == save_checksum(s.data)) {
        const Bytes points(bytes.data() + at + kPositionData, kPositionRecordSize - kPositionData);
        if (read_u16(bytes, at + kPositionRecordSum) == save_checksum(points)) {
            s.position.emplace();
            for (std::size_t i = 0; i < s.position->size(); ++i)
                (*s.position)[i] = {read_u16(points, i * kSavedPointSize),
                                    read_u16(points, i * kSavedPointSize + kSavedY)};
        }
    }
    return s;
}

void Sram::put_slot(int k, const SaveSlot& s) {
    check_slot(k);
    const std::size_t o = kSlotOffset[static_cast<std::size_t>(k)];
    std::copy(s.data.begin(), s.data.end(), bytes.begin() + static_cast<std::ptrdiff_t>(o + 2));
    const std::uint16_t c = save_checksum(s.data);
    bytes[o] = static_cast<std::uint8_t>(c & 0xFF);
    bytes[o + 1] = static_cast<std::uint8_t>(c >> 8);
    const std::size_t at = position_record(k);
    if (s.position) {
        write_u32(bytes, at, kPositionMagic);
        write_u16(bytes, at + kPositionSlotSum, c);
        for (std::size_t i = 0; i < s.position->size(); ++i) {
            const std::size_t point = at + kPositionData + i * kSavedPointSize;
            write_u16(bytes, point, (*s.position)[i].x);
            write_u16(bytes, point + kSavedY, (*s.position)[i].y);
        }
        const Bytes points(bytes.data() + at + kPositionData, kPositionRecordSize - kPositionData);
        write_u16(bytes, at + kPositionRecordSum, save_checksum(points));
    } else if (peek_u32(bytes, at) == kPositionMagic) {
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), kPositionRecordSize, std::uint8_t{0});
    }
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

namespace {

// Platz <-> Spielzustand ($8DAF89 schreibt, $8DB2B1 liest zurück): Versatz im Platz, WRAM-Adresse, Länge.
struct SlotField {
    std::size_t at, ram, size;
};
constexpr std::array<SlotField, 18> kSlotFields = {{{0x06E, 0x4EB3, 2},
                                                    {0x070, 0x4ECF, 0x18},
                                                    {0x088, 0x4F23, 6},
                                                    {0x08E, 0x0A35, 2},
                                                    {0x090, 0x0A3F, 0x0D},
                                                    {0x09D, 0x0A50, 4},
                                                    {0x0AF, 0x4F61, 2},
                                                    {0x0B1, 0x4F7D, 0x18},
                                                    {0x0C9, 0x4FD1, 6},
                                                    {0x0CF, 0x0A7F, 2},
                                                    {0x0D1, 0x0A89, 0x0D},
                                                    {0x0DE, 0x0A9A, 4},
                                                    {0x0F0, 0x0ABA, 0x65},
                                                    {0x155, 0x2F52, 0xA2},
                                                    {0x1F7, 0x2258, 0x92},
                                                    {0x289, 0x22FF, 0x5C},
                                                    {0x2E5, 0x2361, 0x2C},
                                                    {0x311, 0x2513, 0x20}}};
// $8DAF89 reads open bus ($4F) at $30:4F29 and $30:4FD7. On load, $8DB358-$8DB3FE
// write to bank $30, leaving the party's transient fields in bank $7E untouched.
constexpr std::array<std::size_t, 2> kOpenBusSlotOffsets = {0x0A1, 0x0E2};
constexpr std::size_t kOpenBusBytes = 0x0E;
constexpr std::size_t kTextMost = 0x23, kNameDog = 0x2234, kNameBoy = 0x2210;
constexpr std::size_t kSlotBoy = 0x026, kSlotDog = 0x04A;

}  // namespace

void capture_slot(SaveSlot& slot, Bytes wram, const std::vector<std::uint8_t>& location) {
    slot.position.reset();
    for (const SlotField& f : kSlotFields)
        for (std::size_t i = 0; i < f.size && f.ram + i < wram.size(); ++i) slot.data[f.at - 2 + i] = wram[f.ram + i];
    for (const std::size_t offset : kOpenBusSlotOffsets)
        std::fill_n(slot.data.begin() + static_cast<std::ptrdiff_t>(offset - 2), kOpenBusBytes, std::uint8_t{0x4F});
    const auto text = [&](std::size_t from) {
        std::vector<std::uint8_t> out;
        for (; from < wram.size() && wram[from] != 0 && out.size() < kTextMost; ++from) out.push_back(wram[from]);
        return out;
    };
    std::vector<std::uint8_t> place = location;
    if (!place.empty() && place.back() == 0) place.pop_back();
    slot.set_location(place);
    slot.set_boy(text(kNameBoy));
    slot.set_dog(text(kNameDog));
}

void restore_slot(const SaveSlot& slot, evermore::span<std::uint8_t> wram) {
    for (const SlotField& f : kSlotFields)
        for (std::size_t i = 0; i < f.size && f.ram + i < wram.size(); ++i) wram[f.ram + i] = slot.data[f.at - 2 + i];
    // Namen bis einschließlich der 0 ($80B148), dahinter bleibt stehen, was im Speicher war.
    const auto name = [&](std::size_t from, std::size_t to) {
        for (std::size_t i = 0; i < kTextRoom; ++i) {
            wram[to + i] = slot.data[from - 2 + i];
            if (slot.data[from - 2 + i] == 0) break;
        }
    };
    name(kSlotBoy, kNameBoy);
    name(kSlotDog, kNameDog);
}

void save_sram(const std::filesystem::path& path, const Sram& sram) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(sram.bytes.data()), static_cast<std::streamsize>(sram.bytes.size()));
    if (!f) throw std::runtime_error("Spielstand: " + path.string() + " nicht schreibbar");
}

}  // namespace evermore
