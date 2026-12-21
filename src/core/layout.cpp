#include "core/layout.hpp"

#include <algorithm>

namespace ep {

char32_t display_char(char32_t c, bool special_field) {
    if (special_field) return U'\u2022';         // bullet
    switch (c) {
        case 9: return U'\u2192';                 // tab: right arrow
        case 11: return U'\u2193';                // new line: down arrow
        case 12: return U'\u2261';                // page or section break: triple bar
        case 14: return U'\u2551';                // column break: double bar
        case 31: return U'-';                     // soft hyphen
        default: return c < 32 || c == 127 ? U'\u00B7' : c;   // other controls: middle dot
    }
}

std::vector<Line> wrap(const std::u32string& text, size_t para, size_t width) {
    std::vector<Line> out;
    width = std::max<size_t>(width, 1);
    size_t start = 0;
    const size_t n = text.size();
    while (true) {
        // A new-line character (Shift+Enter in Word) ends the line after it.
        size_t limit = std::min(n, start + width);
        size_t forced = start;
        while (forced < limit && text[forced] != U'\v') ++forced;
        if (forced < limit) {
            out.push_back({para, start, forced + 1 - start, false});
            start = forced + 1;
            continue;
        }
        if (n - start <= width) {
            out.push_back({para, start, n - start, true});
            break;
        }
        // Last space at or before the edge; the line ends after it and any
        // spaces that follow (they hang past the edge, as in Word).
        size_t end = 0;
        for (size_t k = start + width; ; --k) {
            if (text[k] == U' ') { end = k + 1; break; }
            if (k == start) break;
        }
        if (end == 0) end = start + width;  // a word longer than the line
        while (end < n && text[end] == U' ') ++end;
        if (end >= n) {
            out.push_back({para, start, n - start, true});
            break;
        }
        out.push_back({para, start, end - start, false});
        start = end;
    }
    return out;
}

void Layout::build(const Document& doc, const PageSetup& page) {
    lines_.clear();
    body_ = std::max(page.body_lines(), 1);
    for (size_t p = 0; p < doc.size(); ++p) {
        auto part = wrap(doc[p], p, static_cast<size_t>(std::max(page.columns, 1)));
        lines_.insert(lines_.end(), part.begin(), part.end());
    }
}

size_t Layout::line_of(Position p) const {
    // A position on a wrap boundary belongs to the next line, except at the
    // end of a paragraph.
    auto it = std::upper_bound(lines_.begin(), lines_.end(), p, [](Position pos, const Line& l) {
        return pos.para < l.para || (pos.para == l.para && pos.offset < l.start);
    });
    size_t i = static_cast<size_t>(it - lines_.begin());
    return i == 0 ? 0 : i - 1;
}

size_t Layout::column_of(Position p) const {
    return p.offset - lines_[line_of(p)].start;
}

Position Layout::at(size_t line, size_t column) const {
    line = std::min(line, lines_.size() - 1);
    const Line& l = lines_[line];
    // A wrapped line's end belongs to the next line: stop one short of it.
    size_t limit = l.last || l.length == 0 ? l.length : l.length - 1;
    return {l.para, l.start + std::min(column, limit)};
}

size_t Layout::pages() const {
    return lines_.empty() ? 1 : page_of(lines_.size() - 1);
}

}  // namespace ep
