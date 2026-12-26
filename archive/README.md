# The old C++ version

`cpp/` is Electric Platen up to 0.5.0, written in C++. It is kept as the reference for how the program looks and behaves, and some
checks compare the two versions. It isn't developed any more: the program is in [`src/`](../src).

To build it you need CMake, a C++20 compiler and ncurses:

```
cmake -S archive/cpp -B build/cpp
cmake --build build/cpp
```
