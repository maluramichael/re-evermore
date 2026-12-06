#pragma once
// Befehle des Startskripts von Karte 97 (Titelszene, $93:E48C): die gemeinsamen Befehle (script/ops.h) mit der Karte
// als Wirt für die Kartenobjekte, dazu der Ton als Zustand (TitleSound). Das Titelskript wartet nirgends selbst auf
// Bilder; die Wartestellen laufen daher sofort weiter. Die Figurenbefehle stehen in scene/title_script_actors.h.
#include <cstdint>
#include <vector>

#include "scene/field.h"
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

// Befehl an den Tontreiber wie $8C84F1 ihn schickt: Kommando und Parameter (secret-of-evermore-re docs/audio.md,
// "Command protocol": $04 Klang, $16 feste Stereolage, $1A alle Stimmen aus, $1C Stimmen aus nach Parameter, $28
// Musiklautstärke, $2A Tempo, $30 Klangparameter).
struct SoundCommand {
    std::uint8_t command = 0;
    std::uint16_t param = 0;
    bool operator==(const SoundCommand&) const = default;
};

// Ton der Titelszene als Zustand: Musiklautstärke $9A, Blendschritt $9B (je Durchlauf, mit Vorzeichen), das zuletzt
// verlangte Lied und die Befehle des laufenden Takts in ihrer Reihenfolge. Bis engine/audio Befehle annimmt, hält die
// Szene sie hier fest.
struct TitleSound {
    static constexpr std::uint8_t kSfx = 0x04, kKeyOffAll = 0x1A, kKeyOff = 0x1C, kVolume = 0x28;
    static constexpr std::uint8_t kPanning = 0x16, kTempo = 0x2A, kNoop = 0x2C, kSfxParams = 0x30;
    std::uint8_t volume = 0;   // $9A
    std::uint8_t fade = 0;     // $9B, Bit 7 = leiser
    int song = -1;             // Lied aus MUSIC ($8C87E0, wie der Treiber zählt: Lied 1 = 0), -1 = keins
    bool faded_out = false;    // Musik ausgeblendet und abgeschaltet ($8C89B7 oder $8EE563), bis zum nächsten MUSIC
    std::uint8_t counter = 1;  // $9F, Zähler des zuletzt gesendeten Kommandos (Port 2)
    std::vector<SoundCommand> out;

    void send(std::uint8_t command, std::uint16_t param);
    // $8C89B7, einmal je Durchlauf der Hauptschleife: Lautstärke um $9B weiter, am Ende alle Stimmen aus.
    void tick();
};

class TitleHost final : public script::ScriptHost {
public:
    TitleHost(Field& field, script::Vm& vm) : field_(field), vm_(vm) {}
    void set_object(int index, std::uint16_t target, bool immediate) override;
    int object_count() const override;
    bool object_at_target(int index) const override;
    // Was das Titelskript nicht braucht, hält die VM an (Vm::error), statt still weiterzulaufen. Was es braucht,
    // bleibt bei den Vorgaben: Ebenen ($82/$83) und Bild abschalten (Übergabe an die Namenseingabe, $93:E77A) baut
    // die Titelszene selbst (boot.cpp), dort laufen sie sofort weiter.
    void wait_frame(std::function<void()> then) override;
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void show_text(int id) override;
    void clear_text() override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;
    // Farbblende $97 (gemeinsamer Befehl) geht an die Figuren der Szene (TitleActors::color_fade).
    void color_fade(const ColorFade& f) override;
    std::function<void(const ColorFade&)> on_color_fade;

private:
    void unsupported(const char* what) const;
    Field& field_;
    script::Vm& vm_;
};

// host und sound müssen länger leben als die VM-Handler. Die Tonbefehle ($30, $31, $33, $59, $86) ersetzen die
// gemeinsamen, damit die Szene die Treiberbefehle selbst festhält.
void install_title_ops(script::Vm& vm, TitleHost& host, TitleSound& sound);

}  // namespace evermore
