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
        font.pitch < 0 || font.pitch > 1000 || font.half_points < 1 || font.half_points > 255 ||
        !codes_used.insert(font.code).second)   // false if the code was already there
        throw std::runtime_error("Invalid or duplicate printer font");
    return font;
}

// Reads the rest of a "widths" row: font number, style, first letter's number, then widths of it and those after it.
void parse_widths_row(std::istringstream& row, PrinterDescription& printer) {
    int code = 0, letter = 0;
    std::string style;
    const std::array<std::string, 4> styles{"regular", "bold", "italic", "bold-italic"};
    const bool complete = static_cast<bool>(row >> code >> style >> letter);
    const auto font = std::find_if(printer.fonts.begin(), printer.fonts.end(), [&](const auto& known) { return known.code == code; });
    const auto place = std::find(styles.begin(), styles.end(), style);
    if (!complete || font == printer.fonts.end() || place == styles.end() || letter < 32 || letter > 0x10FFFF)
        throw std::runtime_error("Invalid font widths");
    auto& widths = font->widths[static_cast<size_t>(place - styles.begin())];
    int width = 0;
    bool any = false;
    for (; row >> width; ++letter) {
        if (width < 1 || width > 5000) throw std::runtime_error("Invalid font widths");
        any = true;
        if (letter < 256) widths.usual[static_cast<size_t>(letter)] = static_cast<uint16_t>(width);
        else widths.others.emplace_back(static_cast<char32_t>(letter), static_cast<uint16_t>(width));
    }
    if (!any || !row.eof()) throw std::runtime_error("Invalid font widths");
    row.clear();
}

int width_in(const LetterWidths& widths, char32_t letter) {
    if (letter < 256) return widths.usual[letter];
    const auto found = std::lower_bound(widths.others.begin(), widths.others.end(), letter,
        [](const auto& known, char32_t wanted) { return known.first < wanted; });
    return found != widths.others.end() && found->first == letter ? found->second : 0;
}

}  // namespace

bool PrinterDescription::measured() const {
    return std::any_of(fonts.begin(), fonts.end(), [](const PrinterFont& font) { return font.measured() || font.pitch != 10; });
}

const PrinterFont& PrinterDescription::font_for(int code) const {
    const int wanted = code >= 0 && code < 64 ? stand_ins[static_cast<size_t>(code)] : 0;
    const auto found = std::find_if(fonts.begin(), fonts.end(), [&](const PrinterFont& font) { return font.code == wanted; });
    return found == fonts.end() ? fonts.front() : *found;
}

int PrinterDescription::letter_width(int code, bool bold, bool italic, int half_points, char32_t letter) const {
    const auto& font = font_for(code);
    if (!font.measured()) return 1440 / std::max(1, font.pitch); // The printer has one size of it.
    int width = font.every_letter;
    if (!width) {
        const auto& own = font.widths[(bold ? 1U : 0U) + (italic ? 2U : 0U)];
        const auto& widths = own.usual[U' '] ? own : font.widths[0];
        width = width_in(widths, letter);
        if (!width) width = widths.usual[U'0'] ? widths.usual[U'0'] : 600; // A letter the font hasn't got.
    }
    return std::max(1, (width * half_points + 50) / 100); // A half point is 10 twips.
}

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
        } else if (keyword == "use") {
            // use FONT for FIRST LAST: another font prints for these numbers.
            int font = 0, first = 0, last = 0;
            std::string word;
            if (!(row >> font >> word >> first >> last) || word != "for" || !codes_used.contains(font) || first < 0 || last > 63 || first > last)
                throw std::runtime_error("Invalid stand-in font");
            for (int code = first; code <= last; ++code)
                if (!codes_used.contains(code)) printer.stand_ins[static_cast<size_t>(code)] = font;
        } else if (keyword == "every-letter") {
            int code = 0, width = 0;
            const bool complete = static_cast<bool>(row >> code >> width);
            const auto font = std::find_if(printer.fonts.begin(), printer.fonts.end(), [&](const auto& known) { return known.code == code; });
            if (!complete || font == printer.fonts.end() || width < 1 || width > 5000) throw std::runtime_error("Invalid font width");
            font->every_letter = width;
        } else if (keyword == "shape") {
            int code = 0;
            std::string shape;
            const bool complete = static_cast<bool>(row >> code >> shape);
            const auto font = std::find_if(printer.fonts.begin(), printer.fonts.end(), [&](const auto& known) { return known.code == code; });
            if (!complete || font == printer.fonts.end() || (shape != "mono" && shape != "sans" && shape != "serif"))
                throw std::runtime_error("Invalid font shape");
            font->shape = shape == "mono" ? FontShape::Mono : shape == "sans" ? FontShape::Sans : FontShape::Serif;
        } else if (keyword == "widths") {
            parse_widths_row(row, printer);
        } else {
            throw std::runtime_error("Unknown font description field: " + keyword);
        }

        // Only a comment may follow the values.
        std::string leftover;
        if (row >> leftover && leftover[0] != '#') throw std::runtime_error("Unexpected font description data");
    }

    if (!version_seen || printer.name.empty() || printer.fonts.empty() || !is_printable_ascii(printer.name))
        throw std::runtime_error("Incomplete font description");
    for (auto& font : printer.fonts) {
        if (!is_printable_ascii(font.name)) throw std::runtime_error("Font names must be ASCII");
        if (!font.pitch && !font.measured()) throw std::runtime_error("A font needs a pitch or letter widths");
        for (auto& style : font.widths) std::sort(style.others.begin(), style.others.end());
    }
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
