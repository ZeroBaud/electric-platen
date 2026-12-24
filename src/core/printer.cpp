#include "core/printer.hpp"

#include <iomanip>
#include <set>
#include <sstream>
#include <algorithm>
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
    return points_label(character_value(format, CharacterField::Size));
}

std::string points_label(int half_points) {
    return std::to_string(half_points / 2) + (half_points % 2 ? ".5" : "") + " pt";
}

std::vector<int> size_choices(int current_half_points) {
    std::vector<int> choices;
    for (int points : {8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72}) choices.push_back(points * 2);
    const auto place = std::lower_bound(choices.begin(), choices.end(), current_half_points);
    if (place == choices.end() || *place != current_half_points) choices.insert(place, current_half_points);
    return choices;
}

std::optional<int> half_points_from(std::string_view typed) {
    const size_t point = typed.find('.');
    const auto whole = typed.substr(0, point);
    const auto fraction = point == std::string_view::npos ? std::string_view() : typed.substr(point + 1);
    if (whole.size() > 3 || (whole.empty() && fraction.empty())) return {};
    int half_points = 0;
    for (char digit : whole) {
        if (digit < '0' || digit > '9') return {};
        half_points = half_points * 10 + (digit - '0');
    }
    half_points *= 2;
    if (fraction == "5") ++half_points;
    else if (!fraction.empty() && fraction != "0") return {};
    // Word keeps the size in one byte.
    if (half_points < 1 || half_points > 255) return {};
    return half_points;
}

}  // namespace ep
