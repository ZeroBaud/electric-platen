#include "core/printer.hpp"

#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>

namespace ep {

namespace {

// Printable ASCII only, so that names can be shown on every platform.
bool is_printable_ascii(const std::string& name) {
    for (unsigned char character : name)
        if (character < 32 || character > 126) return false;
    return true;
}

// Reads the rest of a "font" row: code, "name", pitch, size in half points.
PrinterFont parse_font_row(std::istringstream& row, std::set<int>& codes_used) {
    PrinterFont font;
    const bool complete = static_cast<bool>(row >> font.code >> std::quoted(font.name) >> font.pitch >> font.half_points);
    if (!complete || font.code < 0 || font.code > 63 || font.name.empty() ||
        font.pitch < 1 || font.pitch > 1000 || font.half_points < 1 || font.half_points > 255 ||
        !codes_used.insert(font.code).second)   // false if the code was already there
        throw std::runtime_error("Invalid or duplicate printer font");
    return font;
}

}  // namespace

PrinterDescription parse_printer(std::string_view file_text) {
    std::istringstream file{std::string(file_text)};
    std::string line;
    PrinterDescription printer;
    bool version_seen = false;
    std::set<int> codes_used;

    // Each line is a keyword and its values. Blank lines and # comments are skipped.
    while (std::getline(file, line)) {
        std::istringstream row(line);
        std::string keyword;
        if (!(row >> keyword) || keyword[0] == '#') continue;

        if (keyword == "ep-printer-fonts") {
            int version = 0;
            if (version_seen || !(row >> version) || version != 1)
                throw std::runtime_error("Unsupported font description version");
            version_seen = true;
        } else if (keyword == "name") {
            if (!printer.name.empty() || !(row >> std::quoted(printer.name)))
                throw std::runtime_error("Invalid printer name");
        } else if (keyword == "font") {
            printer.fonts.push_back(parse_font_row(row, codes_used));
        } else {
            throw std::runtime_error("Unknown font description field: " + keyword);
        }

        // Only a comment may follow the values.
        std::string leftover;
        if (row >> leftover && leftover[0] != '#') throw std::runtime_error("Unexpected font description data");
    }

    if (!version_seen || printer.name.empty() || printer.fonts.empty() || !is_printable_ascii(printer.name))
        throw std::runtime_error("Incomplete font description");
    for (const auto& font : printer.fonts)
        if (!is_printable_ascii(font.name)) throw std::runtime_error("Font names must be ASCII");
    return printer;
}

std::string font_label(const PrinterDescription& printer, const FormatBytes& format) {
    const int code = character_value(format, CharacterField::Font);
    for (const auto& font : printer.fonts)
        if (font.code == code) return font.name;
    return "Unknown font " + std::to_string(code);
}

std::string size_label(const FormatBytes& format) {
    const int half_points = character_value(format, CharacterField::Size);
    return std::to_string(half_points / 2) + (half_points % 2 ? ".5" : "") + " pt";
}

}  // namespace ep
