#!/bin/sh
# Baut re-evermore nativ auf macOS (Apple Silicon oder Intel) mit clang und SDL2 (docs/macos.md).
#   tools/build-mac.sh [-t [filter]]   baut nach .local/build-mac, Ergebnis in .local/bin-mac; -t läuft danach evermore_test
# On Linux tools/build-linux.sh runs this script, which then builds in .local/build-linux and .local/bin-linux
# (docs/linux.md). BUILD_JOBS: compilers at once, without it all cores.
# ROM-Ordner für den Test: Umgebungsvariable EVERMORE_ROMS oder "roms" in .local/machine.json (der Ordner mit
# "Secret of Evermore (Europe).sfc"), sonst .local/roms.
# anvil (gemeinsamer Code) kommt per FetchContent auf dem Tag aus CMakeLists.txt; ANVIL_DIR=<pfad> nimmt stattdessen einen
# lokalen Checkout (FETCHCONTENT_SOURCE_DIR_ANVIL).
# Voraussetzung: brew install cmake sdl2 (cmake 3.20 oder neuer), Linux: docs/linux.md.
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
