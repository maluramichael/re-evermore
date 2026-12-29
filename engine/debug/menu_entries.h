#pragma once
// Einträge des internen Menüs von evermore (re/menu.h aus anvil, HANDBUCH.md Abschnitt 37): Grafik, Steuerung,
// Sprache, Entwickler. Der Reiter Spielstände steht davor und gehört dem Spiel (ui/internal_menu.h). Dazu die ini der
// Engine als Speicher des Menüs.
#include <string>
#include <string_view>
#include <vector>

#include "re/menu.h"

namespace evermore::debug {

const std::vector<const char*>& default_languages();
// languages: wählbare Sprachen der Dialoge, die erste ist die der geladenen ROM; muss länger leben als das Menü.
std::vector<re::menu::Entry> menu_entries(const std::vector<const char*>& languages = default_languages());

// Wert der Zeile "renderer" (Anzeige, nicht änderbar) zum Namen aus Window::renderer(): Direct3D 9, GDI, SDL2, sonst
// "noch keiner" (Fenster ohne Bildausgabe).
int renderer_choice(const std::string& name);

// Beschriftung einer Zeile, eines Wertes oder eines Reiters (Englisch, Europe): der Anfang der Sprachschnittstelle.
std::string menu_label(std::string_view id);

// Line about the selected row, empty for most.
std::string menu_hint(std::string_view id);

// evermore.ini über GetPrivateProfileString/WritePrivateProfileString: unbekannte Schlüssel bleiben stehen.
re::menu::Store ini_store(const std::wstring& ini);

}  // namespace evermore::debug
