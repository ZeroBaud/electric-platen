#include "core/layout.hpp"

#include <algorithm>
#include "core/worddoc.hpp"
#include "core/utf8.hpp"
#include "core/character.hpp"
#include "core/formatting.hpp"
#include "core/printer.hpp"

namespace ep {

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
// Whether a paragraph holds nothing but letters, spaces and the like: no tab, break, new-line
// character, field or section mark. One look at the text then saves several others.
static bool only_ordinary(const std::u32string& text) {
    // Taking off a space makes every control character very large, so one comparison finds
    // those and the section marks, which lie above all real characters.
    constexpr uint32_t ordinary_characters = kFirstSectionBreak - U' ';
    const char32_t* character = text.data();
    const char32_t* const end = character + text.size();
    while (character != end && static_cast<uint32_t>(*character) - U' ' < ordinary_characters) ++character;
    return character == end;
}
// Breaks ordinary text into lines, straight onto the end of `lines`, by the rules of
// wrap_widths below: at the last space that fits, with further spaces hanging past the edge.
static void wrap_ordinary(const std::u32string& text, size_t paragraph, size_t width, size_t first_width, std::vector<Line>& lines) {
    size_t start = 0;
    size_t available = std::max<size_t>(first_width, 1);
    while (text.size() - start > available) {
        size_t end = start + available;
        while (end > start && text[end] != U' ') --end;
        end = text[end] == U' ' ? end + 1 : start + available;   // or a word longer than the line
        while (end < text.size() && text[end] == U' ') ++end;
        if (end == text.size()) break;
        lines.push_back({paragraph, start, end - start, false});
        start = end;
        available = std::max<size_t>(width, 1);
    }
    lines.push_back({paragraph, start, text.size() - start, true});
}
static std::vector<Line> wrap_widths(const std::u32string& text, size_t paragraph,
                                     size_t width, size_t first_width, bool column_breaks = false) {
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
        while (new_line_at < limit && text[new_line_at] != U'\v' && (!column_breaks || text[new_line_at] != 14)) ++new_line_at;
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

// Inspect cached field flags without looking through stored text.
void Layout::set_fields(size_t paragraph, unsigned char fields) {
    unsigned char& held = paragraph_fields_[paragraph];
    page_field_paragraphs_ += (fields & PageField ? 1U : 0U) - (held & PageField ? 1U : 0U);
    clock_field_paragraphs_ += (fields & ClockField ? 1U : 0U) - (held & ClockField ? 1U : 0U);
    held = fields;
}

void Layout::build(const Document& doc, const PageSetup& page, const std::tm& clock, int default_tab_twips) {
    if (breaks_ != page.breaks) invalidate();
    breaks_ = page.breaks;
    printer_ = page.printer;
    unit_ = printer_ ? 1 : 144; // Ten cells per inch on the screen.
    known_look_ = {};
    const int tab_cells = std::max(1, (default_tab_twips + unit_ / 2) / unit_);
    // Only what a date or time field shows matters; seconds would spoil every reuse.
    const bool same_clock = clock.tm_min == clock_.tm_min && clock.tm_hour == clock_.tm_hour &&
        clock.tm_mday == clock_.tm_mday && clock.tm_mon == clock_.tm_mon && clock.tm_year == clock_.tm_year;
    // Page fields depend on every page before them, so documents with them are built whole.
    const bool reusable = tab_cells == tab_cells_ && !lines_.empty() && field_pages_.empty() && (same_clock || !holds(ClockField));
    clock_ = clock;
    tab_cells_ = tab_cells;
    if (reusable && update(doc, page) && (!holds(PageField) || page.layout_width)) return;
    field_pages_.clear();
    build_pass(doc, page);
    if (!holds(PageField) || page.layout_width) return;
    field_pages_.resize(doc.size());
    for (size_t paragraph = 0; paragraph < doc.size(); ++paragraph) field_pages_[paragraph].assign(doc[paragraph].size(), 1);
    for (const auto& line : lines())
        for (size_t offset = line.start; offset < line.start + line.length; ++offset) field_pages_[line.paragraph][offset] = line.page_number;
    build_pass(doc, page);
}

// Compare stored decoration and geometry only; joining equal neighbours is
// a screen convention because Appendix PAP does not specify joining rules.
bool Layout::joined(const Document& doc, size_t first, size_t second) const {
    const auto& first_format = doc.shown_para_format(first);
    const auto& second_format = doc.shown_para_format(second);
    // Borders cannot join across running areas or from a running area into the body.
    const auto running_code = [](const FormatBytes& properties) {
        return properties.size() > 16 ? static_cast<unsigned char>(properties[16]) & 15 : 0;
    };
    if (running_code(first_format) != running_code(second_format)) return false;
    if (positioned_paragraph(first_format) || positioned_paragraph(second_format)) return false;
    const auto before = paragraph_layout(first_format);
    const auto after = paragraph_layout(second_format);
    return before.border_type == ParagraphLayout::BoxBorder && after.border_type == ParagraphLayout::BoxBorder &&
        before.border_style == after.border_style && before.border_color == after.border_color &&
        before.left == after.left && before.right == after.right &&
        paragraph_columns_[first] == paragraph_columns_[second] &&
        std::none_of(doc[first].begin(), doc[first].end(), is_break);
}

// The fields a paragraph holds: special characters 1, 2 and 3 mean page, date and time.
unsigned char Layout::fields_in(const Document& doc, size_t paragraph) {
    unsigned char fields = 0;
    const auto& text = doc[paragraph];
    for (size_t offset = 0; offset < text.size(); ++offset)
        if (is_shown_field(text[offset]) && is_field(doc.shown_char_format(paragraph, offset)))
            fields |= text[offset] == 1 ? PageField : is_note_number(text[offset]) ? NoteField : ClockField;
    return fields;
}

// Footnotes are numbered from 1 in each section (MS 1989, "Footnotes"). A note's own text
// begins with the number of its reference: the third reference has the third text.
void Layout::number_notes(const Document& doc) {
    note_marks_.assign(doc.size(), {});
    note_count_ = highest_note_ = 0;
    std::vector<uint16_t> numbers; // Of all references in order; 0 for one with a mark of its own.
    size_t number = 0, text_index = 0;
    for (size_t paragraph = 0; paragraph < doc.size(); ++paragraph) {
        const auto& anchors = doc.anchors(paragraph);
        if (anchors.empty() && !doc.section_breaks(paragraph)) continue;
        NoteMarks marks;
        marks.first = static_cast<uint16_t>(number + 1);
        std::vector<size_t> references;
        for (const auto& anchor : anchors) {
            if (anchor.kind == Anchor::NoteReference) references.push_back(anchor.offset);
            if (anchor.kind != Anchor::NoteText) continue;
            marks = {text_index < numbers.size() ? numbers[text_index] : uint16_t(0), 1};
            ++text_index;
        }
        std::sort(references.begin(), references.end());
        const auto& text = doc[paragraph];
        size_t seen = 0; // How far section breaks have been looked for.
        for (const size_t offset : references) {
            for (; seen < offset; ++seen) if (is_section_break(text[seen])) number = 0;
            const bool automatic = offset < text.size() && is_note_number(text[offset]);
            numbers.push_back(automatic ? static_cast<uint16_t>(++number) : uint16_t(0));
            highest_note_ = std::max(highest_note_, number);
            ++marks.count;
        }
        for (; seen < text.size(); ++seen) if (is_section_break(text[seen])) number = 0;
        note_count_ += marks.count;
        note_marks_[paragraph] = marks;
    }
}

size_t Layout::note_number(const Document& doc, Position position) const {
    size_t number = note_marks_[position.paragraph].first;
    const auto& text = doc[position.paragraph];
    for (size_t offset = 0; offset < position.offset; ++offset) {
        if (is_section_break(text[offset])) number = 1;
        else if (is_note_number(text[offset]) && is_field(doc.shown_char_format(position.paragraph, offset))) ++number;
    }
    return number;
}

// The first paragraph that starts a note, or the paragraph count if there are none.
static size_t first_note(const Document& doc) {
    for (size_t paragraph = 0; paragraph < doc.size(); ++paragraph)
        for (const auto& anchor : doc.anchors(paragraph))
            if (anchor.kind == Anchor::NoteText) return paragraph;
    return doc.size();
}

// Rebuild rows from stored characters, keeping every screen-only expansion out of the document.
void Layout::build_pass(const Document& doc, const PageSetup& page) {
    unchanged_tail_ = static_cast<size_t>(-1);
    same_page_shape_ = false;
    ++revision_;
    changed_from_ = 0;
    layout_width_ = page.layout_width;
    if (page.layout_width) final_properties_ = doc.shown_final_section();
    std::vector<Line> built;
    measure_sections(doc, page, paragraph_columns_, paragraph_heights_);
    overflow_ = 0;
    widest_columns_ = paragraph_columns_[0];
    for (const int columns : paragraph_columns_) widest_columns_ = std::max(widest_columns_, columns);
    if (page.layout_width) {
        for (size_t paragraph = 0; paragraph < doc.size(); ++paragraph)
            widest_columns_ = std::max(widest_columns_, sections_[paragraph].width * sections_[paragraph].count +
                sections_[paragraph].gap * (sections_[paragraph].count - 1));
    }
    positioned_paragraphs_.clear();
    update_positions(doc, 0, 0, doc.size());
    running_paragraphs_.clear();
    update_running(doc, 0, 0, doc.size());
    first_note_ = first_note(doc);
    number_notes(doc);
    stamps_.assign(doc.size(), 0);
    paragraph_fields_.assign(doc.size(), 0);
    page_field_paragraphs_ = clock_field_paragraphs_ = 0;
    paragraph_breaks_.assign(doc.size(), 0);
    document_version_ = doc.version();
    page_columns_ = page.columns;
    page_lines_ = page.body_lines();
    const bool own_final = doc.has_section_table || doc.has_final_section;
    final_width_ = own_final ? static_cast<int>(doc.shown_final_section().column_width) : -1;
    final_height_ = own_final ? static_cast<int>(doc.shown_final_section().text_height) : -1;
    for (size_t paragraph = 0; paragraph < doc.size(); ++paragraph) {
        stamps_[paragraph] = doc.stamp(paragraph);
        paragraph_breaks_[paragraph] = doc.section_breaks(paragraph) != 0;
        set_fields(paragraph, fields_in(doc, paragraph));
        if (page.layout_width && (paragraph_fields_[paragraph] & PageField))
            view_field_pages_[paragraph].resize(doc[paragraph].size(), 1);
        append_paragraph(doc, paragraph, built);
    }
    measure_overflow(built);
    lines_.assign(std::move(built));
    numbered_ = 0;
    renumbered_ = changed_until_ = lines_.size();
    renumber_by_ = 0;
    body_lines_ = paragraph_heights_.back();
}

bool Layout::update(const Document& doc, const PageSetup& page) {
    const bool own_final = doc.has_section_table || doc.has_final_section;
    if (final_width_ != (own_final ? static_cast<int>(doc.shown_final_section().column_width) : -1) ||
        final_height_ != (own_final ? static_cast<int>(doc.shown_final_section().text_height) : -1)) return false;
    if (page.layout_width && own_final && final_properties_ != doc.shown_final_section()) return false;
    const size_t old_size = stamps_.size(), new_size = doc.size();
    if (page.layout_width != layout_width_) return false;
    if (page.columns != page_columns_ || page.body_lines() != page_lines_) return false;
    // Paragraphs that are unchanged at the start and at the end of the document.
    const size_t shorter = std::min(old_size, new_size);
    // The document knows where recent edits were; only their neighbourhood needs comparing.
    const auto untouched = doc.untouched_since(document_version_).value_or(Document::Untouched{0, 0});
    size_t before = std::min(untouched.before, shorter);
    size_t after = std::min(untouched.after, shorter - before);
    while (before < shorter && stamps_[before] == doc.stamp(before)) ++before;
    while (after < shorter - before && stamps_[old_size - 1 - after] == doc.stamp(new_size - 1 - after)) ++after;
    if (before == shorter && old_size == new_size) {
        document_version_ = doc.version();
        return true;
    }
    // Nothing in common means another document, whose page size may differ too.
    if (before + after == 0) return false;
    // A section break sets the width of everything before it, so adding or removing one
    // changes more than its own paragraph.
    for (size_t paragraph = before; paragraph < old_size - after; ++paragraph) if (paragraph_breaks_[paragraph]) return false;
    for (size_t paragraph = before; paragraph < new_size - after; ++paragraph) if (doc.section_breaks(paragraph)) return false;
    // Two boxes that touch share one border, so a box beside the change is redone with it.
    const auto boxed = [&](size_t paragraph) {
        constexpr size_t border_byte = 16; // Kind of border in bits 4 and 5: see paragraph_layout.
        const auto& format = doc.shown_para_format(paragraph);
        return format.size() > border_byte && (static_cast<unsigned char>(format[border_byte]) >> 4 & 3) == ParagraphLayout::BoxBorder;
    };
    if (before && boxed(before - 1)) --before;
    if (after && boxed(new_size - after)) --after;
    const size_t old_end = old_size - after, new_end = new_size - after;
    for (size_t paragraph = before; paragraph < old_end; ++paragraph) if (paragraph_breaks_[paragraph]) return false;
    // Text added after the very last paragraph may start a section with another width.
    // Removing all of the last section's text may leave only sections of another width.
    if (old_end == old_size && (old_end == before || new_end == before)) return false;
    // The footnote divider belongs to the first note: find it again only where it can have moved.
    if (first_note_ >= before) {
        size_t note = before;
        const auto starts_note = [&](size_t paragraph) {
            return std::any_of(doc.anchors(paragraph).begin(), doc.anchors(paragraph).end(),
                               [](const Anchor& anchor) { return anchor.kind == Anchor::NoteText; });
        };
        while (note < new_end && !starts_note(note)) ++note;
        if (note == new_end) {
            // The first note was among the paragraphs replaced: another one further on now leads.
            if (first_note_ < old_end) return false;
            note = first_note_ - old_end + new_end;
        } else if (first_note_ >= old_end && first_note_ < old_size) return false; // That one lost its divider.
        first_note_ = note;
    }
    document_version_ = doc.version();
    const size_t replaced = old_end - before, replacing = new_end - before;
    size_t old_notes = 0, new_notes = 0;
    bool breaks = false;
    for (size_t paragraph = before; paragraph < old_end; ++paragraph) {
        old_notes += note_marks_[paragraph].count;
        breaks = breaks || paragraph_breaks_[paragraph];
    }
    for (size_t paragraph = before; paragraph < new_end; ++paragraph) {
        for (const auto& anchor : doc.anchors(paragraph))
            new_notes += anchor.kind == Anchor::NoteReference || anchor.kind == Anchor::NoteText;
        breaks = breaks || doc.section_breaks(paragraph);
    }
    const bool same_paragraph = replaced == 1 && replacing == 1 && old_notes == new_notes;
    if ((note_count_ || new_notes) && (breaks || ((old_notes || new_notes) && !same_paragraph))) {
        const size_t highest_before = highest_note_;
        number_notes(doc);
        // Lines are laid out for the digits of their numbers, so more digits mean laying out anew.
        if (std::max(highest_before, highest_note_) > 9) return false;
    } else if (!same_paragraph) note_marks_.replace(before, replaced, replacing, NoteMarks{});
    stamps_.replace(before, replaced, replacing, 0);
    if (page.layout_width)
        view_field_pages_.replace(before, replaced, std::vector<std::vector<size_t>>(replacing));
    // Take the old paragraphs out of the field counts before their places are used again.
    for (size_t paragraph = before; paragraph < old_end; ++paragraph) set_fields(paragraph, 0);
    paragraph_fields_.replace(before, replaced, replacing, 0);
    paragraph_breaks_.replace(before, replaced, replacing, 0);
    // Without a break among them, the changed paragraphs are all in one section: that of
    // the paragraph after them, or at the end of the document the one they already had.
    const auto resize_section = [&](GapList<int>& list) {
        const int value = list[old_end < old_size ? old_end : old_end - 1];
        list.replace(before, replaced, replacing, value);
    };
    if (old_end != new_end) {
        const auto start = section_starts_[old_end < old_size ? old_end : old_end - 1];
        section_starts_.replace(before, replaced, replacing, start);
        resize_section(paragraph_columns_);
        resize_section(paragraph_twips_);
        resize_section(paragraph_heights_);
        if (page.layout_width && !sections_.empty()) {
            const auto section = sections_[old_end < old_size ? old_end : old_end - 1];
            sections_.replace(before, old_end - before, std::vector<SectionGeometry>(new_end - before, section));
        }
    }
    const auto old_position = std::lower_bound(positioned_paragraphs_.begin(), positioned_paragraphs_.end(), before);
    const bool edited_position = old_position != positioned_paragraphs_.end() && *old_position < old_end;
    const auto old_running = std::lower_bound(running_paragraphs_.begin(), running_paragraphs_.end(), before);
    const bool edited_running = old_running != running_paragraphs_.end() && *old_running < old_end;
    const bool positions_were_empty = positioned_paragraphs_.empty();
    const bool running_was_empty = running_paragraphs_.empty();
    update_running(doc, before, old_end, new_end);
    update_positions(doc, before, old_end, new_end);
    std::vector<Line> rebuilt;
    for (size_t paragraph = before; paragraph < new_end; ++paragraph) {
        stamps_[paragraph] = doc.stamp(paragraph);
        set_fields(paragraph, fields_in(doc, paragraph));
        if (page.layout_width && (paragraph_fields_[paragraph] & PageField))
            view_field_pages_[paragraph].resize(doc[paragraph].size(), 1);
        append_paragraph(doc, paragraph, rebuilt);
    }
    measure_overflow(rebuilt);
    // Swap the lines in place. Those after them keep their old numbers until settle() reaches them.
    const size_t first_line = first_line_of(before);
    const size_t old_end_line = first_line_of(old_end), old_count = lines_.size();
    // The change must begin among settled lines, for page counting to go on from there.
    settle(first_line);
    // Lines before `renumbered_` are right as they stand; the others still owe an earlier change.
    // Bring the first of them up to date where this change reaches in among them.
    while (renumbered_ < old_end_line) lines_[renumbered_++].paragraph += renumber_by_;
    if (renumbered_ == old_count) {
        // Nothing is owed: let the lines after this change start owing it.
        renumbered_ = old_end_line;
        renumber_by_ = 0;
    }
    const size_t settled_end = std::max(renumbered_, old_end_line);
    const size_t added = rebuilt.size(), removed = old_end_line - first_line;
    same_page_shape_ = added == removed && old_end == new_end && running_was_empty &&
        running_paragraphs_.empty() && positions_were_empty == positioned_paragraphs_.empty();
    edited_first_ = first_line;
    edited_end_ = first_line + added;
    for (size_t index = 0; same_page_shape_ && index < added; ++index) {
        const auto& old = lines_[first_line + index];
        const auto& fresh = rebuilt[index];
        same_page_shape_ = old.break_rule == fresh.break_rule && old.following_start == fresh.following_start &&
            old.running == fresh.running && old.keep == fresh.keep && old.footnotes == fresh.footnotes &&
            old.picture_row == fresh.picture_row && old.picture_height == fresh.picture_height &&
            old.column_break == fresh.column_break && old.blank == fresh.blank &&
            old.outside == fresh.outside && old.last == fresh.last && old.border_rule == fresh.border_rule &&
            old.picture_width == fresh.picture_width;
    }
    lines_.replace(first_line, removed, std::move(rebuilt));
    const size_t end_line = first_line + added;
    unchanged_tail_ = old_size == new_size && added == removed ? end_line : static_cast<size_t>(-1);
    const auto moved = [&](size_t index) { return index - old_end_line + end_line; }; // From old to new places.
    if (old_end != new_end) {
        const size_t difference = new_end - old_end; // Wraps round when paragraphs were removed.
        // Few lines lie between this change and the last; the rest only add up what they owe.
        for (size_t index = end_line; index < moved(settled_end); ++index) lines_[index].paragraph += difference;
        renumber_by_ += difference;
    }
    renumbered_ = moved(settled_end);
    // Page numbers agree with one another from the furthest place that was changed or not yet counted.
    const auto still_uneven = [&](size_t index) { return index > old_end_line ? moved(index) : end_line; };
    changed_until_ = std::max(still_uneven(changed_until_), numbered_ < old_count ? still_uneven(numbered_) : end_line);
    ++revision_;
    changed_from_ = keep_restart(first_line);
    if (old_end != new_end && !running_paragraphs_.empty()) changed_from_ = 0;
    const auto running = std::lower_bound(running_paragraphs_.begin(), running_paragraphs_.end(), before);
    if (edited_running || (running != running_paragraphs_.end() && *running < new_end)) {
        changed_from_ = 0; unchanged_tail_ = static_cast<size_t>(-1);
    }
    const auto position = std::lower_bound(positioned_paragraphs_.begin(), positioned_paragraphs_.end(), before);
    if (edited_position || (position != positioned_paragraphs_.end() && *position < new_end)) {
        // A positioned block can cross a sheet boundary. Editing any of its
        // paragraphs changes the earlier exclusion and the following continuation.
        size_t block_begin = before;
        while (block_begin && positioned_paragraph(doc.shown_para_format(block_begin - 1))) --block_begin;
        changed_from_ = std::min(changed_from_, first_line_of(block_begin));
        unchanged_tail_ = static_cast<size_t>(-1);
    }
    numbered_ = changed_from_;
    body_lines_ = paragraph_heights_.back();
    return true;
}

size_t Layout::letter_width(const Document& doc, size_t paragraph, size_t offset, char32_t letter) const {
    if (!printer_) return 1;
    auto& look = known_look_;
    const uint32_t id = doc.char_format_id(paragraph, offset);
    if (look.paragraph != paragraph || look.format != id) {
        const auto& format = doc.shown_char_format(paragraph, offset);
        look = {paragraph, id, character_value(format, CharacterField::Font), character_value(format, CharacterField::Size),
            character_value(format, CharacterField::Bold) != 0, character_value(format, CharacterField::Italic) != 0,
            character_value(format, CharacterField::Capitals) != 0, character_value(format, CharacterField::SmallCapitals) != 0};
    }
    int half_points = look.half_points;
    if ((look.capitals || look.small_capitals) && letter >= U'a' && letter <= U'z') {
        letter -= U'a' - U'A';
        if (look.small_capitals) half_points = small_capital_size(half_points);
    }
    return static_cast<size_t>(printer_->letter_width(look.font, look.bold, look.italic, half_points, letter));
}

size_t Layout::reach(const Document& doc, size_t paragraph, size_t offset) const {
    if (!printer_) return 1;
    const char32_t character = doc[paragraph][offset];
    return character < U' ' || is_break(character) ? 0 : letter_width(doc, paragraph, offset, character); // Marks leave no ink.
}

size_t Layout::reach(const Document& doc, size_t paragraph, size_t offset, const std::u32string& shown) const {
    if (!printer_) return shown.size();
    size_t width = 0;
    for (const char32_t letter : shown) width += letter_width(doc, paragraph, offset, letter);
    return width;
}

// Word's automatic line spacing makes room for the tallest letter; any other spacing is kept as it is.
int Layout::extra_rows(const Document& doc, const Line& line) const {
    int tallest = 0;
    for (size_t offset = line.start; offset < line.start + line.length; ++offset)
        tallest = std::max(tallest, character_value(doc.shown_char_format(line.paragraph, offset), CharacterField::Size));
    return std::max(0, (tallest * 10 + 239) / 240 - 1); // Half points are 10 twips, rows 240.
}

// A stored tab remains one editable character, even when its stop exceeds the free row.
size_t Layout::tab_width(const Document& doc, size_t paragraph, size_t offset,
                         const ParagraphLayout& properties, size_t column, size_t limit) const {
    const auto& stored = doc[paragraph];
    size_t following = 0, decimal = 0;
    bool found_decimal = false;
    for (size_t look = offset + 1; look < stored.size() && stored[look] != U'\t' && stored[look] != U'\v' && !is_break(stored[look]); ++look) {
        if (stored[look] == U'.' && !found_decimal) {
            decimal = following;
            found_decimal = true;
        }
        following += is_field(doc.shown_char_format(paragraph, look)) ? reach(doc, paragraph, look, field_text(stored[look], field_value(doc, {paragraph, look}, 1))) : reach(doc, paragraph, look);
    }
    if (!found_decimal) decimal = following;
    size_t stop = 0;
    for (const auto& tab : properties.tabs) {
        const size_t position = static_cast<size_t>(std::max(0, cells(tab.position, unit_)));
        if (position <= column || tab.kind == ParagraphLayout::BarTab) continue;
        const size_t adjustment = tab.kind == ParagraphLayout::CentreTab ? following / 2 : tab.kind == ParagraphLayout::RightTab ? following : tab.kind == ParagraphLayout::DecimalTab ? decimal : 0;
        if (position > column + adjustment && position - adjustment + following <= limit) {
            stop = position - adjustment;
            break;
        }
    }
    if (!stop) {
        const size_t base = properties.tabs.empty() ? 0 : static_cast<size_t>(std::max(0, cells(properties.tabs.back().position, unit_)));
        stop = column < base ? base : base + ((column - base) / static_cast<size_t>(tab_cells_) + 1) * static_cast<size_t>(tab_cells_);
    }
    // A stop beyond the edge wraps following text, retaining the tab itself.
    return stop > limit ? std::max<size_t>(1, limit > column ? limit - column : 1) : stop - column;
}

// Resolve tabs and fields only for paragraphs that contain them.
template<bool Fragment>
std::vector<Line> Layout::expanded_lines(const Document& doc, size_t paragraph_index,
                                        const ParagraphLayout& properties, int left, int right, int first_left, size_t start, int width_override) const {
    const int page_width = Fragment || width_override ? width_override : layout_width_ && positioned_paragraph(doc.shown_para_format(paragraph_index)) ?
        position_width(doc, paragraph_index, paragraph_columns_[paragraph_index]) : paragraph_columns_[paragraph_index];
    const auto& stored = doc[paragraph_index];
    std::vector<Line> paragraph_lines;
    const std::vector<size_t> empty_hints; // Draft fields without a pagination pass use page one.

    do {
        Line line{paragraph_index, start, 0, false};
        const size_t boundary = static_cast<size_t>(start == 0 ? first_left : left);
        const size_t limit = static_cast<size_t>(page_width - right);
        size_t column = boundary;
        line.columns.push_back(column);
        size_t last_space = start;
        while (start + line.length < stored.size()) {
            const size_t offset = start + line.length;
            const char32_t character = stored[offset];
            if (is_break(character)) break;
            size_t width = 0;
            if (character == U'\t') {
                width = tab_width(doc, paragraph_index, offset, properties, column, limit);
            }
            else if (is_field(doc.shown_char_format(paragraph_index, offset))) {
                const auto& hints = layout_width_ ? view_field_pages_[paragraph_index] :
                    (field_pages_.empty() ? empty_hints : field_pages_[paragraph_index]);
                width = reach(doc, paragraph_index, offset, field_text(character, field_value(doc, {paragraph_index, offset}, hints.empty() ? 1 : hints[offset])));
            }
            else width = reach(doc, paragraph_index, offset);
            // Spaces after a word that fits hang past the edge. Keep them stored on
            // this row, so the next row begins with the next word.
            if ((Fragment || printer_) && character == U' ' && column + width > limit) {
                do { ++line.length; line.columns.push_back(column += width); }
                while (start + line.length < stored.size() && stored[start + line.length] == U' ');
                break;
            }
            if (column + width > limit && line.length) {
                if (last_space > start) {
                    line.length = last_space - start;
                    line.columns.resize(line.length + 1);
                }
                break;
            }
            column += width;
            ++line.length;
            line.columns.push_back(column);
            if (character == U' ') last_space = offset + 1;
            if (character == U'\v' || (layout_width_ && character == 14)) break;
        }
        if (!line.length && start < stored.size()) {
            line.length = 1;
            line.columns.push_back(boundary + 1);
        }
        start += line.length;
        line.last = start == stored.size();
        paragraph_lines.push_back(std::move(line));
    } while (!Fragment && start < stored.size());
    return paragraph_lines;
}

// The screen's cells are set aside while a paragraph is measured by its printed letters.
class Layout::PrintedMeasure {
public:
    explicit PrintedMeasure(const Layout& layout) : layout_(layout), tab_cells_(layout.tab_cells_) {
        layout_.printer_ = layout_.breaks_.get();
        layout_.unit_ = 1;
        layout_.tab_cells_ = tab_cells_ * 144;
    }
    ~PrintedMeasure() {
        layout_.printer_ = nullptr;
        layout_.unit_ = 144;
        layout_.tab_cells_ = tab_cells_;
    }
    PrintedMeasure(const PrintedMeasure&) = delete;
    PrintedMeasure& operator=(const PrintedMeasure&) = delete;
private:
    const Layout& layout_;
    int tab_cells_;
};

std::vector<Line> Layout::lines_as_printed(const Document& doc, size_t paragraph, const ParagraphLayout& properties, int left, int first_left) const {
    std::vector<Line> lines;
    {
        const PrintedMeasure measure(*this);
        const int width = std::max(1, paragraph_twips_[paragraph]);
        const int from = std::clamp(properties.left, 0, width - 1);
        const int right = std::clamp(properties.right, 0, width - from - 1);
        lines = expanded_lines(doc, paragraph, properties, from, right, std::clamp(from + properties.first, 0, width - right - 1), 0, width);
    }
    // The same characters again in cells, without an edge to stop them.
    constexpr size_t no_limit = 1'000'000;
    const std::vector<size_t> no_hints;
    const auto& hints = layout_width_ ? view_field_pages_[paragraph] : field_pages_.empty() ? no_hints : field_pages_[paragraph];
    for (auto& line : lines) {
        size_t column = static_cast<size_t>(line.start ? left : first_left);
        line.columns.assign(1, column);
        for (size_t offset = line.start; offset < line.start + line.length; ++offset) {
            const char32_t character = doc[paragraph][offset];
            if (character == U'\t') column += tab_width(doc, paragraph, offset, properties, column, no_limit);
            else if (is_field(doc.shown_char_format(paragraph, offset)))
                column += field_text(character, field_value(doc, {paragraph, offset}, hints.empty() ? 1 : hints[offset])).size();
            else ++column;
            line.columns.push_back(column);
        }
        // Consecutive cells need no list, which keeps them quick to draw.
        if (column == line.columns.front() + line.length && std::find(doc[paragraph].begin() + static_cast<std::ptrdiff_t>(line.start),
                doc[paragraph].begin() + static_cast<std::ptrdiff_t>(line.start + line.length), U'\t') ==
                doc[paragraph].begin() + static_cast<std::ptrdiff_t>(line.start + line.length)) line.columns.clear();
    }
    return lines;
}

void Layout::measure_overflow(const std::vector<Line>& lines) {
    if (!breaks_) return;
    for (const auto& line : lines) {
        if (line.blank || line.footnotes || line.picture_row || line.break_rule) continue;
        const size_t end = line.columns.empty() ? line.origin + line.length : line.columns.back();
        overflow_ = std::max(overflow_, static_cast<int>(end) - paragraph_columns_[line.paragraph]);
    }
}

// Also used for a printed picture's caption, in page_view.cpp.
template std::vector<Line> Layout::expanded_lines<false>(const Document&, size_t, const ParagraphLayout&, int, int, int, size_t, int) const;

// Alignment measures ink, excluding hanging spaces; both normal and obstacle rows use it.
static void align_line(Line& line, const std::u32string& text, const ParagraphLayout& properties,
                       size_t boundary, size_t available) {
    size_t visible = line.length;
    while (visible && (text[line.start + visible - 1] == U' ' || text[line.start + visible - 1] == U'\v')) --visible;
    const size_t visible_cells = line.columns.empty() ? visible : line.columns[visible] - boundary;
    const size_t extra = available > visible_cells ? available - visible_cells : 0;
    line.origin = boundary;
    if (properties.alignment == ParagraphLayout::Centre) line.origin += extra / 2;
    if (properties.alignment == ParagraphLayout::Right) line.origin += extra;
    if (!line.columns.empty()) {
        for (auto& column : line.columns) column += line.origin - boundary;
    }
    if (properties.alignment == ParagraphLayout::Justified && !line.last &&
        line.length && text[line.start + line.length - 1] != U'\v') {
        size_t first_word = 0;
        while (first_word < visible && text[line.start + first_word] == U' ') ++first_word;
        size_t spaces = 0;
        for (size_t character = first_word; character < visible; ++character)
            if (text[line.start + character] == U' ') ++spaces;
        if (spaces) {
            const auto original_columns = line.columns;
            line.columns.clear();
            line.columns.reserve(line.length + 1);
            size_t column = boundary, seen_spaces = 0;
            for (size_t character = 0; character <= line.length; ++character) {
                line.columns.push_back(column);
                column += original_columns.empty() || character == line.length ? 1 : original_columns[character + 1] - original_columns[character];
                if (character > first_word && character < visible && text[line.start + character] == U' ') {
                    column += extra / spaces + (seen_spaces < extra % spaces ? 1 : 0);
                    ++seen_spaces;
                }
            }
        }
    }
}

// Only paragraphs beside frames enter this path. Normal editing keeps its fast wrapper.
Line Layout::wrap_fragment(const Document& document, size_t paragraph, size_t start, int width) const {
    count_layout_work(&LayoutWork::wrapped_fragments);
    auto properties = paragraph_layout(document.shown_para_format(paragraph));
    if (properties.styled) {
        properties.left = properties.right = properties.first = 0;
        properties.alignment = ParagraphLayout::Left;
    }
    const int left = std::clamp(cells(properties.left, unit_), 0, width - 1);
    const int right = std::clamp(cells(properties.right, unit_), 0, width - left - 1);
    const int first_left = std::clamp(left + cells(properties.first, unit_), 0, width - right - 1);
    auto line = expanded_lines<true>(document, paragraph, properties, left, right, first_left, start, width).front();
    const size_t boundary = static_cast<size_t>(start == 0 ? first_left : left);
    align_line(line, document[paragraph], properties, boundary, static_cast<size_t>(width - right) - boundary);
    // Consecutive cells need no mapping table, just as in ordinary Layout lines.
    if (!printer_ && std::all_of(line.columns.begin(), line.columns.end(), [&, column = line.origin](size_t value) mutable {
            return value == column++;
        })) line.columns.clear();
    line.column_break = line.length && document[paragraph][start + line.length - 1] == 14;
    return line;
}

// Lay out one paragraph's lines on its section's width.
void Layout::append_paragraph_body(const Document& doc, size_t paragraph_index, std::vector<Line>& lines) const {
    constexpr int twips_per_line = 240; // Six fixed screen rows per inch.
    if (paragraph_index == first_note_) {
        Line divider{paragraph_index, 0, 0, false};
        divider.footnotes = true;
        lines.push_back(divider);
    }
    auto properties = paragraph_layout(doc.shown_para_format(paragraph_index));

    // External styles still cannot supply geometry. Stored decoration is
    // independent and remains available to the screen renderer.
    if (properties.styled) {
        properties.left = properties.right = properties.first = 0;
        properties.spacing = properties.before = properties.after = 0;
        properties.alignment = ParagraphLayout::Left;
    }
    const int page_width = layout_width_ && positioned_paragraph(doc.shown_para_format(paragraph_index)) ?
        position_width(doc, paragraph_index, paragraph_columns_[paragraph_index]) : paragraph_columns_[paragraph_index];
    const int left = std::clamp(cells(properties.left, unit_), 0, page_width - 1);
    const int right = std::clamp(cells(properties.right, unit_), 0, page_width - left - 1);
    const int first_left = std::clamp(left + cells(properties.first, unit_), 0, page_width - right - 1);
    const auto& stored = doc[paragraph_index];
    const auto width = static_cast<size_t>(page_width - left - right), first_width = static_cast<size_t>(page_width - first_left - right);
    const auto picture = picture_place(doc, paragraph_index);
    // Side by side, long lines would cover the next column; beside a frame, the frame.
    const bool as_printed = breaks_ && !picture && !properties.styled && !positioned_paragraph(doc.shown_para_format(paragraph_index)) &&
        (!layout_width_ || sections_[paragraph_index].count == 1);
    // Real letter widths need every letter measured.
    const bool ordinary = !printer_ && !as_printed && only_ordinary(stored);
    // Most typing is in text with no spacing, border or alignment of its own: only the left
    // edge is missing from its lines then, so they go straight where they belong.
    if (ordinary && !picture && properties.alignment == ParagraphLayout::Left && !properties.border_sides &&
        properties.before <= 0 && properties.after <= 0 && cells(properties.spacing, twips_per_line) <= 1) {
        const size_t first_line = lines.size();
        wrap_ordinary(stored, paragraph_index, width, first_width, lines);
        for (size_t index = first_line; index < lines.size(); ++index)
            lines[index].origin = static_cast<size_t>(index == first_line ? first_left : left);
        return;
    }
    std::vector<Line> paragraph_lines;
    if (as_printed) paragraph_lines = lines_as_printed(doc, paragraph_index, properties, left, first_left);
    else if (ordinary) wrap_ordinary(stored, paragraph_index, width, first_width, paragraph_lines);
    else if (!printer_) paragraph_lines = wrap_widths(stored, paragraph_index, width, first_width, layout_width_ != 0);
    // Expand only paragraphs containing wide objects; ordinary typing keeps its fast path.
    bool wide = printer_ != nullptr;
    for (size_t offset = 0; !ordinary && !as_printed && !wide && offset < stored.size(); ++offset)
        if (stored[offset] == U'\t' || (is_shown_field(stored[offset]) && is_field(doc.shown_char_format(paragraph_index, offset)) &&
            (!is_note_number(stored[offset]) || note_number(doc, {paragraph_index, offset}) > 9))) wide = true;
    if (wide) paragraph_lines = expanded_lines(doc, paragraph_index, properties, left, right, first_left);
    if (picture)
        paragraph_lines = picture_lines(doc, paragraph_index, *picture, left, right);
    // Spacing rows precede their text and use its offset; line_of skips them.
    const auto blanks = [&](int count, size_t offset) {
        for (int remaining = count; remaining > 0; --remaining) {
            Line blank{paragraph_index, offset, 0, false};
            blank.blank = true;
            lines.push_back(std::move(blank));
        }
    };
    // Border rows consume page space but use the existing non-cursor path.
    const auto border_row = [&](unsigned side, size_t offset) {
        Line border{paragraph_index, offset, 0, false};
        border.blank = true;
        border.border_rule = side;
        lines.push_back(std::move(border));
    };
    constexpr unsigned above_side = ParagraphLayout::BorderAbove, below_side = ParagraphLayout::BorderBelow;
    if ((properties.border_sides & above_side) && !(paragraph_index && joined(doc, paragraph_index - 1, paragraph_index)))
        border_row(above_side, 0);
    blanks(cells(properties.before, twips_per_line), 0);
    const bool line_below = (properties.border_sides & below_side) &&
        !(paragraph_index + 1 < doc.size() && joined(doc, paragraph_index, paragraph_index + 1));
    // What follows a break belongs to the next page or section, so nothing of this paragraph may.
    const bool ends_in_break = !stored.empty() && is_break(stored.back());
    for (size_t line_index = 0; line_index < paragraph_lines.size(); ++line_index) {
        auto& line = paragraph_lines[line_index];
        const auto& text = doc[paragraph_index];
        const bool rule = line.length && is_break(text[line.start]);
        line.break_rule = !line.blank && line.length == 1 && rule;
        line.column_break = layout_width_ && line.length && text[line.start + line.length - 1] == 14;
        if (!rule && !line.picture_row) {
            const size_t boundary = static_cast<size_t>(line_index == 0 ? first_left : left);
            const size_t available = static_cast<size_t>(page_width - right) - boundary;
            align_line(line, text, properties, boundary, available);
        }
        // -80 is Word's automatic line spacing.
        if ((printer_ || breaks_) && properties.spacing == -80 && !rule && !line.picture_row) blanks(extra_rows(doc, line), line.start);
        if (rule && ends_in_break && line_below && line_index + 1 == paragraph_lines.size()) border_row(below_side, line.start);
        lines.push_back(std::move(line));
        if (!rule)
            blanks(std::max(0, cells(properties.spacing, twips_per_line) - 1),
                   line_index + 1 < paragraph_lines.size() ? paragraph_lines[line_index + 1].start : doc[paragraph_index].size());
    }
    if (ends_in_break) return;
    if (line_below) border_row(below_side, doc[paragraph_index].size());
    // Keep trailing spacing before the following paragraph, never a cursor stop.
    const size_t first_outside = lines.size();
    blanks(cells(properties.after, twips_per_line), doc[paragraph_index].size());
    for (size_t index = first_outside; index < lines.size(); ++index) lines[index].outside = true;
}

// Count pages. Each line's numbers follow from the line before it alone, so
// counting can start anywhere and stop where it meets numbers already right.
void Layout::settle_lines(size_t wanted) const {
    while (renumbered_ < wanted) lines_[renumbered_++].paragraph += renumber_by_;
    size_t page_number = 1, used_lines = 0, rules = 0;
    // Step the counters past a line, given its stored numbers.
    const auto pass = [&](const Line& line) {
        page_number = line.page_number;
        used_lines = line.page_used;
        rules = line.page_rules;
        if (line.footnotes) return;
        // Draft has one column: a new-column start uses its next page.
        if (line.break_rule && line.following_start) {
            ++page_number;
            if ((line.following_start == 3 && page_number % 2 == 0) ||
                (line.following_start == 4 && page_number % 2 != 0)) ++page_number;
            used_lines = 0;
        } else if (!line.break_rule) ++used_lines;
    };
    if (numbered_ && numbered_ < wanted) pass(lines_[numbered_ - 1]);
    for (; numbered_ < wanted; ++numbered_) {
        Line& line = lines_[numbered_];
        const size_t height = static_cast<size_t>(paragraph_heights_[line.paragraph]);
        // A rule after a full page still belongs to that page, without using a line.
        const bool automatic = !line.break_rule && (used_lines >= height ||
            (used_lines && line.keep && keep_requirement(numbered_, height) > height - used_lines));
        if (automatic) {
            ++page_number;
            used_lines = 0;
            ++rules;
        }
        // Once a line beyond all changes keeps its numbers, so do all the lines after it.
        if (numbered_ >= changed_until_ && line.page_number == page_number && line.page_used == used_lines &&
            line.page_rules == rules && line.automatic_page == automatic) {
            numbered_ = lines_.size();
            break;
        }
        line.automatic_page = automatic;
        line.page_number = page_number;
        line.page_used = used_lines;
        line.page_rules = rules;
        line.page_line = std::min(used_lines + 1, height);
        pass(line);
    }
    if (numbered_ == lines_.size()) changed_until_ = 0;
}
size_t Layout::first_line_of(size_t paragraph) const {
    size_t low = 0, high = lines_.size();
    while (low < high) {
        const size_t middle = (low + high) / 2;
        if (paragraph_of(middle) < paragraph) low = middle + 1;
        else high = middle;
    }
    return low;
}

size_t Layout::line_at_row(size_t row) const {
    if (lines_.empty()) return 0;
    // Work out just enough lines to be past the row.
    constexpr size_t at_a_time = 64;
    while (numbered_ < lines_.size() && (!numbered_ || row_of(numbered_ - 1) < row)) settle(numbered_ + at_a_time);
    // Rows only ever increase with lines, so the line can be found by halving.
    size_t low = 0, high = numbered_ - 1;
    while (low < high) {
        const size_t middle = (low + high) / 2;
        if (row_of(middle) < row) low = middle + 1;
        else high = middle;
    }
    return low;
}

// Preferences only replace glyphs; layout and cursor positions retain the original text.
char32_t display_char(char32_t character, bool special_field, const ViewSettings& settings) {
    if (!special_field && character == U'\t' && !settings.tabs) return U' ';
    if (!special_field && character == U' ' && settings.spaces) return U'\u00b7';
    return display_char(character, special_field);
}

// Inch labels occupy the same columns as text at ten fixed cells per inch.
std::u32string ruler_text(int columns, const FormatBytes& paragraph) {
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
    // Only stored stops appear; half-inch defaults would crowd the ruler.
    for (const auto& tab : paragraph_layout(paragraph).tabs) {
        constexpr int twips_per_cell = 144;
        const int position = cells(tab.position, twips_per_cell);
        static const std::u32string marks = U"LCRD|";
        if (position > 0 && position < width && tab.kind < marks.size()) ruler[static_cast<size_t>(position)] = marks[tab.kind];
    }
    return ruler;
}

size_t Layout::line_of(Position position) const {
    // A position on a wrap boundary belongs to the next line, except at the
    // end of a paragraph.
    // Find the first line that starts after the position; the one before holds it.
    size_t low = 0, high = lines_.size();
    while (low < high) {
        const size_t middle = (low + high) / 2;
        const size_t paragraph = paragraph_of(middle);
        if (position.paragraph < paragraph || (position.paragraph == paragraph && position.offset < lines_[middle].start)) high = middle;
        else low = middle + 1;
    }
    const size_t next_index = low;
    size_t found = next_index == 0 ? 0 : next_index - 1;
    while (found && (lines_[found].blank || lines_[found].footnotes)) --found;
    return found;
}

size_t Layout::first_shown_with(size_t index) const {
    const size_t paragraph = line(index).paragraph;
    // The cursor can't stop on these rows, so scrolling to the text alone would leave them hidden.
    while (index && lines_[index - 1].blank && line(index - 1).paragraph == paragraph) --index;
    return index;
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
    const Line& target_line = this->line(line);
    if (target_line.picture_row) return {target_line.paragraph, column > target_line.origin + target_line.picture_width / 2 ? target_line.length : 0};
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
