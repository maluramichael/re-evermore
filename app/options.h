#pragma once
// Command line of the engine. A pure function, so that the test can check it without a process.
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "game/volumes.h"
#include "platform/display.h"
#include "re/window_size.h"
#include "world/room.h"

namespace evermore {

struct Options {
    bool background = false;  // -background: background mode, sets EVERMORE_BACKGROUND for child processes
    bool god_mode = false;    // -godmode on|off: boy and dog do not die (game/game.h)
    // Showcase (HANDBUCH.md section 31, engine/autopilot/showcase.h): -showcase plays the route visibly in a window
    // without focus; the route is the one beside the program or that of -autopilot.
    // -showcase-window <x>,<y>,<w>,<h>: outer size in real pixels; -showcase-speed 1..128 or max; -showcase-sound:
    // sound; -showcase-hold: leave open at the end (otherwise the run ends after about 10 s).
    bool showcase = false;
    bool showcase_sound = false;
    bool showcase_hold = false;
    // -showcase-nomusic: the run without the songs, sound effects stay (for videos, with -showcase[-record]).
    bool showcase_nomusic = false;
    // -showcase-record <file.mp4>: the same run as a video with sound, without a window (engine/autopilot/record.h).
    std::wstring showcase_record;
    bool hidden = false;      // -background given explicitly: the showcase stays hidden too
    double quit_after = -1;   // -quit <s>: end after s seconds (unattended runs), sets -background
    std::wstring rom;         // -rom <file>: check the ROM; with -check only check and quit
    bool check_only = false;  // -check
    bool version = false;     // -version
    std::optional<int> room;  // -room <id>: map view of this map (0 to 126) instead of power on
    std::wstring shot;        // -shot <file.bmp>: save the whole map as a picture and quit, sets -background
    // -shot-at <frame>: instead of the whole map capture the picture of the flow (power on, -start, -keys) at this
    // frame, played as fast as possible without real time (gallery, tools/shots.py).
    int shot_at = -1;
    // Display (HANDBUCH.md sections 5 to 7). -mode window|borderless|exclusive: start mode and target of Alt+Enter,
    // without -mode the last saved one applies; -borders blur|black; -integer on|off; -renderer auto|d3d9|gdi.
    std::optional<DisplayMode> mode;
    re::WindowSize window_size = {};
    BorderMode border = BorderMode::Blur;
    bool integer_scale = true;
    int zoom = 0;
    std::string renderer = "auto";  // -renderer auto|d3d9|gdi (platform/window.h)
    // Scene flow (engine/game): -start <checkpoint> entry from the oracle (development only), -hz 50|60 logic rate,
    // -sram <file.srm> saves, -keys "<frame>:<key>[:<frames>],..." test channel for keys.
    std::string start;
    int logic_hz = 60;
    int showcase_speed = 1;
    std::wstring sram;
    std::string keys;
    bool gamepad = true;
    // Quick entry for iterating (engine/game/headless.h): all headless, without real time, picture and sound.
    std::wstring keys_file;  // -keys @<file>: the key list from a file instead of the command line
    int goto_frame = -1;     // -goto <frame>: play ahead up to this frame, then go on normally in the window
    std::optional<Rect> showcase_window;
    std::vector<int> shots;  // -shots <frame,...> with -shot: one <name>-<frame>.bmp per frame in one run, ascending
    std::wstring load;       // -load <1 to 9|file>: begin with this developer save (game/dev_slots.h)
    int speed = 1;           // -speed 1|2|4|8|16: start step of the time lapse (debug/debug_keys.h)
    bool help = false;       // -help: switches into the log (without -background also as a message)
    // -skipintro on|off: skip logo, title build-up and intro (game/game.h). Without it: on, in background mode
    // (tests, gallery) off, so that the flow stays as in the original.
    std::optional<bool> skip_intro;
    bool cheats = false;  // -cheats on|off
    // -menukey <name>: key of the internal menu (default F10, ini [keys] menu); the name is only checked at start.
    std::string lang;              // -lang english|german|french|spanish: language of the dialogues
    game::VolumeSwitches volumes;  // -mastervolume, -musicvolume, -sfxvolume <0..100>
    std::string menu_key;
    // Widescreen shows more of the map. -hud 0..100 moves the HUD inward from the edges in steps of 10.
    std::optional<bool> wide;
    std::optional<int> hud_inset;
    int ui_scale = 1;  // -uiscale 1..4: HUD scale in widescreen
    // -autopilot <folder>: play through this folder's route (tests/playthrough) headless from power on and quit
    // (engine/autopilot), exit code 0 only without abort and without a branch without rebuild. Sets -background;
    // with -shot <file.bmp> one <name>-<mark>.bmp per waypoint.
    std::wstring autopilot;
    // -autopilot-shift <section>:<from>-<to>[:<last section>] (autopilot.h, shift_section).
    int shift_section = 0, shift_first = 0, shift_last = 0, shift_to = 0;
    std::wstring error;  // not empty: faulty call
};

Options parse_options(const std::vector<std::wstring>& args);
Options start_options(const std::vector<std::wstring>& args, const std::filesystem::path& program_dir);

// Text for -help: all switches.
const char* usage_text();
// File name of a picture of the -shots series: "a.bmp" and 70 give "a-70.bmp".
std::wstring shot_file(const std::wstring& shot, int frame);
// Likewise with a name: "a.bmp" and "02-labor" give "a-02-labor.bmp".
std::wstring shot_file(const std::wstring& shot, const std::wstring& tag);

// Name of a display mode as on the command line and in evermore.ini ("window", "borderless", "exclusive").
std::optional<DisplayMode> parse_display_mode(const std::wstring& v);
const wchar_t* display_mode_name(DisplayMode m);
// The mode of the last run, as evermore.ini [display] window holds it (before that: mode, with the words above).
std::optional<DisplayMode> saved_display_mode(const std::filesystem::path& ini);
// The word of evermore.ini [display] window for a mode.
const char* display_mode_setting(DisplayMode m);

}  // namespace evermore
