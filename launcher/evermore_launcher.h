// What re-evermore-launcher adds to the launcher of anvil (re::launcher): one control per setting and per start switch
// of evermore.exe, the two ini files, the ROM as the "game folder", the engine's key names and the box. Window, widgets
// and logic are anvil's (docs/launcher.md there); tests/test_launcher.cpp holds that nothing of the engine is missing.
#pragma once
#include <string>
#include <vector>
#include "re/optional.h"

#include "re/launcher/box_view.h"

namespace evermore {
namespace launcher {

re::launcher::Info info();
// Colours, our own icon and a screenshot of the flight to the jungle.
re::launcher::ui::Theme theme();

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

protected:
    void declare() override;
    std::vector<std::string> folder_candidates() override;
    re::launcher::FolderState check_folder(const std::string& file) override;
    re::optional<std::string> read_value(const re::launcher::Control& control, const re::launcher::IniFile& ini,
                                         const re::launcher::IniRef& ref) override;
    bool write_value(const re::launcher::Control& control, re::launcher::IniFile& ini,
                     const std::string& ini_id) override;
    re::launcher::RunResult run_engine(const re::launcher::Run& run) override;
};

}  // namespace launcher
}  // namespace evermore
