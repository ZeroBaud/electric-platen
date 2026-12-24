#pragma once
// Word wrap and page breaks. Printer-neutral for now: a fixed number of
// columns per line and lines per page. Fonts with their own widths come with
// the printer descriptions.
#include <vector>

#include "core/document.hpp"
#include "core/settings.hpp"

namespace ep {

struct PageSetup {
    int form_lines = 66;     // 11-inch form at 6 lines per inch
    int top_margin = 6;      // 1 inch
    int bottom_margin = 6;   // 1 inch
    int columns = 65;        // 6.5-inch line at 10 characters per inch
    int body_lines() const { return form_lines - top_margin - bottom_margin; }
};

// Screen geometry decoded independently of file reading and writing.
struct ParagraphLayout {
    enum Alignment { Left, Centre, Right, Justified };
    Alignment alignment = Left; // Placement inside the paragraph boundaries.
    int left = 0; // Left boundary distance in twips.
    int right = 0; // Right boundary distance in twips.
    int first = 0; // Signed displacement of the first line from the left boundary.
    int spacing = 0; // Signed line distance; zero uses the single-line screen base.
    int before = 0; // Blank distance before the paragraph in twips.
    int after = 0; // Blank distance after the paragraph in twips.
    bool styled = false; // External styles cannot yet supply screen geometry.
    unsigned style = 0; // Style identity retained even when geometry is unavailable.
};
// Expand the stored prefix for display without modifying the stored bytes.
ParagraphLayout paragraph_layout(const FormatBytes& bytes);

struct Line {
    size_t paragraph;       // paragraph it comes from
    size_t start;      // first character
    size_t length;     // characters, including spaces it ends with
    bool last;         // last line of its paragraph
    size_t page_number = 1; // cached page for frequent screen queries
    size_t page_line = 1;   // cached body line; rules do not consume one
    bool footnotes = false; // Display-only divider before the first note; never a cursor position.
    bool blank = false; // Spacing consumes a body line but cannot hold the cursor.
    size_t origin = 0; // Screen column of the first character, including alignment.
    std::vector<size_t> columns{}; // Justified character boundaries; empty means consecutive cells.
    bool automatic_page = false; // draw a boundary only when text fills a page
};

class Layout {
public:
    void build(const Document& doc, const PageSetup& page);

    const std::vector<Line>& lines() const { return lines_; }
    int body_lines() const { return body_lines_; }

    size_t line_of(Position position) const;           // line holding a position
    // Shared forward mapping, also usable for a wrapped line's end boundary.
    size_t screen_column(size_t line, size_t offset) const;
    size_t column_of(Position position) const;         // column on that line
    Position position_at(size_t line, size_t column) const;  // nearest position
    size_t page_of(size_t line) const { return lines_[line].page_number; }
    size_t line_on_page(size_t line) const { return lines_[line].page_line; }
    size_t pages() const;

private:
    std::vector<Line> lines_;
    int body_lines_ = 54;
};

// How a character is drawn on screen. Word's control characters get symbols
// that also exist in DOS code page 437; fields (page number, date...) show
// as a bullet. Everything else is drawn as itself.
char32_t display_char(char32_t character, bool special_field);

// Apply display preferences to one cell without changing the stored character's width.
char32_t display_char(char32_t character, bool special_field, const ViewSettings& settings);

// A fixed-pitch ruler in page coordinates; callers clip it with the document scroll offset.
std::u32string ruler_text(int columns);

// Lines of one paragraph at a given width: break after the last space that
// fits (spaces may hang past the edge), or split a word longer than a line. A
// page or section break gets a line to itself, as it is drawn as a rule.
std::vector<Line> wrap(const std::u32string& text, size_t paragraph, size_t width);

}  // namespace ep
