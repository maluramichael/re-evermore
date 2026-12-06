#pragma once
// Kartenszene als Szene des Ablaufs: Field (Zustand) und FieldSnes (SNES-Ausgabe). Mit Spielerfigur (Einstieg aus
// einem Abzug, in dem kein Ereignisskript läuft, z. B. 72-erste-spielbare-karte) steuern die Tasten den Jungen
// (FieldActors, scene/player) und die Figuren kommen aus der eigenen Figurenausgabe (PlayerSnes). Ohne
// Spielerfigur ist sie eine Kartenansicht mit Kachelanimation und Farbzyklen, die Kamera rollt mit den Pfeiltasten
// (mit B gehalten schneller). Skripte fehlen noch: Auslöser werden erkannt (FieldEvent), starten aber nichts.
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/player.h"
#include "scene/player_snes.h"

namespace evermore::game {

// Erste Karte des Vorspanns (kPrologueMap, game_data.h): geladen in Bild 2619, Kamera ab Bild 2732 auf (120, 8),
// Lied 29 ab Bild 2647 (trace.csv).
constexpr int kPrologueCameraX = 120;
constexpr int kPrologueCameraY = 8;
constexpr int kPrologueSong = 29;
constexpr int kPrologueSongDelay = 2647 - 2619;

class FieldStage final : public Scene {
public:
    struct Start {
        int first_frame = 1;
        int camera_x = 0, camera_y = 0;
        int song = 0;            // eigenes Lied der Karte, 0 = keins
        int song_delay = 0;      // Bilder nach first_frame, ab denen es läuft
        int inherited_song = 0;  // Lied der vorigen Szene, läuft bis dahin weiter
    };

    // Neu auf einer Karte (ohne Skripte): Kamera fest, Tilemaps gefüllt, kein HUD, keine Figuren.
    FieldStage(const Room& room, const Start& start);
    // Einstieg aus einem Orakel-Abzug (wie tests/test_field.cpp): Feldzustand aus dem WRAM, der Rest des Bildes
    // (Register, BG3 mit Textfenstern) bleibt so, wie base ihn zeigt; die Figuren auch, außer mit Spielerfigur.
    FieldStage(const GameData& data, const Room& room, int frame, std::span<const std::uint8_t> wram,
               const PpuState& base);
    // Weiter mit Karte und Kartenausgabe einer anderen Szene (map, map_out: Field und FieldSnes, wie sie stehen), der
    // Rest wie aus einem Abzug.
    FieldStage(const GameData& data, int frame, std::span<const std::uint8_t> wram, const PpuState& base,
               const Field& map, const FieldSnes& map_out, const PlayerSnes& figures_out);
    // Übernahme nach einem Skript im Spieltakt (Ende des Vorspanns): Spielzustand (Speicher der VM), Karte und
    // Kartenausgabe aus carry; ohne Karte darin wie aus einem Abzug gelesen. nullptr, wenn der Zustand nicht lesbar
    // ist (Figurenkette kaputt); im Spieltakt wird nicht geworfen.
    static std::unique_ptr<FieldStage> after_script(const GameData& data, const Room& room, int frame,
                                                    const SceneCarry& carry, const PpuState& base);

    SceneKind kind() const override { return SceneKind::Field; }
    const char* name() const override { return "FIELD"; }
    int frame() const override { return frame_; }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return ppu_; }
    SceneInfo info() const override;
    int song() const override;
    SceneExit exit() const override { return SceneExit::None; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<FieldStage>(*this); }

    const Field& field() const { return field_; }
    // Figuren mit Spielerfigur, nullptr in der Kartenansicht; ihr Zustand steht in wram().
    const FieldActors* actors() const { return actors_ ? &*actors_ : nullptr; }
    FieldActors* actors() { return actors_ ? &*actors_ : nullptr; }  // z. B. für set_steering (Skripte)
    // WRAM-Abbild der Szene mit Spielerfigur (aus dem Abzug, danach von FieldActors fortgeschrieben), sonst leer.
    std::span<const std::uint8_t> wram() const { return wram_; }
    // Entstanden über after_script, also aus der Übergabe eines regulär beendeten Skripts (Ende des Vorspanns), nicht
    // aus einem Abzug oder als Rückfall des Ablaufs (Flow::after_intro).
    bool handed_over() const { return handed_over_; }

private:
    // Textanzeige der Übergabe, wie sie am Ende des letzten Durchlaufs der Szene davor steht.
    void take_text(const SceneCarry& carry, std::span<const std::uint8_t> wram);
    void scroll(std::uint16_t buttons);
    void play(std::uint16_t buttons);
    void compose();
    void take_over(const GameData& data, std::span<const std::uint8_t> wram, const PpuState& base,
                   const PlayerSnes* figures_out);

    const Room& room_;
    Field field_;
    FieldSnes out_;
    std::optional<FieldActors> actors_;  // nur mit Spielerfigur
    std::vector<std::uint8_t> wram_;     // nur mit Spielerfigur
    std::optional<PlayerSnes> sprites_;
    // Textanzeige (BG3) der Szene davor: ihr Stand am Ende des letzten Durchlaufs ist erst nach dem NMI des ersten
    // Bilds hier im Bild (text_live_), wie ein Fenster, das ein Skript im letzten Durchlauf schloss.
    std::optional<TextScreen> text_;
    std::optional<TextScreenSnes> text_out_;
    WindowPlacement text_place_;  // Lage des Fensters, aus dem Spielzustand der Übergabe
    bool text_live_ = false;
    std::optional<PpuState> base_;  // nur aus einem Abzug: was die Kartenszene nicht schreibt (Register, BG3, OAM)
    PpuState ppu_;
    int frame_ = 0;
    Start start_;
    bool handed_over_ = false;
};

}  // namespace evermore::game
