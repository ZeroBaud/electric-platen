#include "core/layout.hpp"

#include <algorithm>

namespace ep {

char32_t display_char(char32_t character, bool special_field) {
    if (special_field) return U'\u2022';         // bullet
    switch (character) {
        case 9: return U'\u2192';                 // tab: right arrow
        case 11: return U'\u2193';                // new line: down arrow
        case 12: return U'\u2261';                // page or section break: triple bar
        case 14: return U'\u2551';                // column break: double bar
        case 31: return U'-';                     // soft hyphen
        default: return character < 32 || character == 127 ? U'\u00B7' : character;   // other controls: middle dot
    }
}

std::vector<Line> wrap(const std::u32string& text, size_t paragraph, size_t width) {
    std::vector<Line> lines;
    width = std::max<size_t>(width, 1);
    size_t start = 0;
    const size_t text_length = text.size();
    while (true) {
        // A new-line character (Shift+Enter in Word) ends the line after it.
        // new_line_at ends up at that character, or at `limit` if there is none.
        size_t limit = std::min(text_length, start + width);
        size_t new_line_at = start;
        while (new_line_at < limit && text[new_line_at] != U'\v') ++new_line_at;
        if (new_line_at < limit) {
            lines.push_back({paragraph, start, new_line_at + 1 - start, false});
            start = new_line_at + 1;
            continue;
        }
        if (text_length - start <= width) {
            lines.push_back({paragraph, start, text_length - start, true});
            break;
        }
        // Last space at or before the edge; the line ends after it and any
        // spaces that follow (they hang past the edge, as in Word).
        size_t end = 0;
        for (size_t candidate = start + width; ; --candidate) {
            if (text[candidate] == U' ') { end = candidate + 1; break; }
            if (candidate == start) break;
        }
        if (end == 0) end = start + width;  // a word longer than the line
        while (end < text_length && text[end] == U' ') ++end;
        if (end >= text_length) {
            lines.push_back({paragraph, start, text_length - start, true});
            break;
        }
        lines.push_back({paragraph, start, end - start, false});
        start = end;
    }
    return lines;
}

void Layout::build(const Document& doc, const PageSetup& page) {
    lines_.clear();
    body_lines_ = std::max(page.body_lines(), 1);
    for (size_t paragraph_index = 0; paragraph_index < doc.size(); ++paragraph_index) {
        auto paragraph_lines = wrap(doc[paragraph_index], paragraph_index,
                                    static_cast<size_t>(std::max(page.columns, 1)));
        lines_.insert(lines_.end(), paragraph_lines.begin(), paragraph_lines.end());
    }
}

size_t Layout::line_of(Position position) const {
    // A position on a wrap boundary belongs to the next line, except at the
    // end of a paragraph.
    // Find the first line that starts after the position; the one before holds it.
    auto next_line = std::upper_bound(lines_.begin(), lines_.end(), position, [](Position wanted, const Line& candidate) {
        return wanted.paragraph < candidate.paragraph ||
               (wanted.paragraph == candidate.paragraph && wanted.offset < candidate.start);
    });
    size_t next_index = static_cast<size_t>(next_line - lines_.begin());
    return next_index == 0 ? 0 : next_index - 1;
}

size_t Layout::column_of(Position position) const {
    return position.offset - lines_[line_of(position)].start;
}

Position Layout::position_at(size_t line, size_t column) const {
    line = std::min(line, lines_.size() - 1);
    const Line& target_line = lines_[line];
    // A wrapped line's end belongs to the next line: stop one short of it.
    size_t last_column = target_line.last || target_line.length == 0 ? target_line.length : target_line.length - 1;
    return {target_line.paragraph, target_line.start + std::min(column, last_column)};
}

size_t Layout::pages() const {
    return lines_.empty() ? 1 : page_of(lines_.size() - 1);
}

}  // namespace ep
