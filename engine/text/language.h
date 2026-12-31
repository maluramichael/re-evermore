#pragma once
// Dialogues, menu text, and names in a second edition's language (#3430): Germany, France, Spain. The
// European editions share a script layout, with each language's text ID in the same position.
// If a language has one more command, use distance from the end of the script. Maps, actors, scripts, and font
// still come from the English ROM (docs/text.md).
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
    std::vector<std::uint8_t> rom;  // headerless ROM for the language
    // Script starts as file offsets, English -> this language, ascending.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> scripts;
    // Menu text and names, file offsets, English -> this language.
    std::map<std::uint32_t, std::uint32_t> menu;
};

TextLanguage make_text_language(Bytes base, const char* name, std::vector<std::uint8_t> rom);
// Load the language editions in dir, one per language, identified by SHA1.
std::vector<TextLanguage> find_text_languages(Bytes base, const std::filesystem::path& dir);
// Set text_language() to name, or to nullptr for "english", an empty name, or an unknown language.
void select_text_language(evermore::span<const TextLanguage> languages, std::string_view name);
// Translated bytes for the command whose word is at SNES address operand in base. Empty if the selected language
// has no such command there.
std::vector<std::uint8_t> language_text(const TextLanguage& lang, Bytes base, std::uint32_t operand);

// Menu text or name at Europe address snes (bank $C5) in the selected language, without the 0; empty: use the
// loaded ROM. The view is valid while the language is loaded.
std::string_view translated(std::uint32_t snes);
// Like translated, as bytes with a trailing 0; use English when no translation exists.
std::vector<std::uint8_t> localized(std::vector<std::uint8_t> english, std::uint32_t snes);

// Selected language, nullptr: the language of the loaded ROM.
// A process-wide choice belongs in GameData if two sessions can run side by side.
inline const TextLanguage*& text_language() {
    static const TextLanguage* chosen = nullptr;
    return chosen;
}

}  // namespace evermore
