#pragma once
// Ladefrage "Load this game?" (Slice 1, Schritt S3): nach B auf einem gültigen Platz im Lademenü. Name, LV, Exp und
// HP von Junge und Hund, die vier Währungen, Porträts und Symbole als Sprites, Ja/Nein.
//
// Herleitung am Spielcode (secret-of-evermore-re docs/save.md):
//   $8DCB5C  Ausblenden ($8EE53B), Spiegel leeren ($8CB3B2), $8DD628 mit $C5:2200, Einblenden, $8DDBCC
//   $8DD628  neun Fenster und ein Rahmen (1, 4, 17x22), Texte: Titel, "Lv:/Exp:/HP:" zweimal, "Yes/No", die Namen,
//            rechtsbündig LV ($09D), Exp ($09A, 3 Byte), HP ($06E) des Jungen, LV ($0DE), Exp ($0DB), HP ($0AF) des
//            Hundes und die Währungen ($0FC, $0FF, $102, $105, je 3 Byte), Zeilenwechsel über $8CA761
//   $8DDBCC  Paletten ($90CFDB: $AA70, $AAD0, $AD10, Hund nach Gestalt aus $8DDC72), je Bild Porträts ($8DDC80:
//            Junge $CB:0165, Hund aus $8DDCD0), Symbole ($8DDCE5, $D1:46CA ...), Cursor ($8DDD48, $CD:3CBE), dann
//            $0104 & $CF00: Richtung wechselt Ja/Nein ($0D0F, Geräusch 3), B auf Ja lädt (Geräusch $12, Übertrag
//            gesetzt), B auf Nein oder Y zurück ins Menü.
// Zustand mit Bedeutung hier; das Bild baut scene/load_confirm_snes.h. Tasten wie in der Namenseingabe: im Bild
// danach ausgewertet.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "save/sram.h"
#include "scene/name_entry.h"
#include "scene/pad.h"
#include "text/window.h"

namespace evermore {

struct LoadConfirmData {
    std::vector<std::uint8_t> title;   // $C5:2200 "Load this game?"
    std::vector<std::uint8_t> labels;  // $C5:223A "Lv:\nExp:\nHP:"
    std::vector<std::uint8_t> yes_no;  // $C5:2247 "Yes\nNo"
    // Hund je Gestalt / 2: Metasprite ($8DDCD0, 3 Byte) und OBJ-Palette ($8DDC72, Wort in Bank $90); 0 = keiner.
    static constexpr int kDogForms = 7;
    std::array<std::uint32_t, kDogForms> dog_metasprite{};
    std::array<std::uint16_t, kDogForms> dog_palette{};
};
LoadConfirmData extract_load_confirm(Bytes rom);

// Was die Ladefrage aus einem Platz zeigt.
struct ConfirmSummary {
    std::vector<std::uint8_t> boy, dog;
    std::uint32_t boy_level = 0, boy_exp = 0, boy_hp = 0;
    std::uint32_t dog_level = 0, dog_exp = 0, dog_hp = 0;
    std::array<std::uint32_t, 4> money{};
    int dog_form = 0;  // Platz +$2E7 (Gestalt des Hundes, gerade Werte)
    int map = 0;       // Platz +$111 ($0ADB, Karte des Spielstands)
};
ConfirmSummary confirm_summary(const Sram& sram, int slot);

class LoadConfirmState {
public:
    enum class Choice : std::uint8_t { None, Yes, No };
    // Fensterinhalt: Titel, Beschriftungen und Zahlen von Junge und Hund, Währungen, Ja/Nein, Namen.
    enum Win : std::uint8_t {
        Title,
        BoyLabels,
        BoyNumbers,
        DogLabels,
        DogNumbers,
        Money,
        YesNo,
        BoyName,
        DogName,
        kWins
    };
    // Takt, am Orakel gemessen (menu_b): Einblenden und die ersten Paletten kFadeAfter Bilder nach dem Aufbau, die
    // Schleife ein Bild später.
    static constexpr int kFadeAfter = 3;
    static constexpr int kLoopAfter = 4;

    LoadConfirmState(const NameEntryData& base, const LoadConfirmData& data, const Sram& sram, int slot,
                     int first_frame);
    void step(std::uint16_t buttons);

    int frame() const { return frame_; }
    int first_frame() const { return first_; }
    int slot() const { return slot_; }
    const ConfirmSummary& summary() const { return sum_; }
    const std::array<TextWindow, kWins>& windows() const { return windows_; }
    bool looping() const { return frame_ - 1 >= first_ + kLoopAfter && choice_ == Choice::None; }
    // Fertig: nach der Wahl ausgeblendet; ein Bild nach dem ersten schwarzen, damit der Ablauf es noch zeigt.
    bool done() const { return done_; }
    bool on_no() const { return no_; }
    int brightness() const { return brightness_; }
    bool blank() const { return blank_; }
    Choice choice() const { return choice_; }
    int sound() const { return sound_; }

private:
    void build_windows(const NameEntryData& base, const LoadConfirmData& d);
    TextWindow& win(Win w) { return windows_[static_cast<std::size_t>(w)]; }

    int frame_ = 0, first_ = 0, slot_ = 0;
    ConfirmSummary sum_;
    std::array<TextWindow, kWins> windows_;
    bool no_ = false;  // $0D0F = 2
    int fade_in_ = -1;
    int brightness_ = 0;
    bool blank_ = true;
    Choice choice_ = Choice::None;
    int chosen_at_ = -1;
    bool done_ = false;
    int sound_ = 0;
    PadLatch latch_;
    std::uint16_t pending_ = 0;  // im letzten Bild abgefragt, die NMI-Abfrage legt es in $0104
};

}  // namespace evermore
