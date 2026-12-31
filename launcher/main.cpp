// re-evermore-launcher.exe: the launcher of anvil (docs/launcher.md there) with the controls of
// evermore_launcher.h. Play saves what was changed to launcher.ini and evermore.ini beside the program or in the
// user's data folder when the program folder cannot be written, then starts
// evermore.exe (installed: re-evermore.exe). Switches for runs without a mouse: -rom or -data <file>, -ini,
// -set <id>=<value>, -save, -play, -tab <page or number>, -shot <png>, -quit [s], -background, -size WxH, -scale N.
// Exit codes: 0 ok, 1 failed, 2 bad arguments, 3 no usable ROM.
#ifdef _WIN32
#include <windows.h>

#include <cstdlib>
#endif

#include "evermore_launcher.h"

namespace {

int launcher_main(int argc, char** argv) {
    evermore::launcher::View view(evermore::launcher::theme());
    evermore::launcher::Launcher launcher(evermore::launcher::info(), view);
    return re::launcher::ui::run(launcher, view, argc, argv);
}

}  // namespace

#ifdef _WIN32
// A window program: no console opens beside the launcher.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return launcher_main(__argc, __argv);
}
#else
int main(int argc, char** argv) {
    return launcher_main(argc, argv);
}
#endif
