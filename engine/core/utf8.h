#pragma once
// UTF-8 <-> UTF-16: Windows-Pfade und -Texte sind UTF-16, Protokoll, ROM-Texte und Fehlertexte UTF-8. Liegt in core,
// damit auch untere Schichten (gfx, rom) umwandeln können, ohne platform einzubinden.
#include <string>
#include <string_view>

namespace evermore {

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view utf16);

}  // namespace evermore
