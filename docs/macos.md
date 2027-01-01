# macOS build (native, SDL2)

The engine builds natively on macOS with clang (Apple Silicon), without Wine or another compatibility layer. The Windows path (XP, Direct3D 9 and GDI, DirectSound) stays unchanged; every platform has exactly one implementation of the platform parts, CMake picks it.

## Build and start

```
brew install cmake sdl2
sh tools/build-mac.sh            # builds into .local/bin-mac
sh tools/build-mac.sh -t         # builds and runs evermore_test (background mode, no window)
sh tools/build-mac.sh -t window  # only test cases whose name contains "window"
```

The first configuration fetches anvil (shared code, fixed tag in `CMakeLists.txt`) from GitHub and needs a network. Against a local checkout: `ANVIL_DIR=<path> sh tools/build-mac.sh`.

Game data is never in the repo. The ROM (`Secret of Evermore (Europe).sfc`, SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`) goes by `rsync` or `scp` into a folder outside, for example `~/Games/evermore`. Install and start:

```
mkdir -p ~/Games/evermore
cp .local/bin-mac/evermore ~/Games/evermore/
cd ~/Games/evermore && ./evermore
```

Without `-rom` the engine takes the ROM from `launcher.ini` (`[launcher] rom=`) beside the program, else the first `.sfc` or `.smc` in the program folder. So `cd ~/Games/evermore && ./evermore` is enough. `evermore.ini` and `evermore.log` are created in the same folder. All start switches (`./evermore -help`) work as on Windows, `-background` or `EVERMORE_BACKGROUND=1` starts without a visible window and without sound.

The test run `evermore_test <rom folder>` takes oracle data from neighbor folders of the ROM folder (`<rom folder>/../oracle`, `../ppu-dumps`, `../title` and so on, or the environment variables from `tests/support.h`). If you copy them from a Windows machine, you have to convert the text files to LF (`sed -i '' $'s/\r$//'`), the tests read them without the Windows text mode.

## Recording the original

The recordings of the original (`soe.slice` and the other Mesen runs of [secret-of-evermore-re](https://github.com/maluramichael/secret-of-evermore-re)) run on macOS too. Once per machine, outside both repositories, get Mesen 2.1.1 (SHA256 of the download `c16068b3d934f7b993b782a0652b8f0e7fc0cde7464862fea91d5e76b68a813f`):

```
mkdir -p ~/Games/mesen && cd ~/Games/mesen
curl -fsSLO https://github.com/SourMesen/Mesen2/releases/download/2.1.1/Mesen_2.1.1_macOS_ARM64_AppleSilicon.zip
unzip Mesen_2.1.1_macOS_ARM64_AppleSilicon.zip && unzip Mesen.app.zip
echo '{"Debug":{"ScriptWindow":{"AllowIoOsAccess":true,"ScriptTimeout":5}}}' > Mesen.app/Contents/MacOS/settings.json
```

The `settings.json` next to the executable makes Mesen portable and lets the Lua scripts write files. Without that permission a run writes nothing and hangs until its time limit. Then, in `secret-of-evermore-re`:

```
export MESEN=~/Games/mesen/Mesen.app
export SOE_ROM=~/Games/evermore/"Secret of Evermore (Europe).sfc"
uv run python -m soe.slice
```

Mesen runs without a window and without sound, one instance at a time. The whole run from power-on takes about five minutes on Apple Silicon. It writes into `.local/oracle` of a `re-evermore` folder next to `secret-of-evermore-re`, or into the folder given with `--out`.

## Structure of the platform layer

| Part | Windows | macOS |
|---|---|---|
| Window, input, picture output | `platform/window.cpp`, adapter on `re::win32::Window` (anvil::win32), picture through `re::win32::D3d9Presenter` or GDI | `platform/window_sdl.cpp`, adapter on `re::sdl::Window` (anvil::sdl). `platform/display.cpp` computes scaling, borders and overlay on the CPU, SDL shows the finished picture 1:1 |
| Key codes | virtual keys | `platform/os.h` with the values from `re/vk.h` (anvil), `re::sdl::vk_from_key` maps SDL keys onto them |
| Sound | `re::AudioOutput` of anvil on DirectSound (`anvil::win32`) | the same class on SDL2 (`anvil::sdl`) |
| Ini files | `re::IniFile` of anvil | the same |
| Program path, environment, messages | `platform/win32_util.cpp` | `platform/util_posix.cpp` |
| Time | `game/clock.cpp` (high resolution timer) | `game/clock.cpp` (`std::chrono`) |
| Menu font | `re::SystemFont` of anvil (`anvil::text`) on GDI | the same class on Core Text |
| Launcher | `re-evermore-launcher.exe` | `re-evermore-launcher`, window by SDL; takes the ROM that lies beside it |
| Setup | Win32 | none |

Shared code knows only `platform/os.h`, `platform/settings_file.h`, `platform/window.h`, `platform/win32_util.h` and `re/file.h` of anvil. On Windows `os.h` pulls in `windows.h`, otherwise small stand-ins (`DWORD`, `HWND`, `VK_*`). Wide strings remain the interface of paths; `wchar_t` is 32 bits wide on macOS, `core/utf8.cpp` converts there itself.

## Peculiarities

- Window sizes are real pixels. On Retina the window is half as big in points.
- There is no "exclusive", it becomes borderless (fullscreen over the desktop).
- clang runs with `-ffp-contract=off` so that floating point math does not differ through fused multiply-add. `long` is 8 bytes wide; file formats use fixed widths.
- The Windows tests in `test_window.cpp`, `test_window_shown.cpp`, `test_app.cpp` and `test_setup.cpp` (window messages, dialogs, `CreateProcess`) run on Windows only. The model tests of the launcher (`launcher_*`) run everywhere, and outside Windows also `launcher_program_*` with the built programs. That a save is not deleted while the file is open holds only on Windows.

## Game pad

The first SDL2 controller uses the [SNES layout](manual.md#keys). Move with the D-pad or left stick. The face buttons are B at the bottom, A on the right, X at the top and Y on the left. The shoulders act as L and R, Start and Back as Start and Select. Turn **Game pad** on or off under Controls in the launcher.

## Open

- App bundle in `/Applications`, icons, signature.
- Settings, saves and log in `~/Library/Application Support` instead of beside the program, which an app bundle needs.

## Checks before a push

On macOS `.githooks/pre-push` runs `tools/check.sh` in place of `tools/check.py`: clang-format over all files, clang-tidy with the rules of `.clang-tidy` over the changed `.cpp`, a build with AddressSanitizer and its tests without game data, then `tools/sauber.py --gate` and `tools/affected.py --pre-push`. Findings in code that Windows never compiles are counted in `.sauber-basis-posix.json` (`uv run --no-project python -I tools/sauber.py --only tidy --update` writes it). The tools come through `uvx` in fixed versions. `sh tools/check.sh --fix` formats, `--all` lints every file. A tree that passed is not checked twice.

Only Windows and the CI check for leaks, 32 bit and the files that only the Windows build compiles. clang-tidy is 19.1.0.1 here and 19.1.5 in the CI, and a few checks that misfire on macOS are off (`TIDY_OFF` in the script), so the CI can still find something.
