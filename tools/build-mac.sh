#!/bin/sh
# Builds re-evermore natively on macOS (Apple Silicon or Intel) with clang and SDL2 (docs/macos.md).
#   tools/build-mac.sh [-t [filter]]   builds to .local/build-mac, result in .local/bin-mac; -t then runs evermore_test
# On Linux tools/build-linux.sh runs this script, which then builds in .local/build-linux and .local/bin-linux
# (docs/linux.md). BUILD_JOBS: compilers at once, without it all cores.
# ROM folder for the test: environment variable EVERMORE_ROMS or "roms" in .local/machine.json (the folder with
# "Secret of Evermore (Europe).sfc"), else .local/roms.
# anvil (shared code) comes via FetchContent on the tag from CMakeLists.txt; ANVIL_DIR=<path> takes a
# local checkout instead (FETCHCONTENT_SOURCE_DIR_ANVIL).
# Requirement: brew install cmake sdl2 (cmake 3.20 or newer), Linux: docs/linux.md.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
if [ "$(uname -s)" = Darwin ]; then system=mac; else system=linux; fi
build="$root/.local/build-$system"
bin="$root/.local/bin-$system"
# clang for C and C++ alike where it is there: its own warning switches (cmake/ReWarnings.cmake) reach the C files
# too, which gcc does not take.
if [ "$system" = linux ] && [ -z "${CC:-}${CXX:-}" ] && command -v clang++ > /dev/null; then
  export CC=clang CXX=clang++
fi
cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$bin" \
  ${ANVIL_DIR:+"-DFETCHCONTENT_SOURCE_DIR_ANVIL=$ANVIL_DIR"}
cmake --build "$build" --parallel "${BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN)}"
if [ "${1:-}" = "-t" ]; then
  shift
  roms=${EVERMORE_ROMS:-}
  if [ -z "$roms" ] && [ -f "$root/.local/machine.json" ]; then
    roms=$(sed -n 's/.*"roms"[^"]*"\([^"]*\)".*/\1/p' "$root/.local/machine.json")
  fi
  EVERMORE_BACKGROUND=1 "$bin/evermore_test" "${roms:-$root/.local/roms}" "$@"
fi
