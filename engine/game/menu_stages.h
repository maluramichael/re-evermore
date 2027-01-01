#pragma once
// Die Szenen vor der ersten Karte als Szenen des Ablaufs: Logo und Titel (BootScene), Namenseingabe
// (NameEntryScene) und Lademenü (LoadMenuScene). Die Takte stammen aus dem Slice-Orakel (docs/slice.md,
// .local/oracle/trace.csv, Spalten song und map).
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/boot.h"
#include "scene/load_confirm_snes.h"
#include "scene/load_menu_snes.h"
#include "scene/name_entry_snes.h"

namespace evermore::game {

// Lied der Namenseingabe (Lied 22) 14 Bilder nach ihrem Aufbau (trace.csv: 2187, Aufbau 2173).
constexpr int kNameSong = 22;
constexpr int kNameSongDelay = 2187 - 2173;

// Where START on the title or in the demo leads: to the load menu when there is a save, otherwise to the name entry.
SceneExit after_start(const GameData& data);

// Logo und Titel. START reicht die Stufe als neu gedrückte Taste an die Szene durch; den Ausstieg mit Ausblenden
// macht die Szene selbst (BootScene::title_faded). BootScene ist nicht kopierbar (die Skript-VM zeigt auf die eigene
// Karte): ein Schnappschuss spielt die Eingaben seit dem Einschalten in einer neuen Szene nach.
class BootStage final : public Scene {
public:
    // restarted: Neustart nach dem Game Over (Logo überspringbar, BootScene::Kind::Restart) statt Einschalten.
    // Eine beim Wechsel noch gehaltene Taste überspringt das Logo nicht: sie ist nur im ersten Schritt neu, und da ist
    // das Bild noch aus (BootScene::restart_logo). Das Original holt sie vor dem Logo ab ($80B5D7: LDA $0104, TRB).
    explicit BootStage(const GameData& data, bool restarted = false)
        : data_(data),
          restarted_(restarted),
          boot_(std::make_unique<BootScene>(data.boot(), data.rom(), BootScene::kOracleRngSeed,
                                            restarted ? BootScene::Kind::Restart : BootScene::Kind::PowerOn)) {}
    BootStage(GameData&&) = delete;  // hält eine Referenz auf die Daten

    SceneKind kind() const override { return SceneKind::Boot; }
    const char* name() const override { return "BOOT"; }
    int frame() const override { return boot_->frame(); }
    // Die nächste Szene baut im Bild nach dem abgeschalteten auf (boot.h, title_faded).
    int next_first_frame() const override { return boot_->frame() + 1; }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return boot_->state(); }
    SceneInfo info() const override;
    // Lied aus dem MUSIC des Titelskripts (Bild 422). Am Ende des Ausblendens schaltet die Szene alle Stimmen ab ($1A,
    // BootScene::sound): danach still, bis die nächste Szene ihr Lied startet.
    int song() const override {
        const TitleSound& s = boot_->sound();
        return s.song >= 0 && !s.faded_out ? s.song + 1 : 0;
    }
    // Befehle der Titelszene an den Treiber (Lautstärke, Klänge, Ausblenden), im Takt des Originals (boot.h, sound).
    evermore::span<const SoundCommand> sounds() const override { return boot_->sound().out; }
    SceneExit exit() const override;
    // Speicher der Titel-VM, Palettenpuffer und Bank $7F der Titelkarte (game/scene_carry.h).
    std::shared_ptr<const SceneCarry> carry() const override;
    std::unique_ptr<Scene> clone() const override;
    SceneReport report() const override { return {boot_->script().error, {}, 0}; }

private:
    const GameData& data_;
    bool restarted_ = false;
    std::unique_ptr<BootScene> boot_;
    std::vector<std::uint16_t> inputs_;  // Tasten je Schritt seit dem Einschalten, für clone()
    std::uint16_t held_ = 0;             // Tasten des vorigen Schritts, für die neu gedrückten
};

class NameStage final : public Scene {
public:
    // start, first_frame: Ende der vorigen Szene. inherited_song: Lied der vorigen Szene, es läuft weiter, bis
    // die Namenseingabe ihr eigenes startet (nur aus dem Titel; aus dem Lademenü startet sie keins). carry: Übergabe
    // der vorigen Szene, die Namenseingabe reicht sie mit dem Namen weiter.
    // name: Vorgabe im Namensfeld (nach dem Game Over der bisherige Name), leer wie nach dem Titel. Mit Vorgabe zählen
    // beim Wechsel noch gehaltene Tasten erst nach dem Loslassen: das Game Over hat sie abgeholt (TRB $0104).
    NameStage(const GameData& data, const PpuState& start, int first_frame, NameEntryScene::From from,
              int inherited_song, std::shared_ptr<const SceneCarry> carry = nullptr,
              const std::vector<std::uint8_t>& name = {})
        : scene_(data.name_entry(), start, first_frame, NameEntryScene::Who::Boy, from, name),
          inherited_song_(inherited_song),
          carry_in_(std::move(carry)),
          taken_(name.empty() ? 0 : 0xFFFF) {}

    SceneKind kind() const override { return SceneKind::NameEntry; }
    const char* name() const override { return "NAME ENTRY"; }
    int frame() const override { return scene_.frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return scene_.state(); }
    SceneInfo info() const override { return {}; }
    int song() const override;
    evermore::span<const SoundCommand> sounds() const override { return sounds_; }
    SceneExit exit() const override { return scene_.done() ? SceneExit::Field : SceneExit::None; }
    std::shared_ptr<const SceneCarry> carry() const override;
    std::unique_ptr<Scene> clone() const override { return std::make_unique<NameStage>(*this); }

    const NameEntryScene& scene() const { return scene_; }

private:
    NameEntryScene scene_;
    std::vector<SoundCommand> sounds_;
    int inherited_song_ = 0;
    std::shared_ptr<const SceneCarry> carry_in_;
    std::uint16_t taken_ = 0;  // abgeholt und noch gehalten
};

// Lademenü mit Ladefrage: B auf einem gültigen Platz zeigt "Load this game?" (LoadConfirmScene), "No" baut das Menü
// neu auf, "Yes" endet schwarz und der Ablauf geht auf die Karte des Spielstands (info().map).
class LoadMenuStage final : public Scene {
public:
    // Das Lied des Lademenüs ist noch nicht am Orakel bestimmt (docs/save.md nennt nur "starts the music"): bis
    // dahin läuft das Lied der vorigen Szene weiter.
    // carry: Übergabe des Titels, das Lademenü reicht sie unverändert an die Namenseingabe weiter.
    LoadMenuStage(const GameData& data, const PpuState& start, int first_frame, int inherited_song,
                  std::shared_ptr<const SceneCarry> carry = nullptr)
        : data_(data), inherited_song_(inherited_song), carry_(std::move(carry)) {
        menu_.emplace(data.name_entry(), data.load_menu(), data.sram(), start, first_frame);
    }
    LoadMenuStage(GameData&&, const PpuState&, int, int,
                  std::shared_ptr<const SceneCarry> = nullptr) = delete;  // hält eine Referenz auf die Daten

    SceneKind kind() const override { return SceneKind::LoadSelect; }
    // menu_ setzt der Konstruktor und leert es nie.
    // NOLINTBEGIN(bugprone-unchecked-optional-access)
    const char* name() const override { return confirm_ ? "LOAD CONFIRM" : "LOAD MENU"; }
    int frame() const override { return confirm_ ? confirm_->frame() : menu_->frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return confirm_ ? confirm_->state() : menu_->state(); }
    // NOLINTEND(bugprone-unchecked-optional-access)
    SceneInfo info() const override;
    int song() const override { return inherited_song_; }
    SceneExit exit() const override;
    std::shared_ptr<const SceneCarry> carry() const override { return carry_; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<LoadMenuStage>(*this); }

private:
    const GameData& data_;
    std::optional<LoadMenuScene> menu_;
    std::optional<LoadConfirmScene> confirm_;
    int inherited_song_ = 0;
    std::shared_ptr<const SceneCarry> carry_;
};

}  // namespace evermore::game
