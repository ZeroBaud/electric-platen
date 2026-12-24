#include "core/layout.hpp"

#include <algorithm>

namespace ep {

// Microsoft Word 5.0 Binary File Format (19 May 1989), Appendix PAP:
// bytes 0/1 hold fStyled/stc and jc; words 4,6,8,10,12,14 hold
// dxaRight, dxaLeft, dxaLeft1, dyaLine, dyaBefore and dyaAfter.
// The FCHP/FPAP section defines omitted suffixes as default properties.
// Neither its PAP listing nor the samples prove every omitted default;
// zero is our plain screen fallback (including unstyled and single spacing).
ParagraphLayout paragraph_layout(const FormatBytes& bytes) {
    constexpr size_t style_byte = 0, alignment_byte = 1;
    constexpr size_t right_word = 4, left_word = 6, first_word = 8;
    constexpr size_t spacing_word = 10, before_word = 12, after_word = 14;
    constexpr unsigned styled_mask = 1, alignment_mask = 3; // Low PAP bit and low two alignment bits.
    constexpr unsigned style_shift = 1, byte_bits = 8; // Style follows fStyled; words are little endian.
    // Read each missing byte separately: a prefix may end halfway through a word.
    const auto byte = [&](size_t offset) -> unsigned {
        return offset < bytes.size() ? static_cast<unsigned char>(bytes[offset]) : 0;
    };
    const auto word = [&](size_t offset) -> int {
        return static_cast<int>(byte(offset) | (byte(offset + 1) << byte_bits));
    };
    // Word declares dxaLeft1 signed and describes the signed Auto line sentinel.
    const auto signed_word = [&](size_t offset) -> int {
        constexpr int sign_bit = 32768, word_range = 65536;
        const int value = word(offset);
        return value >= sign_bit ? value - word_range : value;
    };
    ParagraphLayout result;
    result.styled = (byte(style_byte) & styled_mask) != 0;
    result.style = byte(style_byte) >> style_shift;
    result.alignment = static_cast<ParagraphLayout::Alignment>(byte(alignment_byte) & alignment_mask);
    result.right = word(right_word);
    result.left = word(left_word);
    result.first = signed_word(first_word);
    result.spacing = signed_word(spacing_word);
    result.before = word(before_word);
    result.after = word(after_word);
    return result;
}

// Round twips symmetrically to the nearest screen cell, including hanging indents.
static int cells(int twips, int scale) {
    return twips < 0 ? -((-twips + scale / 2) / scale) : (twips + scale / 2) / scale;
}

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

// First-line width differs only for formatted paragraphs; the public wrapper stays plain.
static std::vector<Line> wrap_widths(const std::u32string& text, size_t paragraph,
                                     size_t width, size_t first_width) {
    std::vector<Line> lines;
    width = std::max<size_t>(width, 1);
    size_t start = 0;
    // Find each break once, rather than searching the remaining paragraph on
    // every wrapped line (which would make long paragraphs need quadratic work).
    auto next_break = std::find_if(text.begin(), text.end(), is_break);
    const size_t following_width = width;
    while (true) {
        width = start == 0 ? first_width : following_width;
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

std::vector<Line> wrap(const std::u32string& text, size_t paragraph, size_t width) {
    return wrap_widths(text, paragraph, std::max<size_t>(width, 1), std::max<size_t>(width, 1));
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
        auto properties = paragraph_layout(doc.para_format(paragraph_index));
        if (properties.styled) properties = ParagraphLayout{};
        constexpr int twips_per_column = 144; // Fixed ten characters per inch.
        constexpr int twips_per_line = 240; // Fixed six screen lines per inch.
        const int page_width = std::max(page.columns, 1);
        const int left = std::clamp(cells(properties.left, twips_per_column), 0, page_width - 1);
        const int right = std::clamp(cells(properties.right, twips_per_column), 0, page_width - left - 1);
        const int first_left = std::clamp(left + cells(properties.first, twips_per_column), 0, page_width - right - 1);
        auto paragraph_lines = wrap_widths(doc[paragraph_index], paragraph_index,
            static_cast<size_t>(page_width - left - right), static_cast<size_t>(page_width - first_left - right));
        // Spacing rows precede their text and use its offset; line_of skips them.
        const auto blanks = [&](int count, size_t offset) {
            for (int remaining = count; remaining > 0; --remaining) {
                Line blank{paragraph_index, offset, 0, false};
                blank.blank = true;
                lines_.push_back(std::move(blank));
            }
        };
        blanks(cells(properties.before, twips_per_line), 0);
        for (size_t line_index = 0; line_index < paragraph_lines.size(); ++line_index) {
            auto& line = paragraph_lines[line_index];
            const auto& text = doc[paragraph_index];
            const bool rule = line.length && is_break(text[line.start]);
            if (!rule) {
                const size_t boundary = static_cast<size_t>(line_index == 0 ? first_left : left);
                const size_t available = static_cast<size_t>(page_width - right) - boundary;
                size_t visible = line.length;
                while (visible && (text[line.start + visible - 1] == U' ' || text[line.start + visible - 1] == U'\v')) --visible;
                const size_t extra = available > visible ? available - visible : 0;
                line.origin = boundary;
                if (properties.alignment == ParagraphLayout::Centre) line.origin += extra / 2;
                if (properties.alignment == ParagraphLayout::Right) line.origin += extra;
                if (properties.alignment == ParagraphLayout::Justified && !line.last &&
                    line.length && text[line.start + line.length - 1] != U'\v') {
                    size_t first_word = 0;
                    while (first_word < visible && text[line.start + first_word] == U' ') ++first_word;
                    size_t spaces = 0;
                    for (size_t character = first_word; character < visible; ++character)
                        if (text[line.start + character] == U' ') ++spaces;
                    if (spaces) {
                        line.columns.reserve(line.length + 1);
                        size_t column = boundary, seen_spaces = 0;
                        for (size_t character = 0; character <= line.length; ++character) {
                            line.columns.push_back(column++);
                            if (character > first_word && character < visible && text[line.start + character] == U' ') {
                                column += extra / spaces + (seen_spaces < extra % spaces ? 1 : 0);
                                ++seen_spaces;
                            }
                        }
                    }
                }
            }
            lines_.push_back(std::move(line));
            if (!rule)
                blanks(std::max(0, cells(properties.spacing, twips_per_line) - 1),
                       line_index + 1 < paragraph_lines.size() ? paragraph_lines[line_index + 1].start : doc[paragraph_index].size());
        }
        // Keep trailing spacing before the following paragraph, never a cursor stop.
        blanks(cells(properties.after, twips_per_line), doc[paragraph_index].size());
    }
    size_t page_number = 1;
    size_t used_lines = 0;
    for (auto& line : lines_) {
        const auto& text = doc[line.paragraph];
        const bool explicit_break = !line.blank && line.length == 1 && is_break(text[line.start]);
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
    // The ruler measures page coordinates; tab-stop markers remain a later feature.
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
    size_t found = next_index == 0 ? 0 : next_index - 1;
    while (found && (lines_[found].blank || lines_[found].footnotes)) --found;
    return found;
}

size_t Layout::screen_column(size_t line, size_t offset) const {
    const auto& target = lines_[line];
    const size_t relative = std::min(offset - target.start, target.length);
    return target.columns.empty() ? target.origin + relative : target.columns[relative];
}

size_t Layout::column_of(Position position) const {
    return screen_column(line_of(position), position.offset);
}

Position Layout::position_at(size_t line, size_t column) const {
    line = std::min(line, lines_.size() - 1);
    while ((lines_[line].footnotes || lines_[line].blank) && line + 1 < lines_.size()) ++line;
    while (line && (lines_[line].footnotes || lines_[line].blank)) --line;
    const Line& target_line = lines_[line];
    // A wrapped line's end belongs to the next line: stop one short of it.
    size_t last_column = target_line.last || target_line.length == 0 ? target_line.length : target_line.length - 1;
    size_t relative = 0;
    if (target_line.columns.empty())
        relative = column > target_line.origin ? std::min(column - target_line.origin, last_column) : 0;
    else {
        const auto end = target_line.columns.begin() + static_cast<std::ptrdiff_t>(last_column + 1);
        auto nearest = std::lower_bound(target_line.columns.begin(), end, column);
        relative = nearest == end ? last_column : static_cast<size_t>(nearest - target_line.columns.begin());
        if (nearest != end && relative && column - target_line.columns[relative - 1] < target_line.columns[relative] - column) --relative;
    }
    return {target_line.paragraph, target_line.start + relative};
}

size_t Layout::pages() const {
    return lines_.empty() ? 1 : page_of(lines_.size() - 1);
}

}  // namespace ep
