#pragma once
// Dialoge, Menütexte und Namen in der Sprache einer zweiten Fassung (#3430): Deutschland, Frankreich, Spanien. Die
// Skripte der Europa-Fassungen sind gleich gebaut, die Text-ID der Sprache steht dort im Skript an derselben Stelle;
// nur wo eine Sprache einen Befehl mehr hat, zählt der Abstand vom Skriptende. Karten, Figuren, Skripte und Font kommen
// weiter aus der englischen ROM (docs/text.md).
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
    // Skriptanfänge als Dateioffsets, englisch -> diese Sprache, aufsteigend.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> scripts;
    // Menütexte und Namen, Dateioffsets, englisch -> diese Sprache.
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

// Menütext oder Name an der Europa-Adresse snes (Bank $C5) in der gewählten Sprache, ohne die 0; leer: dort gilt die
// geladene ROM. Die Ansicht lebt, solange die Sprache geladen ist.
std::string_view translated(std::uint32_t snes);
// Wie translated, als Bytes mit abschließender 0; ohne Übersetzung english.
std::vector<std::uint8_t> localized(std::vector<std::uint8_t> english, std::uint32_t snes);

// Die gewählte Sprache, nullptr: die der geladenen ROM.
// ponytail: eine Wahl für den ganzen Prozess; laufen je zwei Sitzungen nebeneinander, gehört sie in GameData.
inline const TextLanguage*& text_language() {
    static const TextLanguage* chosen = nullptr;
    return chosen;
}

}  // namespace evermore
