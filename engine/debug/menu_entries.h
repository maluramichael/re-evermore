#pragma once
// Einträge des internen Menüs von evermore (staging/include/re/menu.h, HANDBUCH.md Abschnitt 37): nur, was die Engine
// heute aus evermore.ini liest. Der Reiter Spielstände ist das Menü der Plätze (slot_menu.h) und öffnet mit der
// Menütaste; die neue Oberfläche dazu ist #3769. Dazu die ini der Engine als Speicher des Menüs.
#include <string>
#include <vector>

#include "re/menu.h"

namespace evermore::debug {

std::vector<re::menu::Entry> menu_entries();

// evermore.ini über GetPrivateProfileString/WritePrivateProfileString: unbekannte Schlüssel bleiben stehen.
re::menu::Store ini_store(const std::wstring& ini);

}  // namespace evermore::debug
