#pragma once
// Einträge des internen Menüs von evermore (common/include/re/menu.h, HANDBUCH.md Abschnitt 37): Grafik, Steuerung,
// Sprache, Entwickler. Der Reiter Spielstände steht davor und gehört dem Spiel (ui/internal_menu.h). Dazu die ini der
// Engine als Speicher des Menüs.
#include <string>
#include <string_view>
#include <vector>

#include "re/menu.h"

namespace evermore::debug {

std::vector<re::menu::Entry> menu_entries();

// Beschriftung einer Zeile, eines Wertes oder eines Reiters (Englisch, Europe): der Anfang der Sprachschnittstelle.
std::string menu_label(std::string_view id);

// evermore.ini über GetPrivateProfileString/WritePrivateProfileString: unbekannte Schlüssel bleiben stehen.
re::menu::Store ini_store(const std::wstring& ini);

}  // namespace evermore::debug
