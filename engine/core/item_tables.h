#pragma once
// Waffen, Ausrüstung und Formeln in der ROM, so wie Kampfregeln (engine/combat), Ringmenü (engine/menu) und Szene sie
// lesen.
#include <cstdint>

namespace evermore {

constexpr std::uint32_t kItemData = 0xC40000;            // Datensätze; die Zeiger der Tabellen zeigen hierher
constexpr std::uint32_t kWeaponRecords = 0xC43EB4;       // Zeiger je Waffe
constexpr std::uint32_t kAmmoRecords = 0xC43ECE;         // Zeiger je Munitionssorte
constexpr std::uint32_t kWeaponOwnedAddress = 0xC5000A;  // je Waffe die Adresse des Besitzworts
constexpr std::uint32_t kWeaponOwnedMask = 0xC50026;     // und sein Bit
constexpr std::uint32_t kWeaponClasses = 0xC50042;       // Wort je Waffe: 0, 2, 4, bei der Bazooka 6
constexpr std::uint32_t kFormulaNames = 0xC5036F;        // Wort je Formel: Text in Bank $C5
constexpr std::uint16_t kBazooka = 0x1A;                 // Nummer der Bazooka ($0ABA): schießt Munition

}  // namespace evermore
