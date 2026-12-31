#pragma once
// Dialogues, menu text, and names in a second edition's language (#3430): Germany, France, Spain. The
// Skripte der Europa-Fassungen sind gleich gebaut, die Text-ID der Sprache steht dort im Skript an derselben Stelle;
// only when a language has one more command, use distance from the end of the script. Maps, actors, scripts, and font
// come weiter aus der englischen ROM (docs/text.md).
#include <cstdint>
#include <filesystem>
#include <map>
#include <string_view>
#include <utility>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"

namespace evermore {

struct TextLanguage {
    const char* name = "";          // "german", "french", "spanish" (rom/rom_check.h)
    std::vector<std::uint8_t> rom;  // kopflose ROM der Sprache
    // Script starts as file offsets, English -> this language, ascending.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> scripts;
    // Menu text and names, file offsets, English -> this language.
    std::map<std::uint32_t, std::uint32_t> menu;
};

TextLanguage make_text_language(Bytes base, const char* name, std::vector<std::uint8_t> rom);
// Alle Sprachfassungen im Ordner dir, erkannt am SHA1, je Sprache eine.
std::vector<TextLanguage> find_text_languages(Bytes base, const std::filesystem::path& dir);
// Setzt text_language() auf die Sprache name, sonst (auch "english" oder leer) auf nullptr.
void select_text_language(evermore::span<const TextLanguage> languages, std::string_view name);
// Text-Bytes der Sprache zu dem Textbefehl, dessen Wort in base an der SNES-Adresse operand steht; leer, wenn die
// Sprache dort keinen solchen Befehl hat.
std::vector<std::uint8_t> language_text(const TextLanguage& lang, Bytes base, std::uint32_t operand);

// Menu text or name at Europe address snes (bank $C5) in the selected language, without the 0; empty: use the
// geladene ROM. Die Ansicht lebt, solange die Sprache geladen ist.
std::string_view translated(std::uint32_t snes);
// Like translated, as bytes with a trailing 0; use English when no translation exists.
std::vector<std::uint8_t> localized(std::vector<std::uint8_t> english, std::uint32_t snes);

// Selected language, nullptr: the language of the loaded ROM.
// TODO: one choice for the whole process; if two sessions run side by side, this belongs in GameData.
inline const TextLanguage*& text_language() {
    static const TextLanguage* chosen = nullptr;
    return chosen;
}

}  // namespace evermore
