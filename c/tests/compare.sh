#!/bin/sh
# Compares the C reader with the C++ one on the given Word files, or on all samples in var/samples.
# Both are built with the memory checker. Run it from anywhere; it builds into c/build.
set -e
cd "$(dirname "$0")/../.."
check="-g -O1 -fsanitize=address,undefined"
mkdir -p c/build/compare
for part in memory document codepage word_read; do
    gcc -std=c99 -Wall -Wextra $check -c c/src/$part.c -o c/build/compare/$part.o
done
[ -f var/build-san/libep_core.a ] || { echo "Build the C++ version in var/build-san first."; exit 1; }
g++ -std=c++20 -Wall -Wextra $check -Isrc -Ic/src c/tests/compare.cpp c/build/compare/*.o var/build-san/libep_core.a -o c/build/compare/compare
[ $# -gt 0 ] || set -- var/samples/word55/*.DOC var/samples/*.DOC
exec c/build/compare/compare "$@"
