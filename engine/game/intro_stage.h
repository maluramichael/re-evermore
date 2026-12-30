#pragma once
// Vorspann als Szene des Ablaufs (scene/intro.h): folgt auf die Namenseingabe. Die Szene ist nicht kopierbar (die
// Skriptbefehle zeigen auf sie); ein Schnappschuss spielt deshalb wie BootStage die Eingaben nach.
// After a title without START the same stage plays the demo (IntroScene::demo).
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/intro.h"

namespace evermore::game {

constexpr int kIntroEndMap = 70;  // Omnitopia: hier steuert der Spieler nach dem Vorspann den Jungen
// Wo das Original den Spieler übernimmt (Prüfpunkt 72-erste-spielbare-karte: cam_x 368, cam_y 128, Lied 23).
constexpr int kIntroEndCameraX = 368;
constexpr int kIntroEndCameraY = 128;
constexpr int kIntroEndSong = 23;

// Karte im Platz ($0ADB im Block ab $0ABA, Versatz $111).
constexpr std::size_t kSlotMapAt = 0x111;

class IntroStage final : public Scene {
public:
    // first_frame: letztes Bild der vorigen Szene (Namenseingabe fertig, der Lader von Karte 49 läuft schon seit dem
    // Bild davor). before: Bild der vorigen Szene (VRAM-Reste und Farben bleiben wie im Original). carry: Übergabe von
    // Titel und Namenseingabe (Speicher der VM, Palettenpuffer, Bank $7F); nullptr: IntroScene::start_memory.
    // slot: statt des neuen Spiels ein geladener Spielstand (IntroScene); first_frame ist dann das erste schwarze Bild.
    IntroStage(const GameData& data, int first_frame, int inherited_song, const PpuState& before,
               std::shared_ptr<const SceneCarry> carry = nullptr, std::optional<SaveSlot> slot = std::nullopt);
    IntroStage(GameData&&, int, int, const PpuState&, std::shared_ptr<const SceneCarry> = nullptr,
               std::optional<SaveSlot> = std::nullopt) = delete;  // hält eine Referenz auf die Daten

    SceneKind kind() const override { return scene_->demo() ? SceneKind::Demo : SceneKind::Intro; }
    const char* name() const override { return scene_->demo() ? "DEMO" : "INTRO"; }
    int frame() const override { return scene_->frame(); }
    // After START in the demo the next scene begins like after START on the title (BootStage).
    int next_first_frame() const override { return scene_->leaving() ? frame() + 1 : frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return scene_->ppu(); }
    SceneInfo info() const override;
    int song() const override;
    evermore::span<const SoundCommand> sounds() const override { return sounds_; }
    // Nach dem Vorspann (IntroScene::done) oder wo der Nachbau endet (Befehl ohne Nachbau, Vm::error) geht es auf
    // Karte 70 weiter (kIntroEndMap), statt dass das Bild still stehen bleibt. The demo leads back to the title or,
    // after START, to what follows the title.
    SceneExit exit() const override;
    // Am Ende des Vorspanns: Speicher der VM und Bank $7F der Karte 70 (für die Kartenszene als WRAM-Abbild).
    std::shared_ptr<const SceneCarry> carry() const override;
    std::unique_ptr<Scene> clone() const override;
    SceneReport report() const override;

    const IntroScene& scene() const { return *scene_; }
    // Karte des geladenen Spielstands, sonst -1.
    int loaded_map() const { return slot_ ? slot_->data[kSlotMapAt - 2] : -1; }

private:
    void advance(std::uint16_t buttons);

    const GameData& data_;
    int first_frame_ = 0, inherited_song_ = 0;
    std::vector<std::uint16_t> inputs_;  // Tasten je Schritt, für clone()
    std::vector<SoundCommand> sounds_;   // Kommandos der Szene (IntroScene::apu_commands), gespiegelt
    bool logged_ = false;                // Ende des Nachbaus schon im Protokoll
    PpuState before_;
    std::shared_ptr<const SceneCarry> carry_;
    std::optional<SaveSlot> slot_;
    std::unique_ptr<IntroScene> scene_;
};

}  // namespace evermore::game
