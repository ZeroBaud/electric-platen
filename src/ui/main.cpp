// Electric Platen: a terminal word processor in the spirit of Word for DOS.
//   ep [file]
//   ep --version
#include <clocale>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>

#include "ui/screen.hpp"

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "");  // UTF-8 terminals
    if (argc == 2 && std::string(argv[1]) == "--version") {
        std::printf("Electric Platen %s\n"
                    "Original author: ZeroBaud. Copyright (C) 2026 ZeroBaud.\n"
                    "License GPLv3 or later, with an attribution term (see NOTICE).\n"
                    "There is NO WARRANTY.\n",
                    EP_VERSION);
        return 0;
    }
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
        std::puts("usage: ep [file] | --version | --help");
        return 0;
    }
#if defined(_WIN32)
    const bool terminal = _isatty(_fileno(stdin)) && _isatty(_fileno(stdout));
#else
    const bool terminal = isatty(fileno(stdin)) && isatty(fileno(stdout));
#endif
    if (!terminal) {
        std::fprintf(stderr, "ep: input and output must be terminals\n");
        return 1;
    }
    if (argc > 2) {
        std::fprintf(stderr, "usage: ep [file] | --version\n");
        return 2;
    }
    try {
        ep::Screen screen(argc == 2 ? argv[1] : "",
                          (std::filesystem::path(argv[0]).parent_path() / "printers").string(), argv[0]);
        return screen.run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ep: %s\n", error.what());
        return 1;
    }
}
