#include "core/layout.hpp"

#include <algorithm>

namespace ep {

char32_t display_char(char32_t character, bool special_field) {
    if (special_field) return U'\u2022';         // bullet
    switch (character) {
        case 9: return U'\u2192';                 // tab: right arrow
        case 11: return U'\u2193';                // new line: down arrow
        case 14: return U'\u2551';                // column break: double bar
        case 31: return U'-';                     // soft hyphen
        default: return character < 32 || character == 127 ? U'\u00B7' : character;   // other controls: middle dot
    }
}

std::vector<Line> wrap(const std::u32string& text, size_t paragraph, size_t width) {
    std::vector<Line> lines;
    width = std::max<size_t>(width, 1);
    size_t start = 0;
    // Find each break once, rather than searching the remaining paragraph on
    // every wrapped line (which would make long paragraphs need quadratic work).
    auto next_break = std::find_if(text.begin(), text.end(), is_break);
    while (true) {
        if (start < text.size() && is_break(text[start])) {
            const bool ends_paragraph = start + 1 == text.size();
            lines.push_back({paragraph, start, 1, ends_paragraph});
            if (ends_paragraph) break;
            ++start;
            next_break = std::find_if(text.begin() + static_cast<std::ptrdiff_t>(start), text.end(), is_break);
            continue;
        }
        // Wrap the text up to the next break, or to the end of the paragraph.
        const size_t text_length = static_cast<size_t>(next_break - text.begin());
        const bool ends_paragraph = next_break == text.end();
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
            lines.push_back({paragraph, start, text_length - start, ends_paragraph});
            if (ends_paragraph) break;
            start = text_length;
            continue;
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
            lines.push_back({paragraph, start, text_length - start, ends_paragraph});
            if (ends_paragraph) break;
            start = text_length;
            continue;
        }
        lines.push_back({paragraph, start, end - start, false});
        start = end;
    }
    return lines;
}

void Layout::build(const Document& doc, const PageSetup& page) {
    lines_.clear();
    body_lines_ = std::max(page.body_lines(), 1);
    bool notes_started = false;
    for (size_t paragraph_index = 0; paragraph_index < doc.size(); ++paragraph_index) {
        for (const auto& anchor : doc.anchors(paragraph_index))
            if (!notes_started && anchor.kind == Anchor::NoteText) {
                Line divider{paragraph_index, 0, 0, false};
                divider.footnotes = true;
                lines_.push_back(divider);
                notes_started = true;
            }
        auto paragraph_lines = wrap(doc[paragraph_index], paragraph_index,
                                    static_cast<size_t>(std::max(page.columns, 1)));
        lines_.insert(lines_.end(), paragraph_lines.begin(), paragraph_lines.end());
    }
    size_t page_number = 1;
    size_t used_lines = 0;
    for (auto& line : lines_) {
        const auto& text = doc[line.paragraph];
        const bool explicit_break = line.length == 1 && is_break(text[line.start]);
        // A rule after a full page still belongs to that page, without using a line.
        if (!explicit_break && used_lines == static_cast<size_t>(body_lines_)) {
            ++page_number;
            used_lines = 0;
            line.automatic_page = true;
        }
        line.page_number = page_number;
        line.page_line = std::min(used_lines + 1, static_cast<size_t>(body_lines_));
        if (line.footnotes) continue;
        if (explicit_break) {
            // Sections start a new page for now; same-page sections await page formatting.
            ++page_number;
            used_lines = 0;
        } else {
            ++used_lines;
        }
    }
}

// Preferences only replace glyphs; layout and cursor positions retain the original text.
char32_t display_char(char32_t character, bool special_field, const ViewSettings& settings) {
    if (!special_field && character == U'\t' && !settings.tabs) return U' ';
    if (!special_field && character == U' ' && settings.spaces) return U'\u00b7';
    return display_char(character, special_field);
}

// Inch labels occupy the same columns as text at ten fixed cells per inch.
std::u32string ruler_text(int columns) {
    constexpr int kColumnsPerInch = 10; // The editor's nominal fixed-pitch screen scale.
    const int width = std::max(columns, 1);
    std::u32string ruler(static_cast<size_t>(width) + 1, U'.');
    for (int column = kColumnsPerInch; column < width; column += kColumnsPerInch) {
        const auto label = std::to_string(column / kColumnsPerInch);
        for (size_t digit = 0; digit < label.size() && column + static_cast<int>(digit) < width; ++digit)
            ruler[static_cast<size_t>(column) + digit] = static_cast<char32_t>(label[digit]);
    }
    ruler.front() = U'[';
    ruler.back() = U']';
    // Indents and tab stops await paragraph formatting; this ruler only measures the text area.
    return ruler;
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
    if (lines_[line].footnotes && line + 1 < lines_.size()) ++line;
    const Line& target_line = lines_[line];
    // A wrapped line's end belongs to the next line: stop one short of it.
    size_t last_column = target_line.last || target_line.length == 0 ? target_line.length : target_line.length - 1;
    return {target_line.paragraph, target_line.start + std::min(column, last_column)};
}

size_t Layout::pages() const {
    return lines_.empty() ? 1 : page_of(lines_.size() - 1);
}

}  // namespace ep
