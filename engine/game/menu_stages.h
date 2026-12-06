#pragma once
// Die Szenen vor der ersten Karte als Szenen des Ablaufs: Logo und Titel (BootScene), Namenseingabe
// (NameEntryScene) und Lademenü (LoadMenuScene). Die Takte stammen aus dem Slice-Orakel (docs/slice.md,
// .local/oracle/trace.csv, Spalten song und map).
#include <memory>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/boot.h"
#include "scene/load_menu_snes.h"
#include "scene/name_entry_snes.h"

namespace evermore::game {

// Titellied (Lied 1) ab Bild 422 (trace.csv: song wechselt von 0 auf 1).
constexpr int kTitleSong = 1;
constexpr int kTitleSongFrame = 422;
// Prüfpunkt 16-titel-press-start: ab hier wartet das Titelskript auf START.
constexpr int kTitleWaitsForStart = 2121;
// START in Bild 2153, die Namenseingabe baut in Bild 2173 auf (Orakel und tests/test_name_entry.cpp). Das
// Ausblenden des Titels dazwischen ist noch nicht nachgebaut: die Szene läuft so lange ohne Ausblenden weiter.
constexpr int kTitleExitFrames = 2173 - 2153;
// Lied der Namenseingabe (Lied 22) 14 Bilder nach ihrem Aufbau (trace.csv: 2187, Aufbau 2173).
constexpr int kNameSong = 22;
constexpr int kNameSongDelay = 2187 - 2173;

class BootStage final : public Scene {
public:
    explicit BootStage(const GameData& data) : data_(data), boot_(data.boot()) {}
    BootStage(GameData&&) = delete;  // hält eine Referenz auf die Daten

    SceneKind kind() const override { return SceneKind::Boot; }
    const char* name() const override { return "BOOT"; }
    int frame() const override { return boot_.frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return boot_.state(); }
    SceneInfo info() const override;
    int song() const override { return boot_.frame() >= kTitleSongFrame ? kTitleSong : 0; }
    SceneExit exit() const override;
    std::unique_ptr<Scene> clone() const override { return std::make_unique<BootStage>(*this); }

    // Ohne Eingabe bis Bild frame vorspulen (höchstens BootScene::kLastFrame), z. B. für -start.
    void run_to(int frame);

private:
    const GameData& data_;
    BootScene boot_;
    int exit_at_ = 0;  // Bild, in dem die nächste Szene übernimmt, 0 = START noch nicht gedrückt
};

class NameStage final : public Scene {
public:
    // start, first_frame: Ende der vorigen Szene. inherited_song: Lied der vorigen Szene, es läuft weiter, bis
    // die Namenseingabe ihr eigenes startet (nur aus dem Titel; aus dem Lademenü startet sie keins).
    NameStage(const GameData& data, const PpuState& start, int first_frame, NameEntryScene::From from,
              int inherited_song)
        : scene_(data.name_entry(), start, first_frame, NameEntryScene::Who::Boy, from),
          inherited_song_(inherited_song) {}

    SceneKind kind() const override { return SceneKind::NameEntry; }
    const char* name() const override { return "NAME ENTRY"; }
    int frame() const override { return scene_.frame(); }
    void step(std::uint16_t buttons) override { scene_.step(buttons); }
    const PpuState& ppu() const override { return scene_.state(); }
    SceneInfo info() const override { return {}; }
    int song() const override;
    SceneExit exit() const override { return scene_.done() ? SceneExit::Field : SceneExit::None; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<NameStage>(*this); }

    const NameEntryScene& scene() const { return scene_; }

private:
    NameEntryScene scene_;
    int inherited_song_ = 0;
};

class LoadMenuStage final : public Scene {
public:
    // Das Lied des Lademenüs ist noch nicht am Orakel bestimmt (docs/save.md nennt nur "starts the music"): bis
    // dahin läuft das Lied der vorigen Szene weiter.
    LoadMenuStage(const GameData& data, const PpuState& start, int first_frame, int inherited_song)
        : scene_(data.name_entry(), data.load_menu(), data.sram(), start, first_frame),
          inherited_song_(inherited_song) {}

    SceneKind kind() const override { return SceneKind::LoadSelect; }
    const char* name() const override { return "LOAD MENU"; }
    int frame() const override { return scene_.frame(); }
    void step(std::uint16_t buttons) override { scene_.step(buttons); }
    const PpuState& ppu() const override { return scene_.state(); }
    SceneInfo info() const override { return {}; }
    int song() const override { return inherited_song_; }
    SceneExit exit() const override;
    std::unique_ptr<Scene> clone() const override { return std::make_unique<LoadMenuStage>(*this); }

private:
    LoadMenuScene scene_;
    int inherited_song_ = 0;
};

}  // namespace evermore::game
