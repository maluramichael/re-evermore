# re-evermore: eigene Engine für Secret of Evermore (SNES). Bauen: pwsh -File tools/build.ps1
# Nur modernes Windows (ab 10), x64, Visual Studio 2022 (Toolset v143), C++20, statische Runtime.
# Kein XP-Ziel (Entscheidung vom 05.12.2026, docs/plan.md, HANDBUCH.md Abschnitt 1 "Projekte ohne XP-Ziel").
cmake_minimum_required(VERSION 3.20)
project(evermore LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT MSVC)
  message(FATAL_ERROR "Nur mit Visual Studio 2022 und -A x64 konfigurieren (tools/build.ps1)")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Statische Runtime: die Exe läuft ohne installiertes VC-Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# /W4 /WX stehen weiter unten, nach anvil: sie gelten nur für den eigenen Code, anvil setzt seine Warnungen selbst.
add_compile_options(/utf-8 /EHsc /permissive- /Zc:__cplusplus)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00 UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)

set(EVERMORE_VERSION "dev" CACHE STRING "Versionsnummer in Engine, Setup und Apps-Eintrag (tools/build.ps1 -Version)")

# Prüf-Builds von tools/check.ps1 (RE_CHECK): nach den eigenen Einstellungen, weil sie die Runtime überschreiben.
include(cmake/ReCheck.cmake)
# /MP nur im normalen Build: die Prüf-Builds verteilt Ninja selbst, und clang-tidy meldet den Schalter in jeder Datei.
if(NOT RE_CHECK)
  add_compile_options(/MP4)
endif()

# Gemeinsamer Code der Nachbauten: anvil (https://github.com/maluramichael/anvil), immer auf einem festen Tag, nie auf
# master. Lokal gegen einen Checkout: -DFETCHCONTENT_SOURCE_DIR_ANVIL=<pfad>. Hier nur anvil::core (Log, Testrahmen,
# Leckprüfung, Menügerüst). Nach ReCheck.cmake, damit anvil dieselbe Runtime und dieselben Prüfschalter bekommt.
include(FetchContent)
FetchContent_Declare(anvil GIT_REPOSITORY https://github.com/maluramichael/anvil.git GIT_TAG v0.1.0)
set(ANVIL_BUILD_TESTS OFF)
FetchContent_MakeAvailable(anvil)

# Warnungen nur für den eigenen Code (add_compile_options gilt für alles, was danach angelegt wird).
add_compile_options(/W4 /WX)

add_subdirectory(engine)
add_subdirectory(app)
add_subdirectory(launcher)
add_subdirectory(setup)
add_subdirectory(tests)
