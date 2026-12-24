#pragma once
// Printer descriptions: one plain-text .epf file per printer, listing its
// fonts. The file format is explained in printers/README.md. Printer control
// codes will come with the printing engine.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/character.hpp"

namespace ep {

struct PrinterFont {
    int code = 0;           // the number Word stores in a document for this font
    std::string name;       // shown in the ribbon and in Format Character
    int half_points = 24;   // nominal size: 24 half points is 12 point
    int pitch = 10;         // characters per inch
};

struct PrinterDescription {
    std::string name;
    std::vector<PrinterFont> fonts;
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
