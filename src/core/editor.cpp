#include "core/editor.hpp"

#include <algorithm>
#include <limits>
#include <cctype>
#include <ctime>
#include <filesystem>

#include "core/textio.hpp"

namespace ep {

void Editor::place_cursor(Position position, bool extend) {
    select(extend);
    position.paragraph = std::min(position.paragraph, document_.size() - 1);
    position.offset = std::min(position.offset, document_[position.paragraph].size());
    cursor_ = position;
    moved();
}

void Editor::select_word(Position position) {
    place_cursor(position);
    const auto& paragraph = document_[cursor_.paragraph];
    if (paragraph.empty()) return;
    size_t first = std::min(cursor_.offset, paragraph.size() - 1), last = first + 1;
    // Match the editor's word policy: letters, digits, underscore and non-ASCII.
    const auto word = [](char32_t letter) {
        return letter >= 128 || (letter < 128 && std::isalnum(static_cast<unsigned char>(letter))) || letter == U'_';
    };
    const bool in_word = word(paragraph[first]);
    const auto same = [&](char32_t letter) {
        return in_word ? word(letter) : letter == paragraph[first];
    };
    while (first && same(paragraph[first - 1])) --first;
    while (last < paragraph.size() && same(paragraph[last])) ++last;
    cursor_.offset = first;
    select(true);
    cursor_.offset = last;
    moved();
}

void Editor::select(bool extend) {
    if (!extend) selection_start_.reset();
    else if (!selection_start_) selection_start_ = cursor_;
    pending_format_.reset();
}

bool Editor::selected(Position position) const {
    return has_selection() && position >= std::min(*selection_start_, cursor_) &&
           position < std::max(*selection_start_, cursor_);
}

// Typing and the ribbon agree on which neighboring character supplies the format.
Position Editor::format_source() const {
    Position source = cursor_;
    if (has_selection()) source = std::min(*selection_start_, cursor_);
    else if (source.offset > 0) --source.offset;
    // Text typed behind a footnote number continues the words before it, not the raised number.
    // The same goes for an annotation's mark, which stands between its number and the cursor.
    while (!has_selection() && source.offset > 0 && source.offset < document_[source.paragraph].size()) {
        const auto& text = document_[source.paragraph];
        size_t number = source.offset;
        while (number > 0 && source.offset - number < kLongestAnnotationMark && !is_note_number(text[number])) --number;
        if (!is_note_number(text[number]) || !is_field(document_.char_format(source.paragraph, number)) ||
            behind_mark(source.paragraph, number) <= source.offset) break;
        if (!number) { source.offset = 0; break; }
        source.offset = number - 1;
    }
    return source;
}

FormatBytes Editor::current_format() const {
    if (pending_format_) return without_field_mark(*pending_format_);
    const Position source = format_source();
    // A field's appearance can be copied, but new text must stay ordinary text.
    const FormatBytes& format = source.offset < document_[source.paragraph].size()
                                    ? document_.char_format(source.paragraph, source.offset)
                                    : document_.mark_format(source.paragraph);
    return without_field_mark(format);
}

void Editor::format_character(CharacterField field, int value) {
    if (!changing_) { change("format", [&] { format_character(field, value); }); return; }
    if (has_selection()) {
        document_.format_range(*selection_start_, cursor_, [&](const FormatBytes& format) {
            return character_change(format, field, value);
        }, true);
        modified_ = true;
    } else {
        const auto base = direct_current_format();
        pending_format_ = character_change(without_field_mark(base), field, value);
    }
}

void Editor::toggle_character(CharacterField field) {
    bool all_on = character_value(current_display_format(), field) != 0;
    if (has_selection()) {
        all_on = true;
        const Position first = std::min(*selection_start_, cursor_);
        const Position last = std::max(*selection_start_, cursor_);
        for (size_t paragraph = first.paragraph; paragraph <= last.paragraph; ++paragraph) {
            const size_t start = paragraph == first.paragraph ? first.offset : 0;
            const size_t end = paragraph == last.paragraph ? last.offset : document_[paragraph].size();
            for (size_t offset = start; offset < end; ++offset)
                all_on = all_on && character_value(document_.shown_char_format(paragraph, offset), field);
            // The paragraph mark is selected too when the selection runs past it.
            if (paragraph < last.paragraph)
                all_on = all_on && character_value(document_.shown_mark_format(paragraph), field);
        }
    }
    format_character(field, !all_on);
}

bool Editor::erase_selection() {
    if (!has_selection()) {
        selection_start_.reset();
        return false;
    }
    Position first = std::min(*selection_start_, cursor_);
    Position last = std::max(*selection_start_, cursor_);
    for (size_t paragraph = first.paragraph + 1; paragraph <= last.paragraph; ++paragraph) {
        const auto data = document_.paragraph_data(paragraph);
        if (std::any_of(data.anchors.begin(), data.anchors.end(), [](const Anchor& anchor) {
                return anchor.kind == Anchor::NoteText;
            })) {
            // A body selection stops before the notes; selections within notes may cross notes.
            bool in_notes = false;
            for (size_t earlier = 0; earlier <= first.paragraph; ++earlier)
                for (const auto& anchor : document_.anchors(earlier))
                    in_notes = in_notes || anchor.kind == Anchor::NoteText;
            if (!in_notes) last = {paragraph - 1, document_[paragraph - 1].size()};
            break;
        }
    }
    cursor_ = document_.erase_range(first, last);
    selection_start_.reset();
    modified_ = true;
    relayout();
    moved();
    return true;
}

// The warning names the sheet even when no stored paragraph explicitly references it.
std::string Editor::style_notice() const { return style_warning_; }

// Use the same source as typing, then ask the document's already-resolved format table.
FormatBytes Editor::current_display_format() const {
    if (!document_.has_display_styles()) return current_format();
    if (pending_format_ && !pending_style_reference_.empty() && *pending_format_ == pending_style_reference_)
        return without_field_mark(pending_style_display_);
    if (pending_format_ && !pending_format_->empty() && !(static_cast<unsigned char>(pending_format_->front()) & 1))
        return without_field_mark(*pending_format_);
    const Position source = format_source();
    return without_field_mark(source.offset < document_[source.paragraph].size() ?
        document_.shown_char_format(source.paragraph, source.offset) : document_.shown_mark_format(source.paragraph));
}

// Rewrap only when the view or its available width actually changes.
void Editor::view_width(int width) {
    if (page_.layout_width == width) return;
    page_.layout_width = width;
    relayout();
    moved();
}

void Editor::break_lines_as(std::shared_ptr<const PrinterDescription> printer) {
    if (page_.breaks == printer) return;
    page_.breaks = std::move(printer);
    relayout();
    moved();
}

void Editor::relayout() {
    const int tab_width = default_tab_twips();
    // Asking DOS for the time is slow, so it is asked only while a field shows it.
    // One reading serves the whole rebuild, so every field agrees.
    const auto read_clock = [&] {
        const auto now = std::time(nullptr);
        clock_ = *std::localtime(&now);
    };
    const bool showed_clock = layout_.shows_clock();
    if (showed_clock) read_clock();
    layout_.build(document_, page_, clock_, tab_width);
    // The first date or time field has just arrived: lay it out with the real time.
    if (!showed_clock && layout_.shows_clock()) {
        read_clock();
        layout_.build(document_, page_, clock_, tab_width);
    }
    cursor_ = document_.clamp(cursor_);
    if (page_.layout_width) page_view_.sync(layout_);
}

void Editor::moved() {
    // Search may land inside a hidden link; expose only the object's outer boundaries.
    const auto picture = picture_place(document_, cursor_.paragraph);
    if (picture && cursor_.offset > 0 && cursor_.offset < picture->end) cursor_.offset = picture->end;
    if (selection_start_) {
        const auto selected_picture = picture_place(document_, selection_start_->paragraph);
        if (selected_picture && selection_start_->offset < selected_picture->end) selection_start_->offset = 0;
    }
    goal_column_ = column() - 1;
}

void Editor::type(char32_t character) {
    char32_t one[1] = {character};
    type(std::u32string_view(one, 1));
}

void Editor::type(std::u32string_view text) {
    if (!changing_) {
        // The next word begins a new typing unit, but its preceding spaces stay together.
        if (!text.empty() && text.front() != U' ' && cursor_.offset &&
            document_[cursor_.paragraph][cursor_.offset - 1] == U' ') break_group();
        if (has_selection()) break_group();
        change("typing", [&] { type(text); }); return;
    }
    if (text.empty()) return;
    const FormatBytes format = current_format();
    erase_selection();
    cursor_ = document_.insert_formatted(cursor_, text, format);
    pending_format_ = format;   // the next letter typed continues the same
    modified_ = true;
    relayout();
    moved();
}

void Editor::enter() {
    if (!changing_) { change("enter", [&] { enter(); }); return; }
    const FormatBytes format = current_format();
    erase_selection();
    cursor_ = document_.split(cursor_);
    // Carry the formatting over to the new paragraph, even while it is empty.
    document_.set_mark_format(cursor_, format);
    pending_format_ = format;
    modified_ = true;
    relayout();
    moved();
}

// Word stores a page break as the end of its paragraph.
void Editor::page_break() {
    if (!changing_) { change("break", [&] { page_break(); }); return; }
    type(U'\f');
    enter();
}

void Editor::backspace() {
    if (!changing_) { change("backspace", [&] { backspace(); }); return; }
    if (erase_selection()) return;
    pending_format_.reset();
    // The paragraph boundary created by a break is part of that single edit unit.
    if (cursor_.offset == 0 && cursor_.paragraph > 0) {
        const auto& previous = document_[cursor_.paragraph - 1];
        if (!previous.empty() && is_break(previous.back()))
            cursor_ = document_.erase_before(cursor_);
    }
    Position before = cursor_;
    const auto picture = picture_place(document_, cursor_.paragraph);
    if (picture && cursor_.offset == picture->end)
        cursor_ = document_.erase_range({cursor_.paragraph, 0}, cursor_);
    else cursor_ = document_.erase_before(cursor_);
    if (!(cursor_ == before)) modified_ = true;
    relayout();
    moved();
}

void Editor::delete_char() {
    if (!changing_) { change("delete", [&] { delete_char(); }); return; }
    if (erase_selection()) return;
    pending_format_.reset();
    size_t paragraphs_before = document_.size();
    size_t length_before = document_[cursor_.paragraph].size();
    const auto& text = document_[cursor_.paragraph];
    // Deleting the rule also removes its paragraph boundary, restoring the text flow.
    const bool joins_break = cursor_.offset < text.size() && is_break(text[cursor_.offset]) &&
                             cursor_.offset + 1 == text.size() && cursor_.paragraph + 1 < document_.size();
    const auto picture = picture_place(document_, cursor_.paragraph);
    if (picture && cursor_.offset == 0)
        cursor_ = document_.erase_range(cursor_, {cursor_.paragraph, picture->end});
    else cursor_ = document_.erase_at(cursor_);
    if (joins_break) cursor_ = document_.erase_at(cursor_);
    if (document_.size() != paragraphs_before || document_[cursor_.paragraph].size() != length_before) modified_ = true;
    relayout();
    moved();
}

void Editor::left() {
    break_group();
    pending_format_.reset();
    const auto picture = picture_place(document_, cursor_.paragraph);
    if (picture && cursor_.offset == picture->end) cursor_.offset = 0;
    else if (cursor_.offset > 0) --cursor_.offset;
    else if (cursor_.paragraph > 0) cursor_ = {cursor_.paragraph - 1, document_[cursor_.paragraph - 1].size()};
    moved();
}

void Editor::right() {
    break_group();
    pending_format_.reset();
    const auto picture = picture_place(document_, cursor_.paragraph);
    if (picture && cursor_.offset == 0) cursor_.offset = picture->end;
    else if (cursor_.offset < document_[cursor_.paragraph].size()) ++cursor_.offset;
    else if (cursor_.paragraph + 1 < document_.size()) cursor_ = {cursor_.paragraph + 1, 0};
    moved();
}

void Editor::vertical(long delta) {
    break_group();
    pending_format_.reset();
    long target_line = static_cast<long>(line()) + delta;
    long last_line = static_cast<long>(layout_.line_count()) - 1;
    target_line = std::clamp(target_line, 0L, last_line);
    while (target_line >= 0 && target_line <= last_line &&
           (layout_.line(static_cast<size_t>(target_line)).footnotes ||
            layout_.line(static_cast<size_t>(target_line)).blank))
        target_line += delta < 0 ? -1 : 1;
    if (target_line < 0 || target_line > last_line) return;
    const auto& target = layout_.line(static_cast<size_t>(target_line));
    cursor_ = target.picture_row ? Position{target.paragraph, 0} : layout_.position_at(static_cast<size_t>(target_line), goal_column_);
}

// Physical column order can differ from stored order around a linked picture.
void Editor::up() {
    if (!page_.layout_width) { vertical(-1); return; }
    if (!layout_.positioned_paragraphs().empty()) {
        break_group(); pending_format_.reset();
        cursor_ = page_view_.move(cursor_, -1, goal_column_, false, document_, layout_);
        return;
    }
    const auto target = page_view_.vertical_target(line(), false, document_, layout_);
    vertical(static_cast<long>(target) - static_cast<long>(line()));
}
// Continue at the next column's top when the current one ends.
void Editor::down() {
    if (!page_.layout_width) { vertical(1); return; }
    if (!layout_.positioned_paragraphs().empty()) {
        break_group(); pending_format_.reset();
        cursor_ = page_view_.move(cursor_, 1, goal_column_, false, document_, layout_);
        return;
    }
    const auto target = page_view_.vertical_target(line(), true, document_, layout_);
    vertical(static_cast<long>(target) - static_cast<long>(line()));
}
// Page movement follows physical rows in Layout and reading-order rows in Draft.
void Editor::page_up(size_t rows) {
    const long distance = -static_cast<long>(std::max<size_t>(rows, 1));
    if (!page_.layout_width) { vertical(distance); return; }
    if (!layout_.positioned_paragraphs().empty()) {
        break_group(); pending_format_.reset();
        cursor_ = page_view_.move(cursor_, distance, goal_column_, true, document_, layout_);
        return;
    }
    const size_t target = page_view_.screen_target(line(), distance, document_, layout_);
    vertical(static_cast<long>(target) - static_cast<long>(line()));
}
// Keep the current column when moving one screen toward later pages.
void Editor::page_down(size_t rows) {
    const long distance = static_cast<long>(std::max<size_t>(rows, 1));
    if (!page_.layout_width) { vertical(distance); return; }
    if (!layout_.positioned_paragraphs().empty()) {
        break_group(); pending_format_.reset();
        cursor_ = page_view_.move(cursor_, distance, goal_column_, true, document_, layout_);
        return;
    }
    const size_t target = page_view_.screen_target(line(), distance, document_, layout_);
    vertical(static_cast<long>(target) - static_cast<long>(line()));
}

void Editor::line_start() {
    break_group();
    pending_format_.reset();
    if (page_.layout_width && !layout_.positioned_paragraphs().empty()) {
        const auto place = page_view_.locate(cursor_, document_, layout_);
        cursor_ = page_view_.position_at(place, 0, document_, layout_);
    } else cursor_ = layout_.position_at(line(), 0);
    moved();
}

void Editor::line_end() {
    break_group();
    pending_format_.reset();
    if (page_.layout_width && !layout_.positioned_paragraphs().empty()) {
        const auto place = page_view_.locate(cursor_, document_, layout_);
        cursor_ = page_view_.position_at(place, std::numeric_limits<size_t>::max(), document_, layout_);
        moved(); return;
    }
    const Line& current_line = layout_.line(line());
    const size_t text_end = current_line.start + current_line.length;
    const auto& paragraph = document_[current_line.paragraph];
    // Before a rule, End reaches the insertion point after all the text. That
    // position belongs to the rule's line; ordinary wrap boundaries still stop
    // one character short so End stays on the wrapped line.
    if (text_end < paragraph.size() && is_break(paragraph[text_end]))
        cursor_ = {current_line.paragraph, text_end};
    else
        cursor_ = layout_.position_at(line(), layout_.screen_column(line(), text_end));
    moved();
}

void Editor::doc_start() {
    break_group();
    pending_format_.reset();
    cursor_ = {0, 0};
    moved();
}

void Editor::doc_end() {
    break_group();
    pending_format_.reset();
    cursor_ = document_.end();
    moved();
}

void Editor::clear() {
    selection_start_.reset();
    pending_format_.reset();
    history_.clear(); history_bytes_ = 0; history_position_ = state_ = saved_state_ = 0; break_group();
    style_session_.reset(); style_sessions_.clear();
    document_ = Document();
    page_.columns = PageSetup().columns;
    cursor_ = {};
    goal_column_ = 0;
    modified_ = false;
    filename_.clear();
    file_format_ = FileFormat::Word;
    word_info_ = WordInfo();
    style_warning_.clear();
    relayout();
}

Editor::FileFormat Editor::file_format_for(const std::string& path) {
    std::string extension = std::filesystem::path(path).extension().string();
    for (auto& character : extension) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return extension == ".doc" ? FileFormat::Word : FileFormat::Text;
}

std::string Editor::load(const std::string& path) {
    const std::string bytes = read_file(path);
    WordInfo word_info;
    FileFormat file_format = is_word_file(bytes) ? FileFormat::Word : FileFormat::Text;
    Document loaded = file_format == FileFormat::Word ? parse_word(bytes, word_info) : parse_text(bytes);
    selection_start_.reset();
    pending_format_.reset();
    history_.clear(); history_bytes_ = 0; history_position_ = state_ = saved_state_ = 0; break_group();
    style_session_.reset(); style_sessions_.clear();
    document_ = std::move(loaded);
    page_.columns = file_format == FileFormat::Word ? 0 : PageSetup().columns;
    file_format_ = file_format;
    word_info_ = std::move(word_info);
    cursor_ = {};
    goal_column_ = 0;
    modified_ = false;
    filename_ = path;
    load_display_styles();
    relayout();
    std::string warning;
    for (const auto& item : word_info_.not_understood) {
        if (!warning.empty()) warning += "\n";
        warning += item;
    }
    return warning;
}

std::string Editor::save(const std::string& path, FileFormat file_format,
                         const std::function<bool(const std::string&)>& confirm) {
    std::string note;
    if (file_format == FileFormat::Word) {
        if (!word_info_.not_understood.empty())
            throw std::runtime_error("Cannot save as Word: " + word_info_.not_understood.front() +
                                     " Save as plain text instead.");
        size_t lost_count = 0;
        auto saved_info = word_info_;
        saved_info.style_sheet_name = moved_sheet_name(word_info_.style_sheet_name, style_session_, path);
        const auto bytes = format_word(document_, saved_info, lost_count);
        if (lost_count && (!confirm || !confirm(std::to_string(lost_count) +
                " characters cannot be written in the document code page. Replace them with ?")))
            throw std::runtime_error("Save cancelled; no file was written.");
        write_file(path, bytes);
        // Undo steps hold sheet names too, which must also count from the new folder.
        for (const auto& step : history_)
            for (const auto& attachment : {step.attachment_before, step.attachment_after})
                if (attachment) attachment->name = moved_sheet_name(attachment->name, attachment->session, path);
        word_info_.style_sheet_name = saved_info.style_sheet_name;
        if (lost_count) note = std::to_string(lost_count) + " characters not in code page " +
                                 std::to_string(word_info_.code_page) +
                         " were saved as ?";
    } else {
        if (file_format_ == FileFormat::Word && (!confirm || !confirm(
                "Plain text loses formatting, sections, notes' links, bookmarks and summary. Save anyway?")))
            throw std::runtime_error("Save cancelled; no file was written.");
        write_text_file(path, document_);
    }
    file_format_ = file_format;
    saved_state_ = state_; break_group();
    modified_ = false;
    filename_ = path;
    return note;
}

}  // namespace ep
