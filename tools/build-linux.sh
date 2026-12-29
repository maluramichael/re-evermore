#!/bin/sh
# Builds re-evermore natively on Linux with SDL2 (docs/linux.md):
#   sh tools/build-linux.sh [-t [filter]]   builds in .local/build-linux, programs in .local/bin-linux; -t then runs
#                                           evermore_test
# The work is the same as on the Mac and stands in tools/build-mac.sh.
exec sh "$(dirname "$0")/build-mac.sh" "$@"
