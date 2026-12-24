#pragma once
// UTF-8 <-> wchar_t (Windows: UTF-16, sonst UTF-32): Windows-Pfade und -Texte sind UTF-16, Protokoll, ROM-Texte und
// Fehlertexte UTF-8. Liegt in core, damit auch untere Schichten (gfx, rom) umwandeln können, ohne platform einzubinden.
#include <string>
#include "re/string_view.h"

namespace evermore {

std::wstring widen(re::string_view utf8);
std::string narrow(re::wstring_view wide);

}  // namespace evermore
