#pragma once
// Weapons, equipment and formulas in the ROM, as combat rules (engine/combat), ring menu (engine/menu) and scene read
// them.
#include <cstdint>

namespace evermore {

constexpr std::uint32_t kItemData = 0xC40000;            // data records; the pointers of the tables point here
constexpr std::uint32_t kWeaponRecords = 0xC43EB4;       // pointer per weapon
constexpr std::uint32_t kAmmoRecords = 0xC43ECE;         // pointer per ammunition sort
constexpr std::uint32_t kWeaponOwnedAddress = 0xC5000A;  // per weapon the address of the owned word
constexpr std::uint32_t kWeaponOwnedMask = 0xC50026;     // and its bit
constexpr std::uint32_t kWeaponClasses = 0xC50042;       // word per weapon: 0, 2, 4, for the bazooka 6
constexpr std::uint32_t kFormulaNames = 0xC5036F;        // word per formula: text in bank $C5
constexpr std::uint16_t kBazooka = 0x1A;                 // number of the bazooka ($0ABA): shoots ammunition

}  // namespace evermore
