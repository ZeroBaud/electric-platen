#pragma once
// Word wrap and page breaks. Printer-neutral for now: a fixed number of
// columns per line and lines per page. Fonts with their own widths come with
// the printer descriptions.
#include <vector>

#include "core/document.hpp"

namespace ep {

struct PageSetup {
    int form_lines = 66;     // 11-inch form at 6 lines per inch
    int top_margin = 6;      // 1 inch
    int bottom_margin = 6;   // 1 inch
    int columns = 65;        // 6.5-inch line at 10 characters per inch
    int body_lines() const { return form_lines - top_margin - bottom_margin; }
};

struct Line {
    size_t paragraph;       // paragraph it comes from
    size_t start;      // first character
    size_t length;     // characters, including spaces it ends with
    bool last;         // last line of its paragraph
};

class Layout {
public:
    void build(const Document& doc, const PageSetup& page);

    const std::vector<Line>& lines() const { return lines_; }
    int body_lines() const { return body_lines_; }

    size_t line_of(Position position) const;           // line holding a position
    size_t column_of(Position position) const;         // column on that line
    Position position_at(size_t line, size_t column) const;  // nearest position
    size_t page_of(size_t line) const { return line / static_cast<size_t>(body_lines_) + 1; }
    size_t line_on_page(size_t line) const { return line % static_cast<size_t>(body_lines_) + 1; }
    size_t pages() const;

private:
    std::vector<Line> lines_;
    int body_lines_ = 54;
};

// How a character is drawn on screen. Word's control characters get symbols
// that also exist in DOS code page 437; fields (page number, date...) show
// as a bullet. Everything else is drawn as itself.
char32_t display_char(char32_t character, bool special_field);

// Lines of one paragraph at a given width: break after the last space that
// fits (spaces may hang past the edge), or split a word longer than a line.
std::vector<Line> wrap(const std::u32string& text, size_t paragraph, size_t width);

}  // namespace ep
