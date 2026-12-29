# macOS-Build (nativ, SDL2)

Die Engine baut auf macOS nativ mit clang (Apple Silicon), ohne Wine oder andere Kompatibilitätsschicht. Der Windows-Pfad (XP, Direct3D 9 und GDI, DirectSound) bleibt unverändert; jede Plattform hat genau eine Umsetzung der Plattformteile, CMake wählt sie.

## Bauen und starten

```
brew install cmake sdl2
sh tools/build-mac.sh            # baut nach .local/bin-mac
sh tools/build-mac.sh -t         # baut und lässt evermore_test laufen (Hintergrundmodus, ohne Fenster)
sh tools/build-mac.sh -t window  # nur Testfälle, deren Name "window" enthält
```

Das erste Konfigurieren lädt anvil (gemeinsamer Code, fester Tag in `CMakeLists.txt`) von GitHub und braucht Netz. Gegen einen lokalen Checkout: `ANVIL_DIR=<pfad> sh tools/build-mac.sh`.

Spieldaten liegen nie im Repo. Die ROM (`Secret of Evermore (Europe).sfc`, SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`) kommt per `rsync` oder `scp` in einen Ordner außerhalb, zum Beispiel `~/Games/evermore`. Installieren und starten:

```
mkdir -p ~/Games/evermore
cp .local/bin-mac/evermore ~/Games/evermore/
cd ~/Games/evermore && ./evermore
```

Ohne `-rom` nimmt die Engine die ROM aus `launcher.ini` (`[launcher] rom=`) neben dem Programm, sonst die erste `.sfc` oder `.smc` im Programmordner. Also reicht `cd ~/Games/evermore && ./evermore`. `evermore.ini` und `evermore.log` entstehen im selben Ordner. Alle Startschalter (`./evermore -help`) gelten wie unter Windows, `-background` oder `EVERMORE_BACKGROUND=1` startet ohne sichtbares Fenster und ohne Ton.

Der Testlauf `evermore_test <rom-ordner>` nimmt Orakeldaten aus Nachbarordnern des ROM-Ordners (`<rom-ordner>/../oracle`, `../ppu-dumps`, `../title` und so weiter, oder die Umgebungsvariablen aus `tests/support.h`). Kopiert man sie von einem Windows-Rechner, muss man die Textdateien auf LF umstellen (`sed -i '' $'s/\r$//'`), die Tests lesen sie ohne Windows-Textmodus.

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

## Aufbau der Plattformschicht

| Teil | Windows | macOS |
|---|---|---|
| Fenster, Eingabe, Bildausgabe | `platform/window.cpp` (Win32), Presenter `presenter_d3d9.cpp` / `presenter_gdi.cpp` | `platform/window_sdl.cpp`, Adapter auf `re::sdl::Window` (anvil::sdl). Skalierung, Ränder und Einblendung rechnet `platform/display.cpp` auf der CPU, SDL zeigt das fertige Bild 1:1 |
| Tastencodes | Virtual-Keys | `platform/os.h` mit den Werten aus `re/vk.h` (anvil), `re::sdl::vk_from_key` bildet SDL-Tasten darauf ab |
| Ton | `platform/audio_out.cpp` (DirectSound) | `platform/audio_out_sdl.cpp`, Adapter auf `re::sdl::AudioOutput` |
| Ini-Dateien | `platform/ini_win32.cpp` (`GetPrivateProfileString`) | `platform/ini_posix.cpp` |
| Programmpfad, Umgebung, Meldungen | `platform/win32_util.cpp` | `platform/util_posix.cpp` |
| Zeit | `game/clock.cpp` (Zeitgeber mit hoher Auflösung) | `game/clock.cpp` (`std::chrono`) |
| PNG | `gfx/png.cpp` (WIC) | `gfx/png_imageio.cpp` (ImageIO) |
| Menüschrift | `ui/text_painter.cpp` (GDI) | `ui/text_painter_coretext.cpp` (CoreText) |
| Launcher | `re-evermore-launcher.exe` | `re-evermore-launcher`, window by SDL; takes the ROM that lies beside it |
| Setup | Win32 | none |

Gemeinsamer Code kennt nur `platform/os.h`, `platform/ini.h`, `platform/window.h`, `platform/win32_util.h` und `core/file_open.h`. `os.h` zieht unter Windows `windows.h`, sonst kleine Gegenstücke (`DWORD`, `HWND`, `VK_*`). Wide-Strings bleiben die Schnittstelle der Pfade; `wchar_t` ist auf macOS 32 Bit breit, `core/utf8.cpp` wandelt dort selbst.

## Eigenheiten

- Fenstergrößen sind echte Pixel. Auf Retina ist das Fenster in Punkten halb so groß.
- "Exklusiv" gibt es nicht, es wird zu randlos (Vollbild über den Desktop).
- clang läuft mit `-ffp-contract=off`, damit die Gleitkommarechnung nicht durch Fused-Multiply-Add abweicht. `long` ist 8 Byte breit; Dateiformate nutzen feste Breiten.
- Die Windows-Tests in `test_window.cpp` und `test_app.cpp` (Fensternachrichten, Dialoge, `CreateProcess`) laufen nur unter Windows. Die Modelltests des Launchers (`launcher_*`) laufen überall, dazu außerhalb von Windows `launcher_program_*` mit den gebauten Programmen. Dass ein Spielstand nicht gelöscht wird, solange die Datei offen ist, gilt nur dort.

## Offen

- App-Bundle in `/Applications`, Icons, Signatur.
- Gamepad.
- Einstellungen (`evermore.ini`) und Log in `~/Library/Application Support` statt neben dem Programm; die Entwicklerplätze (`devstate`) liegen dort schon.

## Checks before a push

On macOS `.githooks/pre-push` runs `tools/check.sh` in place of `tools/check.py`: clang-format over all files, clang-tidy with the rules of `.clang-tidy` over the changed `.cpp`, a build with AddressSanitizer and its tests without game data, then `tools/sauber.py --gate`. Findings in code that Windows never compiles are counted in `.sauber-basis-posix.json` (`uv run --no-project python -I tools/sauber.py --only tidy --update` writes it). The tools come through `uvx` in fixed versions. `sh tools/check.sh --fix` formats, `--all` lints every file. A tree that passed is not checked twice.

Only Windows and the CI check for leaks, 32 bit and the files that only the Windows build compiles. clang-tidy is 19.1.0.1 here and 19.1.5 in the CI, and a few checks that misfire on macOS are off (`TIDY_OFF` in the script), so the CI can still find something.
