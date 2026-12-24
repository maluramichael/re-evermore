# re-evermore: eigene Engine für Secret of Evermore (SNES). Bauen: pwsh -File tools/build.ps1
# Windows XP SP3 (32 Bit) und alles danach: Visual Studio 2022 mit Toolset v141_xp, Win32, C++14, statische Runtime
# (Karte #3944, HANDBUCH.md Abschnitt 1). Die Prüf-Builds von tools/check.ps1 (RE_CHECK) laufen mit v143 und x64.
# macOS (Apple Silicon): nativ mit clang und SDL2 über anvil::sdl, sh tools/build-mac.sh (docs/macos.md).
cmake_minimum_required(VERSION 3.20)
project(evermore LANGUAGES CXX)

if(WIN32 AND (NOT MSVC OR (NOT RE_CHECK AND (NOT CMAKE_GENERATOR_TOOLSET STREQUAL "v141_xp" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4))))
  message(FATAL_ERROR "Nur mit Visual Studio 2022, -A Win32 -T v141_xp konfigurieren (tools/build.ps1)")
endif()

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 14)  # the oldest one supported; -DCMAKE_CXX_STANDARD=17 builds the same code with the types of std
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Statische Runtime: die Exe läuft ohne installiertes VC-Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# /W4 /WX stehen weiter unten, nach anvil: sie gelten nur für den eigenen Code, anvil setzt seine Warnungen selbst.
# /Zc:threadSafeInit-: die thread-sichere Initialisierung statischer lokaler Variablen braucht TLS-Aufrufe, die XP nicht kennt.
if(MSVC)
  add_compile_options(/utf-8 /EHsc /Zc:threadSafeInit- /Zc:__cplusplus)
  # /permissive- bricht mit dem SDK 7.1A (objbase.h) und gilt nur für die Prüf-Builds mit v143.
  if(RE_CHECK)
    add_compile_options(/permissive-)
  endif()
  add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0501 WINVER=0x0501 UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
else()
  # clang auf macOS: keine FMA-Zusammenfassung, damit Gleitkommarechnung wie unter MSVC x86 bleibt.
  add_compile_options(-ffp-contract=off)
endif()

set(EVERMORE_VERSION "dev" CACHE STRING "Versionsnummer in Engine, Setup und Apps-Eintrag (tools/build.ps1 -Version)")

# Prüf-Builds von tools/check.ps1 (RE_CHECK): nach den eigenen Einstellungen, weil sie die Runtime überschreiben.
include(cmake/ReCheck.cmake)
# /MP nur im normalen Build: die Prüf-Builds verteilt Ninja selbst, und clang-tidy meldet den Schalter in jeder Datei.
if(MSVC AND NOT RE_CHECK)
  add_compile_options(/MP4)
endif()

# Gemeinsamer Code der Nachbauten: anvil (https://github.com/maluramichael/anvil), immer auf einem festen Tag, nie auf
# master. Lokal gegen einen Checkout: -DFETCHCONTENT_SOURCE_DIR_ANVIL=<pfad>. Hier anvil::core (Log, Testrahmen,
# Leckprüfung, Menügerüst), für den Launcher anvil::launcher_ui, außerhalb von Windows dazu anvil::sdl (Fenster, Ton, Tasten). Nach ReCheck.cmake, damit anvil
# dieselbe Runtime und dieselben Prüfschalter bekommt.
include(FetchContent)
FetchContent_Declare(anvil GIT_REPOSITORY https://github.com/maluramichael/anvil.git GIT_TAG bedec8c8c7d591a3cce7df85139e90b361abc1d8)  # branch feature/cpp14, after v0.8.9
set(ANVIL_BUILD_TESTS OFF)
if(NOT WIN32)
  set(ANVIL_SDL ON)
endif()
FetchContent_MakeAvailable(anvil)

# Warnungen nur für den eigenen Code (add_compile_options gilt für alles, was danach angelegt wird).
if(MSVC)
  add_compile_options(/W4 /WX)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-unused-const-variable -Wno-unused-function
                      -Wno-missing-field-initializers)
endif()

# Errors of MSVC that clang reports only on request.
include(cmake/ReWarnings.cmake)

add_subdirectory(engine)
add_subdirectory(app)
if(WIN32 OR APPLE)
  add_subdirectory(launcher)
endif()
if(WIN32)
  add_subdirectory(setup)
endif()
add_subdirectory(tests)
