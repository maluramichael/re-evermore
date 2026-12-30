# Linux build (native, SDL2)

The engine and its launcher build natively on Linux with clang or gcc and SDL2, without Wine or another compatibility layer. Linux uses the same POSIX and SDL2 platform parts as macOS ([macos.md](macos.md)); only the menu font (FreeType and fontconfig) and PNG (libpng) are its own. There is no download yet, you build it yourself.

## Build and start

Requirements: cmake 3.20 or newer, a C++17 compiler, git, Python 3, SDL2 2.0.16 or newer, FreeType, fontconfig, libpng and OpenGL, each with its development headers.

```
# Ubuntu 24.04
sudo apt-get install -y cmake clang git libsdl2-dev libgl1-mesa-dev libfreetype-dev libfontconfig1-dev libpng-dev
# Arch Linux
sudo pacman -S --needed base-devel cmake clang git python sdl2-compat freetype2 fontconfig libpng libglvnd
```

```
sh tools/build-linux.sh        # builds into .local/bin-linux
sh tools/build-linux.sh -t     # builds and runs the tests (background mode, no window)
```

The first configure loads anvil (shared code, fixed tag in `CMakeLists.txt`) from GitHub. It takes clang if it is there, else the compiler of the system; `BUILD_JOBS=4` limits the compilers at once.

Game data never lies in the repository. Put the ROM of the Europe release (SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`) and the two programs into one folder:

```
mkdir -p ~/Games/evermore
cp .local/bin-linux/evermore .local/bin-linux/re-evermore-launcher ~/Games/evermore/
cp "Secret of Evermore (Europe).sfc" ~/Games/evermore/
~/Games/evermore/re-evermore-launcher    # the launcher, Play starts the game
~/Games/evermore/evermore                # the game without the launcher
```

Settings, saves, save slots and the log are written into the same folder ([manual.md](manual.md#where-your-files-are)).

## Launcher

`re-evermore-launcher` is the launcher of Windows with the same pages and files ([manual.md](manual.md#launcher)). It takes the ROM beside itself, checks it and starts `evermore` from its own folder. Browse opens the file dialog of `zenity` or `kdialog`; without either, put the ROM beside the program or type its path.

Two choices on the Picture page are those of Windows: the renderer has no effect on Linux, and exclusive fullscreen is borderless fullscreen.

## Tests

The CI (`.github/workflows/platforms.yml`) builds everything with clang on Ubuntu 24.04, runs the launcher tests (`launcher_*`) with the normal build and all tests without game data with the sanitizers of clang. Left out are the cases for Win32 only (`test_window.cpp`, `test_app.cpp`); `test_window_sdl.cpp` and `test_launcher_program.cpp` stand in for them.

Tried on Ubuntu 24.04 (clang 18, WSL; tests and sanitizers) and in an Arch Linux container (gcc 16, SDL 2 through sdl2-compat over SDL3, virtual X screen with a window manager): the launcher finds the ROM beside it, and Play starts the game with the chosen settings.

Not tried: a real desktop with a graphics card, a real mouse, sound output, a gamepad, the file dialog, other distributions.

## Known troubles

- In the Arch container one synthetic click (`xdotool`) reached the launcher twice with the window managers openbox, fluxbox and xfwm4: Play started the game twice. `SDL_VIDEO_X11_XINPUT2=0` in the environment gave one click. Play by keyboard (Ctrl+Enter) started it once. Not known yet whether a real mouse does the same.
- On WSLg, under Wayland and SDL 2.30, about every second start of the game crashed inside SDL and libwayland. `SDL_VIDEODRIVER=x11` avoids it. A real Wayland desktop is not tried.

## Open

- No setup, no package, no entry in the menu of the desktop.
