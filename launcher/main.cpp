// re-evermore-launcher.exe: the launcher of anvil ("Big Box", docs/launcher.md there) with the controls of
// evermore_launcher.h. Play saves what was changed to launcher.ini and evermore.ini beside the program and starts
// evermore.exe (installed: re-evermore.exe). Switches for runs without a mouse: -rom or -data <file>, -ini,
// -set <id>=<value>, -save, -play, -tab <page or number>, -shot <png>, -quit [s], -background, -size WxH, -scale N.
// Exit codes: 0 ok, 1 failed, 2 bad arguments, 3 no usable ROM.
#include <windows.h>

#include <cstdlib>

#include "evermore_launcher.h"

// A window program: no console opens beside the launcher.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    evermore::launcher::View view(evermore::launcher::theme());
    evermore::launcher::Launcher launcher(evermore::launcher::info(), view);
    return re::launcher::ui::run(launcher, view, __argc, __argv);
}
