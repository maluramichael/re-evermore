#pragma once
// Grundtypen des Betriebssystems für Fenster, Eingabe und Zeit. Unter Windows sind es die Win32-Typen (windows.h), auf
// macOS (SDL2 über anvil::sdl, engine/platform/window_sdl.cpp) kleine Gegenstücke mit denselben Namen und Werten: die
// VK_*-Codes stammen aus re/vk.h (anvil), anvil bildet die SDL-Tasten darauf ab (re::sdl::vk_from_key). So bleibt der
// Code der Spielschleife, der Tasten und der Menüs für beide Plattformen derselbe; Plattformcode steht nur in
// window.cpp / window_sdl.cpp, audio_out.cpp / audio_out_sdl.cpp, win32_util.cpp / util_posix.cpp, ini.cpp /
// ini_posix.cpp, clock.cpp (beides) und den Presentern (nur Windows).
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdint>

#include "re/vk.h"

using DWORD = std::uint32_t;
using UINT = unsigned int;
using BOOL = int;

// Fensterkennung für Prüfungen und die Tastenablage. Unter SDL ein SDL_Window*.
using HWND = void*;

// Virtual-Key-Codes wie unter Windows: das Spiel indiziert gehaltene Tasten damit (Buchstaben und Ziffern sind ihre
// ASCII-Großbuchstaben).
constexpr int VK_BACK = re::kVkBack;
constexpr int VK_TAB = re::kVkTab;
constexpr int VK_RETURN = re::kVkReturn;
constexpr int VK_SHIFT = re::kVkShift;
constexpr int VK_CONTROL = re::kVkControl;
constexpr int VK_MENU = re::kVkMenu;
constexpr int VK_ESCAPE = re::kVkEscape;
constexpr int VK_SPACE = re::kVkSpace;
constexpr int VK_PRIOR = re::kVkPrior;
constexpr int VK_NEXT = re::kVkNext;
constexpr int VK_END = re::kVkEnd;
constexpr int VK_HOME = re::kVkHome;
constexpr int VK_LEFT = re::kVkLeft;
constexpr int VK_UP = re::kVkUp;
constexpr int VK_RIGHT = re::kVkRight;
constexpr int VK_DOWN = re::kVkDown;
constexpr int VK_INSERT = re::kVkInsert;
constexpr int VK_DELETE = re::kVkDelete;
constexpr int VK_F1 = re::kVkF1;
constexpr int VK_F2 = re::kVkF2;
constexpr int VK_F3 = re::kVkF3;
constexpr int VK_F4 = re::kVkF4;
constexpr int VK_F5 = re::kVkF5;
constexpr int VK_F6 = re::kVkF6;
constexpr int VK_F7 = re::kVkF7;
constexpr int VK_F8 = re::kVkF8;
constexpr int VK_F9 = re::kVkF9;
constexpr int VK_F10 = re::kVkF10;
constexpr int VK_F11 = re::kVkF11;
constexpr int VK_F12 = re::kVkF12;
constexpr int VK_ADD = 0x6B;       // Ziffernblock +, anvil::sdl bildet es nicht ab (nur Windows liefert es)
constexpr int VK_SUBTRACT = 0x6D;  // Ziffernblock -
constexpr int VK_NUMPAD0 = 0x60;   // number pad 0 to 9, not mapped by anvil::sdl either
constexpr int VK_OEM_1 = re::kVkOem1;
constexpr int VK_OEM_PLUS = re::kVkOemPlus;
constexpr int VK_OEM_COMMA = re::kVkOemComma;
constexpr int VK_OEM_MINUS = re::kVkOemMinus;
constexpr int VK_OEM_PERIOD = re::kVkOemPeriod;
constexpr int VK_OEM_2 = re::kVkOem2;
constexpr int VK_OEM_3 = re::kVkOem3;
constexpr int VK_OEM_4 = re::kVkOem4;
constexpr int VK_OEM_5 = re::kVkOem5;
constexpr int VK_OEM_6 = re::kVkOem6;
constexpr int VK_OEM_7 = re::kVkOem7;

#endif
