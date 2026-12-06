#pragma once
// Vorspann als Szene des Ablaufs (scene/intro.h): folgt auf die Namenseingabe, läuft ohne Eingaben. Die Szene ist
// nicht kopierbar (die Skriptbefehle zeigen auf sie); ein Schnappschuss spielt deshalb wie BootStage nach.
#include <cstdint>
#include <memory>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/intro.h"

namespace evermore::game {

constexpr int kIntroEndMap = 70;  // Omnitopia: hier steuert der Spieler nach dem Vorspann den Jungen

class IntroStage final : public Scene {
public:
    // first_frame: letztes Bild der vorigen Szene; im nächsten lädt das neue Spiel Karte 49.
    // before: Bild der vorigen Szene (VRAM-Reste und Farben bleiben wie im Original).
    IntroStage(const GameData& data, int first_frame, int inherited_song, const PpuState& before);
    IntroStage(GameData&&, int, int, const PpuState&) = delete;  // hält eine Referenz auf die Daten

    SceneKind kind() const override { return SceneKind::Intro; }
    const char* name() const override { return "INTRO"; }
    int frame() const override { return scene_->frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return scene_->ppu(); }
    SceneInfo info() const override;
    int song() const override;
    std::span<const SoundCommand> sounds() const override { return sounds_; }
    // Nach dem Vorspann (IntroScene::done) oder wo der Nachbau endet (Befehl ohne Nachbau, Vm::error) geht es auf
    // Karte 70 weiter (kIntroEndMap), statt dass das Bild still stehen bleibt.
    SceneExit exit() const override;
    std::unique_ptr<Scene> clone() const override;

    const IntroScene& scene() const { return *scene_; }

private:
    const GameData& data_;
    int first_frame_ = 0, inherited_song_ = 0, steps_ = 0;
    std::vector<SoundCommand> sounds_;  // Kommandos der Szene (IntroScene::apu_commands), gespiegelt
    bool logged_ = false;               // Ende des Nachbaus schon im Protokoll
    PpuState before_;
    std::unique_ptr<IntroScene> scene_;
};

}  // namespace evermore::game
