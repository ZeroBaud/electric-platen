#pragma once
// Letters drawn from a TrueType font file. Only whole-number arithmetic: a 486 may lack a math chip.
// The file stays open and letters are read as they are needed, because DOS machines have little memory.
#include <cstdint>
#include <fstream>
#include <optional>
#include <map>
#include <string>
#include <vector>

namespace ep {

// One letter as gray dots. Its place counts from the pen: where the letter begins, on the baseline.
struct LetterImage {
    int left = 0, top = 0; // Of the first dot; up is negative.
    int width = 0, height = 0;
    std::vector<uint8_t> ink; // For each dot, 0 for none to 255 for full.
};

class LetterShapes {
public:
    // Throws std::runtime_error if the file isn't a TrueType font.
    explicit LetterShapes(const std::string& path);
    // `size` is the font's size and `shift` moves the letter to the right, both in 64ths of a dot.
    LetterImage draw(char32_t letter, int size, int shift);

private:
    struct Point { int across = 0, up = 0; bool on_line = false; };
    using Outline = std::vector<std::vector<Point>>; // Closed curves, in the font's own units.
    std::string read(size_t place, size_t length);
    size_t shape_number(char32_t letter) const;
    void add_outline(size_t shape, Outline& outline, int depth);

    std::ifstream file_;
    std::map<std::string, std::pair<size_t, size_t>> tables_; // Place and length of each.
    std::string letters_, places_; // The tables that say which shape a letter has and where it is.
    size_t letter_table_ = 0;
    int units_ = 0; // The font's units in its size.
    bool long_places_ = false;
};

}  // namespace ep
