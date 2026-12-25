#!/bin/sh
# Compares the C reader with the C++ one on the given Word files, or on the demos and all samples in var/samples.
# Both are built with the memory checker, in build/compare. Run it from anywhere.
set -e
cd "$(dirname "$0")/.."
check="-g -O1 -fsanitize=address,undefined"
objects=build/compare
mkdir -p $objects
cmake -S archive/cpp -B $objects/cpp -DCMAKE_CXX_FLAGS="$check" > $objects/cpp.log
cmake --build $objects/cpp --target ep_core -j4 >> $objects/cpp.log
for part in memory document codepage word_read word_links word_write; do
    gcc -std=c99 -D_XOPEN_SOURCE=700 -Wall -Wextra $check -c src/$part.c -o $objects/$part.o
done
g++ -std=c++20 -Wall -Wextra $check -Iarchive/cpp/src -Isrc tests/compare.cpp $objects/*.o $objects/cpp/libep_core.a -o $objects/compare
[ $# -gt 0 ] || set -- demos/*.DOC var/samples/word55/*.DOC var/samples/*.DOC
exec $objects/compare "$@"
