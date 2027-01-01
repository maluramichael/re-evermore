#pragma once
// One game in evermore.exe: data from the ROM, first scene (power on, -room or -start), sound, key mapping from
// evermore.ini and the main loop with a fixed logic tick. app/main.cpp only creates the window and calls this.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "game/menu_ui.h"

#include "game/game.h"
#include "game/game_audio.h"
#include "game/game_data.h"
#include "game/input.h"
#include "game/startup.h"
#include "gfx/image.h"
#include "platform/window.h"

namespace evermore::game {

struct SessionOptions {
    std::vector<std::uint8_t> rom;  // headerless Europe ROM
    std::filesystem::path rom_file;
    std::optional<int> room;     // -room: map view of this map instead of power on
    std::string start;           // -start: oracle checkpoint
    int logic_hz = 60;           // -hz
    std::filesystem::path sram;  // -sram: saves (.srm), empty = evermore.srm beside the exe (window only)
    std::string keys;            // -keys: test channel
    // Widescreen shows more of the map and lets the player position and scale the HUD.
    bool wide = false;
    int hud_inset = kHudEdges;
    int ui_scale = 1;
    bool integer_scale = true, black_borders = false;  // overlay at start, for the menu
    std::string menu_key;                              // -menukey: key of the internal menu, empty = the ini's or F10
    std::string language;                              // -lang: language of the dialogues, empty = the ROM's
    VolumeSwitches volumes;                            // over evermore.ini [sound]
    bool skip_intro = false;                           // -skipintro: skip logo, title build-up and intro (game/game.h)
    std::filesystem::path exe_dir;                     // evermore.ini and slots
    // Quick entry (development only).
    std::filesystem::path keys_file;  // -keys @<file>: test channel from a file instead of from keys
    std::wstring load;                // -load: slot 1 to 9 or slot file (game/startup.h)
    int goto_frame = -1;              // -goto: play headless up to this frame
    int speed = 1;                    // -speed: start step of the time lapse
    bool god_mode = false;            // -godmode (game/game.h)
    bool cheats = false;              // -cheats: tabs Cheats and Developer in the internal menu
};

class Session {
    struct Key {
        explicit Key() = default;
    };

public:
    explicit Session(Key) {}
    ~Session() { text_language() = nullptr; }
    // nullptr with an error text (broken data, checkpoint missing, -keys wrong, .srm not readable).
    static std::unique_ptr<Session> create(SessionOptions options, std::string& error);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Image picture() const { return game_->picture(); }
    const Game& game() const { return *game_; }
    // Plays in the window until it is closed or quit_after seconds are over (< 0: no limit).
    void run(Window& window, double quit_after, bool gamepad);
    // Plays headless (game/headless.h) up to each frame in frames in turn (ascending) and passes its picture to save
    // (-shot-at, -shots). false if one does not come or save reports false.
    bool shoot(evermore::span<const int> frames, const std::function<bool(int frame, const Image&)>& save);

private:
    bool read_keys(const SessionOptions& o, std::string& error);
    // The menu's start values; the volumes go to the sound at once.
    void prepare_menu(const SessionOptions& o);
    // -load and -goto, in this order, silent and without picture.
    bool jump(const std::optional<LoadSource>& load, int goto_frame, std::string& error);
    // Order: tear down the game first (it calls the sound), then the sound, then the data.
    std::vector<TextLanguage> languages_;  // versions beside the ROM
    std::unique_ptr<GameData> data_;
    std::unique_ptr<GameAudio> audio_;
    std::unique_ptr<Game> game_;
    std::optional<KeyScript> script_;
    // Where saved games go (empty: nowhere) and how many of them are already there.
    std::filesystem::path save_file_;
    int written_ = 0;
    void keep_saves(bool was_loading);
    int logic_hz_ = 60;
    // Widescreen of a recording (-wide on): 16:9 at height 224.
    WideSpec shot_spec() const;
    MenuStart menu_start_;  // initial values of the menu settings, from SessionOptions
    int speed_ = 1;
};

}  // namespace evermore::game
