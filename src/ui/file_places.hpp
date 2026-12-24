#pragma once
// Platform discovery is kept outside the portable editing core.
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__DJGPP__)
#include <dpmi.h>
#endif
namespace ep::ui {
// A jump target's label is independent of any access to its destination.
struct FilePlace { std::string label; std::filesystem::path path; };
// Enumerate a mount container without asking its children anything about their targets.
inline void append_place_entries(std::vector<FilePlace>& places, const std::filesystem::path& container) {
    std::error_code error;
    std::filesystem::directory_iterator entry(container, error), end;
    while (!error && entry != end) {
        const auto path = entry->path();
        places.push_back({path.filename().string(), path});
        entry.increment(error);
    }
}
// Inspect containers only: never stat, iterate or resolve a discovered destination.
inline std::vector<FilePlace> file_places() {
    std::vector<FilePlace> places;
#if defined(_WIN32)
    const auto drives = GetLogicalDrives();
    for (unsigned drive = 0; drive < 26; ++drive) {
        if (!(drives & (1UL << drive))) continue;
        const std::string label = std::string(1, static_cast<char>('A' + drive)) + ":";
        places.push_back({label, label + "\\"});
    }
#elif defined(__DJGPP__)
    // DOS 3.1+ Is Drive Remote checks logical drive assignments, not media contents.
    // MS-DOS Programmer's Reference, chapter 3, "Logical Drives":
    // https://ftpmirror.your.org/pub/misc/bitsavers/pdf/microsoft/msdos_5/
    // Microsoft_-_MS-DOS_Programmers_Reference_1991.pdf (printed pages 20-21).
    for (char letter = 'A'; letter <= 'Z'; ++letter) {
        __dpmi_regs registers{};
        registers.x.ax = 0x4409; // DOS's query for a logical drive's attributes.
        registers.h.bl = static_cast<unsigned char>(letter - 'A' + 1);
        __dpmi_int(0x21, &registers); // The DOS service interrupt.
        if (registers.x.flags & 1) continue; // Carry reports an unassigned drive.
        const std::string label = std::string(1, letter) + ":";
        places.push_back({label, label + "\\"});
    }
#else
    const char* home = std::getenv("HOME");
    if (home && *home) places.push_back({"Home", home});
    places.push_back({"/", "/"});
    const char* user = std::getenv("USER");
    std::vector<std::filesystem::path> containers = {"/mnt"};
    if (user && *user) {
        containers.emplace_back(std::string("/media/") + user);
        containers.emplace_back(std::string("/run/media/") + user);
    }
    for (const auto& container : containers) append_place_entries(places, container);
#endif
    return places;
}
} // namespace ep::ui
