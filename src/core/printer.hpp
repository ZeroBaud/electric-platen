#pragma once
// Printer descriptions: one plain-text .epf file per printer, listing its
// fonts. The file format is explained in printers/README.md. Printer control
// codes will come with the printing engine.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/character.hpp"

namespace ep {

// How wide each letter of one style is, in thousandths of the font's size.
struct LetterWidths {
    std::array<uint16_t, 256> usual{}; // Letters below 256; 0 where the description says nothing.
    std::vector<std::pair<char32_t, uint16_t>> others; // The rest, in order.
};

// The kind of letters that stands for a font where the font itself isn't at hand, as in the preview.
enum class FontShape { Mono, Sans, Serif };

struct PrinterFont {
    int code = 0;           // the number Word stores in a document for this font
    std::string name;       // shown in the ribbon and in Format Character
    int half_points = 24;   // nominal size: 24 half points is 12 point
    FontShape shape = FontShape::Mono;
    int pitch = 10;         // characters per inch; 0 if its letters have widths of their own
    // For fonts that grow with their size: either one width for all letters or a table for each style.
    int every_letter = 0;
    std::array<LetterWidths, 4> widths{}; // Regular, bold, italic, bold italic.
    bool measured() const { return every_letter || widths[0].usual[U' ']; }
};

struct PrinterDescription {
    std::string name;
    std::vector<PrinterFont> fonts;
    std::array<int, 64> stand_ins; // The font printed for each of Word's numbers.
    PrinterDescription() { for (int code = 0; code < 64; ++code) stand_ins[static_cast<size_t>(code)] = code; }
    // Whether letters have real widths, rather than all being a tenth of an inch wide.
    bool measured() const;
    // The font that prints a number: its own, its stand-in, or else the first.
    const PrinterFont& font_for(int code) const;
    // One letter's width in twips.
    int letter_width(int code, bool bold, bool italic, int half_points, char32_t letter) const;
};

// Reads the text of an .epf file. Throws std::runtime_error if it is invalid.
PrinterDescription parse_printer(std::string_view file_text);

// The name of a character's font on this printer, or "Unknown font N".
std::string font_label(const PrinterDescription& printer, const FormatBytes& format);

// A character's size for display, such as "12 pt" or "9.5 pt".
std::string size_label(const FormatBytes& format);
std::string points_label(int half_points);

// The sizes a list offers, in half points: the usual ones, with the current one in its place.
std::vector<int> size_choices(int current_half_points);
// Half points for a size typed in points, such as "14" or "10.5"; nothing if Word can't store it.
std::optional<int> half_points_from(std::string_view typed);

}  // namespace ep
