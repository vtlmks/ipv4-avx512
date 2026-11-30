#!/bin/sh
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT
set -eu
CC=${CC:-gcc}
CXX=${CXX:-g++}
OUTPUT=${OUTPUT:-compare}
CFLAGS=${CFLAGS:--O3 -march=native -Wall -Wextra}
CXXFLAGS=${CXXFLAGS:--O3 -march=native -Wall -Wextra}
"$CXX" -std=c++17 $CXXFLAGS -Drestrict=__restrict__ -c bench_reference.cpp -o "$OUTPUT-reference.o"
"$CC" -std=gnu99 $CFLAGS main.c "$OUTPUT-reference.o" -lstdc++ -o "$OUTPUT"
rm "$OUTPUT-reference.o"
