#include "scene/built_message.h"

#include <algorithm>
#include <string>

#include "core/bytes.h"
#include "core/item_tables.h"
#include "script/memory.h"
#include "script/text_box.h"
#include "text/language.h"
#include "text/number.h"

namespace evermore {
namespace {

constexpr std::uint16_t kFirstBuffer = 0x3074, kBufferSize = 0x40, kBuffersEnd = 0x3274;
constexpr std::uint32_t kTextBank = 0xC50000;
constexpr std::uint32_t kDogAttackText = 0xC51DC3, kWeaponLevelText = 0xC51DD9, kReachesText = 0xC51DE8;
constexpr std::uint32_t kReceivedText = 0xC51E04, kFormulaLevelText = 0xC51DF8;
constexpr std::uint32_t kFormulaNames = 0xC5036F;
constexpr std::uint32_t kEmptyText = 0xC5074E;
constexpr std::uint32_t kCurrencyNames = 0x8F86DA;  // a 24 bit pointer each
constexpr std::uint8_t kLastCurrency = 9;

std::string text_at(const combat::CombatRom& rom, std::uint32_t snes) {
    if (const std::string_view other = translated(snes); !other.empty()) return std::string(other);
    std::string out;
    for (char c = 0; out.size() < kBufferSize && (c = static_cast<char>(rom.word(snes) & 0xFF)) != 0; ++snes) out += c;
    return out;
}

std::string name_at(Bytes wram, std::size_t at) {
    std::string out;
    while (out.size() < kBufferSize && wram[at] != 0) out += static_cast<char>(wram[at++]);
    return out;
}

void send(evermore::span<std::uint8_t> wram, const std::string& text) {
    std::uint16_t buffer = peek_u16(wram, kMessageBuffer);
    // The original sets the pointer when it starts ($8EE4D0), here the first message does.
    if (buffer < kFirstBuffer || buffer >= kBuffersEnd || (buffer - kFirstBuffer) % kBufferSize != 0)
        buffer = kFirstBuffer;
    const auto next = static_cast<std::uint16_t>(buffer + kBufferSize);
    write_u16(wram, kMessageBuffer, next < kBuffersEnd ? next : kFirstBuffer);
    // The original writes longer texts into the next buffer; here they end with their own.
    const std::size_t n = std::min<std::size_t>(text.size(), kBufferSize - 1u);
    std::copy_n(text.begin(), n, wram.begin() + buffer);
    wram[buffer + n] = 0;
    script::append_message(wram, script::kBuiltMessage | buffer);
}

}  // namespace

void weapon_level_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t weapon,
                          std::uint16_t level) {
    const std::uint32_t record = kItemData + rom.word(kWeaponRecords + weapon);
    send(wram, text_at(rom, kTextBank + rom.word(record + 2)) + text_at(rom, kWeaponLevelText) + std::to_string(level));
}

void dog_attack_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t level) {
    send(wram, text_at(rom, kDogAttackText) + std::to_string(level));
}

void money_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t amount,
                   std::uint8_t currency) {
    const std::uint32_t entry = kCurrencyNames + std::min(currency, kLastCurrency);
    send(wram, text_at(rom, kReceivedText) + game_number(amount) + " " + text_at(rom, kTextBank + rom.word(entry)));
}

void party_level_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who,
                         std::uint16_t level) {
    const std::size_t name = who == combat::PartyMember::Boy ? script::kBoyName : script::kDogName;
    send(wram, name_at(wram, name) + text_at(rom, kReachesText) + game_number(level));
}

void formula_level_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t formula,
                           std::uint16_t level) {
    write_u16(wram, script::kMessageHead, 0);  // $8CC8B9
    write_u16(wram, script::kMessageTail, 0);
    write_u16(wram, script::kMessageTimer, peek_u16(wram, script::kMessageTimer) & 0x8000);
    script::append_message(wram, kEmptyText);  // $91CC89: the original sends an empty message first
    send(wram, text_at(rom, kTextBank + rom.word(kFormulaNames + formula)) + text_at(rom, kFormulaLevelText) +
                   std::to_string(level));
}

}  // namespace evermore
