#!/bin/sh
# Unit tests of the engine under the address and undefined-behaviour sanitizers. Run from the repository root after a normal
# build (takes Catch2 from there): deq/tools/asan_tests.sh [build dir]. Run before every install.
set -e
B=${1:-build}; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CXX:-clang++} -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -DDEQ_GOLDEN_DIR="\"$PWD/deq/tests/golden\"" -Ideq/tests -Ideq/core_dsp -I"$B/libs/Catch2/generated-includes" -Ilibs/Catch2/src \
  deq/tests/test_design.cpp deq/tests/test_processor.cpp deq/tests/alloc_guard.cpp deq/core_dsp/*.cpp \
  "$B/libs/Catch2/src/libCatch2Main.a" "$B/libs/Catch2/src/libCatch2.a" -o "$T/tests"
"$T/tests"
