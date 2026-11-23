#!/bin/bash
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../../.." && pwd)
udpipe=${UDPIPE_ROOT:-"$repo/.state/n16-bridge-8zw8jB/tools/udpipe-1.4.0"}
c++ -std=c++17 -O2 -fPIC -I"$udpipe/src_lib_only" "$here/candidate.cpp" "$here/syntax.cpp" "$here/vendor/scipy/rectangular_lsap.cpp" \
    "$udpipe/src/libudpipe.a" $(pkg-config --cflags --libs Qt5Core icu-i18n icu-uc) -lpthread -o "${1:?output binary}"
