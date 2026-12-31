// What re-evermore-launcher adds to the launcher of anvil (re::launcher): one control per setting of evermore.exe
// (developer switches have none), the two ini files, the ROM as the "game folder", the engine's key names and the
// pictures. Window, widgets and logic are anvil's (docs/launcher.md there); tests/test_launcher.cpp holds that nothing
// of the engine is missing.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "re/launcher/box_view.h"

namespace evermore::launcher {

re::launcher::Info info();
// Colours, our own icon and the pictures of launcher/art, composed from the game's own art.
re::launcher::ui::Theme theme();
// With an autopilot switch among the arguments of the game the remembered save file is taken out: the autopilot plays
// from power-on (app/options.cpp, check_autopilot) and the engine refuses the two together.
void leave_save_file_for_autopilot(std::vector<std::string>& args);

// The box, naming keys as evermore.ini does.
class View : public re::launcher::ui::BoxView {
public:
    using BoxView::BoxView;

protected:
    std::string key_name(const re::launcher::ui::KeyInput& input) const override;
};

class Launcher : public re::launcher::Launcher {
public:
    using re::launcher::Launcher::Launcher;
    bool save() override;

protected:
    void declare() override;
    std::vector<std::string> folder_candidates() override;
    re::launcher::FolderState check_folder(const std::string& file) override;
    std::optional<std::string> read_value(const re::launcher::Control& control, const re::launcher::IniFile& ini,
                                          const re::launcher::IniRef& ref) override;
    bool write_value(const re::launcher::Control& control, re::launcher::IniFile& ini,
                     const std::string& ini_id) override;
    re::launcher::RunResult run_engine(const re::launcher::Run& run) override;
};

}  // namespace evermore::launcher
