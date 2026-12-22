#pragma once
// Printer descriptions: one plain-text .epf file per printer, listing its
// fonts. The file format is explained in printers/README.md. Printer control
// codes will come with the printing engine.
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

}  // namespace ep
