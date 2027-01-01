#pragma once
// Entries of the internal menu (re/menu.h from anvil, playbook handbook section 37), in the tabs of the family standard
// (re/menu_standard.h) plus Developer. The slot tab stands first and belongs to the game (ui/internal_menu.h). Also the
// ini of the engine as the store of the menu.
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "re/menu.h"
#include "scene/party_cheats.h"

namespace evermore::debug {

struct PartyCheatRow {
    const char* id;
    const char* label;
    const char* confirmation;
    PartyCheat cheat;
};

inline constexpr std::array<PartyCheatRow, 9> kPartyCheatRows{{
    {"give_everything", "Give everything", "Everything granted", PartyCheat::Everything},
    {"give_beads", "99 call beads", "99 call beads granted", PartyCheat::CallBeads},
    {"give_money", "99999 of each currency", "99999 of each currency granted", PartyCheat::Money},
    {"gear_act1", "Best gear for Act 1", "Act 1 gear equipped", PartyCheat::Act1},
    {"gear_act2", "Best gear for Act 2", "Act 2 gear equipped", PartyCheat::Act2},
    {"gear_act3", "Best gear for Act 3", "Act 3 gear equipped", PartyCheat::Act3},
    {"gear_act4", "Best gear for Act 4", "Act 4 gear equipped", PartyCheat::Act4},
    {"raise_levels", "Raise party by 10 levels", "Party gained up to 10 levels. HP full.", PartyCheat::Levels},
    {"give_jaguar_ring", "Give Jaguar Ring", "Jaguar Ring granted", PartyCheat::JaguarRing},
}};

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

// evermore.ini über GetPrivateProfileString/WritePrivateProfileString: unbekannte Schlüssel bleiben stehen. Rows
// the launcher offers too are written to launcher.ini in the same folder.
re::menu::Store ini_store(const std::wstring& ini);

}  // namespace evermore::debug
